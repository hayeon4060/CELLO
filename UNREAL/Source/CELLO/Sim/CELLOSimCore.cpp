#include "CELLOSimCore.h"

FCELLOSimCore::FCELLOSimCore(const FCELLOSimInput& InInput)
	: Input(InInput)
	, Random(InInput.Seed)
{
	// MES v0.8 작업지시는 셀 규칙을 생략한다. 비교용 기존 시나리오의 명시한 규칙은 유지한다.
	if (Input.CellRules.IsEmpty())
	{
		Input.CellRules = { TEXT("shortestWait"), TEXT("noSetup"), TEXT("nearest") };
	}
	Input.Vehicles.StableSort([](const FCELLOSimVehicleOrder& A, const FCELLOSimVehicleOrder& B) { return A.ReleaseSeq < B.ReleaseSeq; });
	for (const FCELLOSimVehicleOrder& Order : Input.Vehicles)
	{
		Vehicles.AddDefaulted_GetRef().Order = Order;
	}
	for (const FCELLOSimCellDef& Def : Input.Cells)
	{
		Cells.AddDefaulted_GetRef().Def = Def;
	}
	Cells.StableSort([](const FCell& A, const FCell& B) { return A.Def.CellId < B.Def.CellId; });
	Agvs.SetNum(Input.AgvCount);

	// 길 표가 있으면 입고와 셀 도착 지점을 찾아 둔다. 검증은 로더가 한다.
	if (!Input.Points.IsEmpty())
	{
		FString Error;
		verify(Routes.Build(Input.Points, Input.Edges, Error));
		for (const FCELLOSimPoint& Point : Input.Points)
		{
			if (Point.Type == TEXT("INBOUND") && EntryPoint.IsEmpty())
			{
				EntryPoint = Point.Id;
			}
			else if (Point.Type == TEXT("CELL"))
			{
				CellPoint.Add(Point.CellId, Point.Id);
			}
		}
	}
}

void FCELLOSimCore::Step()
{
	DepartReadyAgvs();
	ReturnAgvs();
	FinishWork();
	MoveBlocked();
	Arrive();
	StartWork();
	Release();
	Now += Input.StepSec;
}

bool FCELLOSimCore::IsSettled() const
{
	return IsFinished() && !Agvs.ContainsByPredicate([](const FAgv& Agv) { return Agv.bReturning; });
}

bool FCELLOSimCore::RunToEnd(double MaxTime)
{
	while (!IsFinished() && Now <= MaxTime)
	{
		Step();
	}
	// 마지막 차 출고 뒤에 남은 빈 AGV 복귀까지 기록한다.
	while (Agvs.ContainsByPredicate([](const FAgv& Agv) { return Agv.bReturning; }) && Now <= MaxTime)
	{
		Step();
	}
	return IsSettled();
}

bool FCELLOSimCore::IsFinished() const
{
	return !Vehicles.ContainsByPredicate([](const FVehicle& Vehicle) { return Vehicle.State != EState::Done; });
}

void FCELLOSimCore::ReturnAgvs()
{
	for (int32 Index = 0; Index < Agvs.Num(); ++Index)
	{
		FAgv& Agv = Agvs[Index];
		if (Agv.bReturning && !Agv.PendingTrip.IsSet() && Agv.FreeSince <= Now)
		{
			Agv.bReturning = false;
			Agv.bFree = true;
			AddEvent(TEXT("agv.returnEnd"), nullptr, INDEX_NONE, Index);
		}
	}
}

void FCELLOSimCore::FinishWork()
{
	for (int32 Index = 0; Index < Vehicles.Num(); ++Index)
	{
		FVehicle& Vehicle = Vehicles[Index];
		if (Vehicle.State == EState::Setup && Vehicle.Time <= Now)
		{
			BeginWork(Index);
		}
		if (Vehicle.State != EState::Working || Vehicle.Time > Now)
		{
			continue;
		}

		AddEvent(TEXT("vehicle.cellOut"), &Vehicle, Vehicle.Cell, Vehicle.Agv);
		++Vehicle.ProcessIndex;

		if (Vehicle.ProcessIndex >= Input.ProcessFlow.FindChecked(Vehicle.Order.Model).Num())
		{
			FCELLOSimEvent& Completed = AddEvent(TEXT("vehicle.completed"), &Vehicle, INDEX_NONE, Vehicle.Agv);
			if (Vehicle.Order.DueSec >= 0.0)
			{
				Completed.DueSec = Vehicle.Order.DueSec;
				Completed.MarginSec = Vehicle.Order.DueSec - Completed.Time;
			}
			Vehicle.State = EState::Done;
			Agvs[Vehicle.Agv].bReturning = true;
			ScheduleTrip(Index, INDEX_NONE);
		}
		else
		{
			FString Rule;
			Vehicle.Target = SelectCell(Vehicle, Rule);
			Vehicle.State = EState::Blocked;
			Vehicle.BlockedSince = Now;
			AddEvent(TEXT("vehicle.cellSelected"), &Vehicle, Vehicle.Target, Vehicle.Agv, Rule);
			if (!HasRoom(Vehicle.Target))
			{
				AddEvent(TEXT("vehicle.blockStart"), &Vehicle, Vehicle.Cell, Vehicle.Agv);
			}
		}
	}
}

void FCELLOSimCore::MoveBlocked()
{
	// 한 대가 빠지면 다른 차의 자리가 생길 수 있어 더 못 움직일 때까지 반복한다.
	while (true)
	{
		int32 Best = INDEX_NONE;
		for (int32 Index = 0; Index < Vehicles.Num(); ++Index)
		{
			const FVehicle& Vehicle = Vehicles[Index];
			if (Vehicle.State == EState::Blocked && HasRoom(Vehicle.Target)
				&& (Best == INDEX_NONE || Vehicle.BlockedSince < Vehicles[Best].BlockedSince))
			{
				Best = Index;
			}
		}
		if (Best == INDEX_NONE)
		{
			return;
		}

		FVehicle& Vehicle = Vehicles[Best];
		if (Vehicle.BlockedSince < Now)
		{
			AddEvent(TEXT("vehicle.blockEnd"), &Vehicle, Vehicle.Cell, Vehicle.Agv);
		}
		BeginMove(Best, Vehicle.Target);
	}
}

void FCELLOSimCore::Arrive()
{
	for (FVehicle& Vehicle : Vehicles)
	{
		if (Vehicle.State == EState::Moving && Vehicle.Time <= Now)
		{
			Vehicle.State = EState::Queued;
			Vehicle.Cell = Vehicle.Target;
			Vehicle.Time = Now;
			AddEvent(TEXT("agv.arrive"), &Vehicle, Vehicle.Cell, Vehicle.Agv);
			// 셀이 차 있거나, 먼저 도착해 기다리는 차가 있으면 이 차도 대기열에 선다.
			const bool bQueued = Cells[Vehicle.Cell].Current != INDEX_NONE
				|| Vehicles.ContainsByPredicate([&Vehicle](const FVehicle& Other)
				{
					return &Other != &Vehicle && Other.State == EState::Queued && Other.Cell == Vehicle.Cell;
				});
			if (bQueued)
			{
				AddEvent(TEXT("vehicle.queueIn"), &Vehicle, Vehicle.Cell, Vehicle.Agv);
			}
		}
	}
}

void FCELLOSimCore::StartWork()
{
	for (int32 CellIndex = 0; CellIndex < Cells.Num(); ++CellIndex)
	{
		FCell& Cell = Cells[CellIndex];
		if (Cell.Current != INDEX_NONE)
		{
			continue;
		}

		// 먼저 도착한 차, 같으면 투입 순서(Vehicles 배열 순).
		int32 Next = INDEX_NONE;
		for (int32 Index = 0; Index < Vehicles.Num(); ++Index)
		{
			const FVehicle& Vehicle = Vehicles[Index];
			if (Vehicle.State == EState::Queued && Vehicle.Cell == CellIndex
				&& (Next == INDEX_NONE || Vehicle.Time < Vehicles[Next].Time))
			{
				Next = Index;
			}
		}
		if (Next == INDEX_NONE)
		{
			continue;
		}

		FVehicle& Vehicle = Vehicles[Next];
		Cell.Current = Next;
		const FString PreviousModel = Cell.LastModel;
		const double Setup = SetupTime(Cell, Cell.LastModel, Vehicle.Order.Model);
		Cell.LastModel = Vehicle.Order.Model;
		if (Setup > 0.0)
		{
			Vehicle.State = EState::Setup;
			Vehicle.Time = Now + Setup;
			FCELLOSimEvent& SetupEvent = AddEvent(TEXT("vehicle.setup"), &Vehicle, CellIndex, Vehicle.Agv);
			SetupEvent.FromModel = PreviousModel;
			SetupEvent.ToModel = Vehicle.Order.Model;
			SetupEvent.DurationSec = Setup;
		}
		else
		{
			BeginWork(Next);
		}
	}
}

void FCELLOSimCore::Release()
{
	// While an assigned vehicle is waiting for the entry route, keep the entry staging position clear.
	if (Vehicles.ContainsByPredicate([](const FVehicle& Vehicle)
	{
		return Vehicle.State == EState::WaitingMove && Vehicle.Cell == INDEX_NONE;
	}))
	{
		return;
	}
	for (int32 Index = 0; Index < Vehicles.Num(); ++Index)
	{
		FVehicle& Vehicle = Vehicles[Index];
		if (Vehicle.State != EState::Pending)
		{
			continue;
		}
		// 투입 순서를 지킨다. 앞 차가 못 나가면 뒤 차도 기다린다.
		if (Vehicle.Order.ReleaseAt > Now)
		{
			return;
		}

		const int32 Agv = FindFreeAgv();
		if (Agv == INDEX_NONE)
		{
			if (!Vehicle.bReportedReleaseWait)
			{
				Vehicle.bReportedReleaseWait = true;
				AddEvent(TEXT("vehicle.releaseWait"), &Vehicle, INDEX_NONE, INDEX_NONE);
			}
			return;
		}

		FString Rule;
		const int32 Cell = SelectCell(Vehicle, Rule);
		if (!HasRoom(Cell))
		{
			return;
		}

		Agvs[Agv].bFree = false;
		Vehicle.Agv = Agv;
		AddEvent(TEXT("vehicle.released"), &Vehicle, INDEX_NONE, Agv);
		AddEvent(TEXT("vehicle.cellSelected"), &Vehicle, Cell, Agv, Rule);
		Vehicle.Target = Cell;
		BeginMove(Index, Cell);
		if (Vehicle.State == EState::WaitingMove)
		{
			return;
		}
	}
}

int32 FCELLOSimCore::SelectCell(const FVehicle& Vehicle, FString& OutRule) const
{
	const FString& Type = Input.ProcessFlow.FindChecked(Vehicle.Order.Model)[Vehicle.ProcessIndex];

	// 규칙별 비교 값. 작을수록 좋다.
	auto Score = [this, &Vehicle](const FCell& Cell, const FString& Rule) -> double
	{
		if (Rule == TEXT("noSetup"))
		{
			return Cell.LastModel == Vehicle.Order.Model ? 0.0 : 1.0;
		}
		if (Rule == TEXT("shortestWait"))
		{
			return ExpectedWait(Cell, Vehicle.Order.Model);
		}
		if (Rule == TEXT("dedicated") || Rule == TEXT("powertrainDedicated"))
		{
			// 파워트레인 전담: 셋업이 파워트레인에 따라 갈리는 셀 종류에서만 적용한다.
			// 같은 종류 셀을 순서대로 세어 짝수 번째는 HEV 전담, 홀수 번째는 EV 전담으로 본다.
			const FCELLOSimSetupRule* SetupRule = Input.SetupRules.Find(Cell.Def.Type);
			const FCELLOSimModelDef* ModelDef = Input.Models.Find(Vehicle.Order.Model);
			if (!SetupRule || !ModelDef || SetupRule->ModelChange >= 0.0 || SetupRule->OtherPowertrain <= SetupRule->SamePowertrain)
			{
				return 0.0;
			}
			const int32 CellIndex = static_cast<int32>(&Cell - Cells.GetData());
			int32 Ordinal = 0;
			for (int32 K = 0; K < CellIndex; ++K)
			{
				if (Cells[K].Def.Type == Cell.Def.Type)
				{
					++Ordinal;
				}
			}
			const bool bHevCell = (Ordinal % 2) == 0;
			return bHevCell == (ModelDef->Powertrain == TEXT("HEV")) ? 0.0 : 1.0;
		}
		// nearest: 지금 있는 지점(입고 또는 셀)에서 셀 도착 지점까지의 최단 거리.
		// 길 표가 없으면 모든 셀이 같아 구별하지 않는다.
		return RouteDistance(Vehicle.Cell, static_cast<int32>(&Cell - Cells.GetData()));
	};

	int32 Best = INDEX_NONE;
	OutRule.Reset();
	for (int32 Index = 0; Index < Cells.Num(); ++Index)
	{
		if (Cells[Index].Def.Type != Type)
		{
			continue;
		}
		if (Best == INDEX_NONE)
		{
			Best = Index;
			continue;
		}
		for (const FString& Rule : Input.CellRules)
		{
			const double Mine = Score(Cells[Index], Rule);
			const double Theirs = Score(Cells[Best], Rule);
			if (!FMath::IsNearlyEqual(Mine, Theirs))
			{
				OutRule = Rule;
				if (Mine < Theirs)
				{
					Best = Index;
				}
				break;
			}
		}
	}
	checkf(Best != INDEX_NONE, TEXT("공정 %s를 처리할 셀이 없습니다"), *Type);
	return Best;
}

double FCELLOSimCore::ExpectedWait(const FCell& Cell, const FString& Model) const
{
	double Wait = 0.0;
	FString Previous = Cell.LastModel;

	if (Cell.Current != INDEX_NONE)
	{
		const FVehicle& Current = Vehicles[Cell.Current];
		if (Current.State == EState::Setup)
		{
			Wait += Current.Time - Now + WorkTime(Current, Cell.Def.Type);
		}
		else if (Current.State == EState::Working)
		{
			Wait += Current.Time - Now;
		}
		else if (Current.State == EState::WaitingMove || Current.State == EState::Done)
		{
			Wait += FMath::Max(0.0, Current.Time - Now);
		}
	}

	for (const int32 Index : Cell.Reserved)
	{
		const FVehicle& Other = Vehicles[Index];
		// 아직 작업을 시작하지 않은 차(이동 중, 대기 중)
		if (Index != Cell.Current && (Other.State == EState::WaitingMove || Other.State == EState::Moving || Other.State == EState::Queued))
		{
			Wait += SetupTime(Cell, Previous, Other.Order.Model) + WorkTime(Other, Cell.Def.Type);
			Previous = Other.Order.Model;
		}
	}
	return Wait + SetupTime(Cell, Previous, Model);
}

double FCELLOSimCore::SetupTime(const FCell& Cell, const FString& FromModel, const FString& ToModel) const
{
	// 처음 쓰는 셀은 셋업이 없다.
	if (FromModel.IsEmpty() || FromModel == ToModel)
	{
		return 0.0;
	}
	if (Input.SetupRules.IsEmpty())
	{
		return Input.SetupTimeSec.FindRef(Cell.Def.Type);
	}
	const FCELLOSimSetupRule* Rule = Input.SetupRules.Find(Cell.Def.Type);
	if (!Rule)
	{
		return 0.0;
	}
	if (Rule->ModelChange >= 0.0)
	{
		return Rule->ModelChange;
	}
	const FCELLOSimModelDef* From = Input.Models.Find(FromModel);
	const FCELLOSimModelDef* To = Input.Models.Find(ToModel);
	const bool bSame = From && To && From->Powertrain == To->Powertrain;
	return FMath::Max(0.0, bSame ? Rule->SamePowertrain : Rule->OtherPowertrain);
}

double FCELLOSimCore::WorkTime(const FVehicle& Vehicle, const FString& CellType) const
{
	if (const double* Std = Vehicle.Order.StdSec.Find(CellType))
	{
		return *Std;
	}
	if (Input.Models.IsEmpty())
	{
		return Input.WorkTimeSec.FindRef(CellType);
	}
	double Seconds = Input.Models.FindChecked(Vehicle.Order.Model).WorkSec.FindRef(CellType);
	for (const FString& Option : Vehicle.Order.Options)
	{
		if (const TMap<FString, double>* Add = Input.OptionAddSec.Find(Option))
		{
			Seconds += Add->FindRef(CellType);
		}
	}
	return Seconds;
}

bool FCELLOSimCore::HasRoom(int32 CellIndex) const
{
	const FCell& Cell = Cells[CellIndex];
	return Cell.Reserved.Num() < 1 + Input.BufferSize.FindRef(Cell.Def.Type);
}

int32 FCELLOSimCore::FindFreeAgv() const
{
	int32 Best = INDEX_NONE;
	for (int32 Index = 0; Index < Agvs.Num(); ++Index)
	{
		if (Agvs[Index].bFree && (Best == INDEX_NONE || Agvs[Index].FreeSince < Agvs[Best].FreeSince))
		{
			Best = Index;
		}
	}
	return Best;
}

void FCELLOSimCore::BeginMove(int32 VehicleIndex, int32 CellIndex)
{
	FVehicle& Vehicle = Vehicles[VehicleIndex];
	Cells[CellIndex].Reserved.Add(VehicleIndex);
	Vehicle.Target = CellIndex;
	Vehicle.State = EState::WaitingMove;
	ScheduleTrip(VehicleIndex, CellIndex);
}

void FCELLOSimCore::ScheduleTrip(int32 VehicleIndex, int32 Target)
{
	FVehicle& Vehicle = Vehicles[VehicleIndex];
	FAgv& Agv = Agvs[Vehicle.Agv];
	FAgv::FTrip Trip;
	Trip.VehicleIndex = VehicleIndex;
	Trip.Target = Target;
	Trip.Duration = MoveTime(Vehicle.Cell, Target, &Trip.Route, &Trip.Distance);
	Trip.Departure = Now;
	if (Input.bEnableTraffic && !Trip.Route.IsEmpty())
	{
		TArray<FString> Path;
		Trip.Route.ParseIntoArray(Path, TEXT(">"));
		Trip.Departure = Traffic.Reserve(Path, Routes.PathOffsets(Path), Now, Trip.Duration,
			Input.StepSec, Input.AgvClearanceCm / Input.AgvSpeedCmPerSec);
	}
	Trip.Wait = Trip.Departure - Now;
	Vehicle.Time = Trip.Departure;
	Agv.PendingTrip = MoveTemp(Trip);
	if (Agv.PendingTrip->Wait > 0.0)
	{
		AddEvent(TEXT("agv.blockStart"), Target == INDEX_NONE ? nullptr : &Vehicle, Vehicle.Cell, Vehicle.Agv);
	}
	else
	{
		DepartTrip(Vehicle.Agv);
	}
}

void FCELLOSimCore::DepartReadyAgvs()
{
	for (int32 Index = 0; Index < Agvs.Num(); ++Index)
	{
		if (Agvs[Index].PendingTrip.IsSet() && Agvs[Index].PendingTrip->Departure <= Now)
		{
			DepartTrip(Index);
		}
	}
}

void FCELLOSimCore::DepartTrip(int32 AgvIndex)
{
	FAgv& Agv = Agvs[AgvIndex];
	const FAgv::FTrip Trip = MoveTemp(Agv.PendingTrip.GetValue());
	Agv.PendingTrip.Reset();
	FVehicle& Vehicle = Vehicles[Trip.VehicleIndex];
	const bool bReturning = Trip.Target == INDEX_NONE;
	if (Trip.Wait > 0.0)
	{
		AddEvent(TEXT("agv.blockEnd"), bReturning ? nullptr : &Vehicle, Vehicle.Cell, AgvIndex).DurationSec = Now - (Trip.Departure - Trip.Wait);
	}
	if (Vehicle.Cell != INDEX_NONE)
	{
		LeaveCell(Trip.VehicleIndex);
		if (Vehicle.Cell == Trip.Target)
		{
			Cells[Trip.Target].Reserved.Add(Trip.VehicleIndex);
		}
	}
	if (bReturning)
	{
		Agv.FreeSince = Now + Trip.Duration;
	}
	else
	{
		Vehicle.State = EState::Moving;
		Vehicle.Time = Now + Trip.Duration;
	}
	FCELLOSimEvent& Depart = AddEvent(bReturning ? TEXT("agv.returnStart") : TEXT("agv.depart"),
		bReturning ? nullptr : &Vehicle, Trip.Target, AgvIndex, FString(), Trip.Route, Trip.Distance);
	Depart.From = CellName(Vehicle.Cell);
	Depart.To = CellName(Trip.Target);
}

void FCELLOSimCore::BeginWork(int32 VehicleIndex)
{
	FVehicle& Vehicle = Vehicles[VehicleIndex];
	double Duration = WorkTime(Vehicle, Cells[Vehicle.Cell].Def.Type);
	if (Input.WorkTimePct > 0.0)
	{
		const double Range = Input.WorkTimePct / 100.0;
		Duration *= 1.0 + Random.FRandRange(-Range, Range);
	}
	Vehicle.State = EState::Working;
	Vehicle.Time = Now + Duration;
	AddEvent(TEXT("vehicle.cellIn"), &Vehicle, Vehicle.Cell, Vehicle.Agv);
}

void FCELLOSimCore::LeaveCell(int32 VehicleIndex)
{
	FVehicle& Vehicle = Vehicles[VehicleIndex];
	Cells[Vehicle.Cell].Reserved.Remove(VehicleIndex);
	Cells[Vehicle.Cell].Current = INDEX_NONE;
}

FString FCELLOSimCore::PointOf(int32 CellIndex) const
{
	return CellIndex == INDEX_NONE ? EntryPoint : CellPoint.FindRef(Cells[CellIndex].Def.CellId);
}

double FCELLOSimCore::RouteDistance(int32 FromCell, int32 ToCell) const
{
	double Distance = 0.0;
	if (Input.Points.IsEmpty() || !Routes.Find(PointOf(FromCell), PointOf(ToCell), Distance))
	{
		return 0.0;
	}
	return Distance;
}

double FCELLOSimCore::MoveTime(int32 FromCell, int32 ToCell, FString* OutRoute, double* OutDistance) const
{
	if (Input.Points.IsEmpty())
	{
		return Input.TravelTimeSec;
	}
	double Distance = 0.0;
	TArray<FString> Path;
	verify(Routes.Find(PointOf(FromCell), PointOf(ToCell), Distance, &Path));
	if (OutRoute)
	{
		*OutRoute = FString::Join(Path, TEXT(">"));
	}
	if (OutDistance)
	{
		*OutDistance = Distance;
	}
	// 이동 시간은 StepSec의 배수로 올린다.
	const double Seconds = Distance / Input.AgvSpeedCmPerSec;
	return FMath::CeilToDouble(Seconds / Input.StepSec - KINDA_SMALL_NUMBER) * Input.StepSec;
}

FString FCELLOSimCore::CellName(int32 CellIndex) const
{
	return CellIndex == INDEX_NONE ? FString(TEXT("IN")) : Cells[CellIndex].Def.CellId;
}

FCELLOSimEvent& FCELLOSimCore::AddEvent(const TCHAR* Kind, const FVehicle* Vehicle, int32 CellIndex, int32 AgvIndex, const FString& Rule, const FString& Route, double Distance)
{
	FCELLOSimEvent& Event = Events.AddDefaulted_GetRef();
	Event.Time = Now;
	Event.Kind = Kind;
	Event.VehicleId = Vehicle ? Vehicle->Order.VehicleId : FString();
	Event.CellId = CellIndex != INDEX_NONE ? Cells[CellIndex].Def.CellId : FString();
	Event.AgvId = AgvIndex != INDEX_NONE ? AgvName(AgvIndex) : FString();
	Event.Rule = Rule;
	Event.Route = Route;
	Event.Distance = Distance;
	return Event;
}

FString FCELLOSimCore::AgvName(int32 AgvIndex)
{
	return FString::Printf(TEXT("AGV-%02d"), AgvIndex + 1);
}
