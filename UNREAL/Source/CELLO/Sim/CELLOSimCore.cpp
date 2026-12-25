#include "CELLOSimCore.h"

FCELLOSimCore::FCELLOSimCore(const FCELLOSimInput& InInput, FCELLOSimBottleneckPlan::FMemo* PlanMemo)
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
	StatusChanges = Input.CellStatusChanges;
	StatusChanges.StableSort([](const FCELLOSimCellStatusChange& A, const FCELLOSimCellStatusChange& B) { return A.Time < B.Time; });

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

	if (Input.bHasStrategy)
	{
		FString Error;
		Strategy = CELLOSimStrategy::Create(Input.Strategy, Error);
		checkf(Strategy.IsValid(), TEXT("전략 지시서 오류: %s"), *Error);
		FindBottleneck();
		if (Strategy->WantsPlan())
		{
			Strategy->SetPlan(BuildPlan(PlanMemo));
		}
	}
}

void FCELLOSimCore::Step()
{
	UpdateCellStatus();
	DepartReadyAgvs();
	ReturnAgvs();
	FinishWork();
	MoveBlocked();
	Arrive();
	StartWork();
	Release();
	if (Input.bExternalCompletion && IsHolding())
	{
		// 확인되지 않은 도착·복귀가 있으면 시간을 더 보내지 않는다.
		return;
	}
	const double Before = Now;
	Now += Input.StepSec;
	HoldDownWork(Before);
}

bool FCELLOSimCore::IsHolding() const
{
	if (!Input.bExternalCompletion)
	{
		return false;
	}
	for (const FVehicle& Vehicle : Vehicles)
	{
		if ((Vehicle.State == EState::Moving && !Vehicle.bArrivalConfirmed)
			|| (Vehicle.State == EState::Working && !Vehicle.bWorkConfirmed))
		{
			if (Vehicle.Time <= Now)
			{
				return true;
			}
		}
	}
	return Agvs.ContainsByPredicate([this](const FAgv& Agv)
	{
		return Agv.bReturning && !Agv.PendingTrip.IsSet() && Agv.FreeSince <= Now && !Agv.bReturnConfirmed;
	});
}

TArray<FCELLOSimCore::FInFlight> FCELLOSimCore::GetInFlight() const
{
	TArray<FInFlight> Out;
	for (const FVehicle& Vehicle : Vehicles)
	{
		if (Vehicle.State == EState::Moving && !Vehicle.bArrivalConfirmed)
		{
			Out.Add({ TEXT("move"), Vehicle.Order.VehicleId, AgvName(Vehicle.Agv), Vehicle.Time, Vehicle.Time <= Now });
		}
	}
	for (const FVehicle& Vehicle : Vehicles)
	{
		if (Vehicle.State == EState::Working && !Vehicle.bWorkConfirmed)
		{
			Out.Add({ TEXT("work"), Vehicle.Order.VehicleId, AgvName(Vehicle.Agv), Vehicle.Time, Vehicle.Time <= Now });
		}
	}
	for (int32 Index = 0; Index < Agvs.Num(); ++Index)
	{
		const FAgv& Agv = Agvs[Index];
		if (Agv.bReturning && !Agv.PendingTrip.IsSet() && !Agv.bReturnConfirmed)
		{
			Out.Add({ TEXT("return"), FString(), AgvName(Index), Agv.FreeSince, Agv.FreeSince <= Now });
		}
	}
	return Out;
}

bool FCELLOSimCore::ConfirmArrival(const FString& VehicleId, double ActualTime)
{
	for (FVehicle& Vehicle : Vehicles)
	{
		if (Vehicle.Order.VehicleId == VehicleId && Vehicle.State == EState::Moving && !Vehicle.bArrivalConfirmed)
		{
			Vehicle.bArrivalConfirmed = true;
			Vehicle.Time = FMath::Max(Vehicle.Time, ActualTime);
			return true;
		}
	}
	return false;
}

bool FCELLOSimCore::ConfirmWorkDone(const FString& VehicleId, double ActualTime)
{
	for (FVehicle& Vehicle : Vehicles)
	{
		if (Vehicle.Order.VehicleId == VehicleId && Vehicle.State == EState::Working && !Vehicle.bWorkConfirmed)
		{
			Vehicle.bWorkConfirmed = true;
			Vehicle.Time = FMath::Max(Vehicle.Time, ActualTime);
			return true;
		}
	}
	return false;
}

bool FCELLOSimCore::ConfirmReturn(const FString& AgvId, double ActualTime)
{
	for (int32 Index = 0; Index < Agvs.Num(); ++Index)
	{
		FAgv& Agv = Agvs[Index];
		if (AgvName(Index) == AgvId && Agv.bReturning && !Agv.PendingTrip.IsSet() && !Agv.bReturnConfirmed)
		{
			Agv.bReturnConfirmed = true;
			Agv.FreeSince = FMath::Max(Agv.FreeSince, ActualTime);
			return true;
		}
	}
	return false;
}

bool FCELLOSimCore::IsSettled() const
{
	return IsFinished() && !Agvs.ContainsByPredicate([](const FAgv& Agv) { return Agv.bReturning; });
}

bool FCELLOSimCore::RunToEnd(double MaxTime)
{
	while (!IsFinished() && Now <= MaxTime)
	{
		if (IsHolding())
		{
			return false;
		}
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
		if (Agv.bReturning && !Agv.PendingTrip.IsSet() && Agv.FreeSince <= Now && (!Input.bExternalCompletion || Agv.bReturnConfirmed))
		{
			Agv.bReturnConfirmed = false;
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
		if (Vehicle.State != EState::Working || Vehicle.Time > Now || (Input.bExternalCompletion && !Vehicle.bWorkConfirmed))
		{
			continue;
		}
		Vehicle.bWorkConfirmed = false;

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
			const int32 WouldBe = IsAnyCellDown() ? SelectCell(Vehicle, Rule, true) : INDEX_NONE;
			Vehicle.Target = SelectCell(Vehicle, Rule);
			Vehicle.State = EState::Blocked;
			Vehicle.BlockedSince = Now;
			AddEvent(TEXT("vehicle.cellSelected"), &Vehicle, Vehicle.Target, Vehicle.Agv, Rule);
			ReportRedirect(Vehicle, WouldBe, Vehicle.Target);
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
		if (Vehicle.State == EState::Moving && Vehicle.Time <= Now && (!Input.bExternalCompletion || Vehicle.bArrivalConfirmed))
		{
			Vehicle.bArrivalConfirmed = false;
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
		if (Cell.bDown)
		{
			// 고장 난 셀은 새 작업을 시작하지 않는다. 앞에 선 차는 복구를 기다린다.
			for (FVehicle& Vehicle : Vehicles)
			{
				if (Vehicle.State == EState::Queued && Vehicle.Cell == CellIndex && !Vehicle.bReportedRecoveryWait)
				{
					Vehicle.bReportedRecoveryWait = true;
					AddEvent(TEXT("vehicle.recoveryWait"), &Vehicle, CellIndex, Vehicle.Agv);
				}
			}
			continue;
		}
		if (Cell.Current != INDEX_NONE)
		{
			continue;
		}

		// 먼저 도착한 차, 같으면 투입 순서(Vehicles 배열 순). 전략이 있으면 전략의 셀 수락 규칙.
		int32 Next = INDEX_NONE;
		if (Strategy.IsValid())
		{
			Next = PickQueuedByStrategy(CellIndex);
		}
		else
		{
			for (int32 Index = 0; Index < Vehicles.Num(); ++Index)
			{
				const FVehicle& Vehicle = Vehicles[Index];
				if (Vehicle.State == EState::Queued && Vehicle.Cell == CellIndex
					&& (Next == INDEX_NONE || Vehicle.Time < Vehicles[Next].Time))
				{
					Next = Index;
				}
			}
		}
		if (Next == INDEX_NONE)
		{
			continue;
		}

		FVehicle& Vehicle = Vehicles[Next];
		Cell.Current = Next;
		Vehicle.bReportedRecoveryWait = false;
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
	if (Strategy.IsValid())
	{
		ReleaseByStrategy();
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
		const int32 WouldBe = IsAnyCellDown() ? SelectCell(Vehicle, Rule, true) : INDEX_NONE;
		const int32 Cell = SelectCell(Vehicle, Rule);
		if (!HasRoom(Cell))
		{
			return;
		}

		Agvs[Agv].bFree = false;
		Vehicle.Agv = Agv;
		AddEvent(TEXT("vehicle.released"), &Vehicle, INDEX_NONE, Agv);
		AddEvent(TEXT("vehicle.cellSelected"), &Vehicle, Cell, Agv, Rule);
		ReportRedirect(Vehicle, WouldBe, Cell);
		Vehicle.Target = Cell;
		BeginMove(Index, Cell);
		if (Vehicle.State == EState::WaitingMove)
		{
			return;
		}
	}
}

int32 FCELLOSimCore::SelectCell(const FVehicle& Vehicle, FString& OutRule, bool bIgnoreDown)
{
	if (Strategy.IsValid())
	{
		return SelectCellByStrategy(Vehicle, OutRule, bIgnoreDown);
	}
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
		if (Cells[Index].Def.Type != Type || (!bIgnoreDown && IsExcluded(Index)))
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

bool FCELLOSimCore::HasSpace(int32 CellIndex) const
{
	const FCell& Cell = Cells[CellIndex];
	// 고장 나서 비어 있는 셀에는 들어갈 수 없다. 셀 앞 대기 칸만 센다.
	const int32 Inside = Cell.bDown && Cell.Current == INDEX_NONE ? 0 : 1;
	return Cell.Reserved.Num() < Inside + Input.BufferSize.FindRef(Cell.Def.Type);
}

bool FCELLOSimCore::HasRoom(int32 CellIndex) const
{
	// 규칙 기반 대응에서는 고장 난 셀로 새로 보내지 않는다. 대신할 셀이 없으면 지금 자리에서 기다린다.
	return HasSpace(CellIndex) && !(Input.bAvoidDownCells && Cells[CellIndex].bDown);
}

// ---- 셀 고장·복구 (docs/21) ----

void FCELLOSimCore::UpdateCellStatus()
{
	// 복구를 먼저 본다. 같은 시각에 복구와 새 고장이 겹치면 고장이 남는다.
	for (const FCell& Cell : Cells)
	{
		if (Cell.bDown && Cell.RecoverAt >= 0.0 && Cell.RecoverAt <= Now)
		{
			FCELLOSimCellStatusChange Recovery;
			Recovery.CellId = Cell.Def.CellId;
			Recovery.bAvailable = true;
			Recovery.Source = Cell.DownBy;
			ApplyCellStatus(Recovery);
		}
	}
	for (; NextStatusChange < StatusChanges.Num() && StatusChanges[NextStatusChange].Time <= Now; ++NextStatusChange)
	{
		ApplyCellStatus(StatusChanges[NextStatusChange]);
	}
}

bool FCELLOSimCore::ApplyCellStatus(const FCELLOSimCellStatusChange& Change)
{
	int32 CellIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Cells.Num(); ++Index)
	{
		if (Cells[Index].Def.CellId == Change.CellId)
		{
			CellIndex = Index;
		}
	}
	if (CellIndex == INDEX_NONE || Cells[CellIndex].bDown != Change.bAvailable)
	{
		return false;
	}

	FCell& Cell = Cells[CellIndex];
	const double DownSince = Cell.DownSince;
	Cell.bDown = !Change.bAvailable;
	Cell.DownSince = Now;
	Cell.RecoverAt = Cell.bDown && Change.DurationSec > 0.0 ? Now + Change.DurationSec : -1.0;
	Cell.DownBy = Change.ScenarioId.IsEmpty() ? Change.Source : Change.Source + TEXT(":") + Change.ScenarioId;
	{
		FCELLOSimEvent& Event = AddEvent(Cell.bDown ? TEXT("cell.down") : TEXT("cell.up"), nullptr, CellIndex, INDEX_NONE, Cell.DownBy);
		Event.From = Cell.bDown ? TEXT("AVAILABLE") : TEXT("UNAVAILABLE");
		Event.To = Cell.bDown ? TEXT("UNAVAILABLE") : TEXT("AVAILABLE");
		// 고장: 예정된 지속시간(모르면 0). 복구: 실제로 멈춰 있던 시간.
		Event.DurationSec = Cell.bDown ? FMath::Max(0.0, Change.DurationSec) : Now - DownSince;
	}
	if (Cell.Current != INDEX_NONE)
	{
		// 하던 작업은 그 자리에서 멈췄다가 이어서 한다. 이 시각에 이미 끝난 작업은 그대로 끝난다.
		const FVehicle& Vehicle = Vehicles[Cell.Current];
		if ((Vehicle.State == EState::Setup || Vehicle.State == EState::Working) && Vehicle.Time > Now)
		{
			AddEvent(Cell.bDown ? TEXT("vehicle.workPaused") : TEXT("vehicle.workResumed"), &Vehicle, CellIndex, Vehicle.Agv).DurationSec = Vehicle.Time - Now;
		}
	}
	if (Input.bAvoidDownCells)
	{
		ReselectBlocked();
	}
	return true;
}

bool FCELLOSimCore::DelayCellWork(const FString& CellId, double ExtraSec, const FString& Source)
{
	FCell* Cell = Cells.FindByPredicate([&CellId](const FCell& Item) { return Item.Def.CellId == CellId; });
	if (!Cell || !FMath::IsFinite(ExtraSec) || ExtraSec <= 0.0)
	{
		return false;
	}
	if (Cell->Current != INDEX_NONE && Vehicles[Cell->Current].State == EState::Working && Vehicles[Cell->Current].Time > Now)
	{
		FVehicle& Vehicle = Vehicles[Cell->Current];
		Vehicle.Time += ExtraSec;
		AddEvent(TEXT("vehicle.workDelayed"), &Vehicle, Vehicle.Cell, Vehicle.Agv, Source).DurationSec = ExtraSec;
	}
	else
	{
		// 비어 있거나 셋업 중이거나 이미 끝난 작업이면 다음에 시작하는 작업이 늘어난다.
		Cell->PendingDelay += ExtraSec;
		Cell->DelayBy = Source;
	}
	return true;
}

void FCELLOSimCore::HoldDownWork(double Before)
{
	for (const FCell& Cell : Cells)
	{
		if (!Cell.bDown || Cell.Current == INDEX_NONE)
		{
			continue;
		}
		FVehicle& Vehicle = Vehicles[Cell.Current];
		if ((Vehicle.State == EState::Setup || Vehicle.State == EState::Working) && Vehicle.Time > Before)
		{
			Vehicle.Time += Now - Before;
		}
	}
}

void FCELLOSimCore::ReselectBlocked()
{
	for (FVehicle& Vehicle : Vehicles)
	{
		// 이미 출발한 차(이동 중, 셀 앞 대기)는 바꾸지 않는다. 다음 셀로 떠나지 못하고 있는 차만 다시 고른다.
		if (Vehicle.State != EState::Blocked || !Cells[Vehicle.Target].bDown || !HasUsableCell(Cells[Vehicle.Target].Def.Type))
		{
			continue;
		}
		if (Vehicle.AssignedCell != INDEX_NONE)
		{
			FCell& Old = Cells[Vehicle.AssignedCell];
			Old.AssignedWork -= Vehicle.AssignedWork;
			--Old.AssignedCount;
			Old.AssignedSetup -= Vehicle.AssignedSetup;
			Vehicle.AssignedCell = INDEX_NONE;
		}
		const int32 OldTarget = Vehicle.Target;
		FString Rule;
		Vehicle.Target = SelectCell(Vehicle, Rule);
		AddEvent(TEXT("vehicle.cellSelected"), &Vehicle, Vehicle.Target, Vehicle.Agv, Rule);
		FCELLOSimEvent& Event = AddEvent(TEXT("vehicle.reassigned"), &Vehicle, Vehicle.Target, Vehicle.Agv, Rule);
		Event.From = CellName(OldTarget);
		Event.To = CellName(Vehicle.Target);
	}
}

bool FCELLOSimCore::HasUsableCell(const FString& Type) const
{
	return Cells.ContainsByPredicate([&Type](const FCell& Cell) { return Cell.Def.Type == Type && !Cell.bDown; });
}

bool FCELLOSimCore::IsAnyCellDown() const
{
	return Cells.ContainsByPredicate([](const FCell& Cell) { return Cell.bDown; });
}

bool FCELLOSimCore::IsExcluded(int32 CellIndex) const
{
	return Input.bAvoidDownCells && Cells[CellIndex].bDown && HasUsableCell(Cells[CellIndex].Def.Type);
}

void FCELLOSimCore::ReportRedirect(const FVehicle& Vehicle, int32 WouldBe, int32 Chosen)
{
	if (WouldBe != INDEX_NONE && Cells[WouldBe].bDown && WouldBe != Chosen)
	{
		FCELLOSimEvent& Event = AddEvent(TEXT("vehicle.redirected"), &Vehicle, Chosen, Vehicle.Agv, TEXT("CELL_DOWN"));
		Event.From = CellName(WouldBe);
		Event.To = CellName(Chosen);
	}
}

bool FCELLOSimCore::IsCellDown(const FString& CellId) const
{
	return Cells.ContainsByPredicate([&CellId](const FCell& Cell) { return Cell.bDown && Cell.Def.CellId == CellId; });
}

double FCELLOSimCore::GetCellRecoverAt(const FString& CellId) const
{
	const FCell* Cell = Cells.FindByPredicate([&CellId](const FCell& Item) { return Item.bDown && Item.Def.CellId == CellId; });
	return Cell ? Cell->RecoverAt : -1.0;
}

FString FCELLOSimCore::DescribeUnfinished() const
{
	int32 Left = 0;
	for (const FVehicle& Vehicle : Vehicles)
	{
		Left += Vehicle.State != EState::Done ? 1 : 0;
	}
	if (Left == 0)
	{
		return FString();
	}
	FString Text = FString::Printf(TEXT("%.0f초에 %d대가 끝나지 않음"), Now, Left);
	for (const FCell& Cell : Cells)
	{
		if (Cell.bDown)
		{
			Text += FString::Printf(TEXT(", %s 고장(%.0f초부터, 묶인 차 %d대, %s)"), *Cell.Def.CellId, Cell.DownSince, Cell.Reserved.Num(),
				Cell.RecoverAt >= 0.0 ? TEXT("복구 예정 있음") : TEXT("복구 신호를 기다림"));
		}
	}
	return Text;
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
		Agv.bReturnConfirmed = false;
		Agv.FreeSince = Now + Trip.Duration;
	}
	else
	{
		Vehicle.State = EState::Moving;
		Vehicle.bArrivalConfirmed = false;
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
	Vehicle.bWorkConfirmed = false;
	Vehicle.Time = Now + Duration;
	// 화면이 팔 동작 길이를 정할 수 있게 작업 시간(초)을 싣는다. 셋업 시간은 vehicle.setup 사건에 있다.
	AddEvent(TEXT("vehicle.cellIn"), &Vehicle, Vehicle.Cell, Vehicle.Agv).DurationSec = Duration;
	FCell& Cell = Cells[Vehicle.Cell];
	if (Cell.PendingDelay > 0.0)
	{
		// 작업 시간(cellIn)은 정해진 값 그대로 두고, 늘어난 만큼은 따로 알린다.
		Vehicle.Time += Cell.PendingDelay;
		AddEvent(TEXT("vehicle.workDelayed"), &Vehicle, Vehicle.Cell, Vehicle.Agv, Cell.DelayBy).DurationSec = Cell.PendingDelay;
		Cell.PendingDelay = 0.0;
	}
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


// ---------------------------------------------------------------------------------------------
// 전략 기반 의사결정. Java PlanSim의 releaseByStrategy / selectCellByStrategy / pickQueuedByStrategy / candidate와 같은 식이다.
// ---------------------------------------------------------------------------------------------

bool FCELLOSimCore::IsRequired(int32 VehicleIndex) const
{
	const FString& OrderId = Vehicles[VehicleIndex].Order.OrderId;
	return !OrderId.IsEmpty() && Input.Strategy.RequiredOrderIds.Contains(OrderId);
}

int32 FCELLOSimCore::ActiveCount() const
{
	int32 Count = 0;
	for (const FVehicle& Vehicle : Vehicles)
	{
		if (Vehicle.State != EState::Pending && Vehicle.State != EState::Done)
		{
			++Count;
		}
	}
	return Count;
}

/** 공정 종류별 (총 표준 작업시간 / 셀 수)가 가장 큰 종류. 셋업·이동은 넣지 않은 추정이다. */
void FCELLOSimCore::FindBottleneck()
{
	TMap<FString, double> Load;
	TMap<FString, int32> Count;
	for (const FCell& Cell : Cells)
	{
		++Count.FindOrAdd(Cell.Def.Type);
	}
	for (const FVehicle& Vehicle : Vehicles)
	{
		for (const FString& Type : Input.ProcessFlow.FindChecked(Vehicle.Order.Model))
		{
			Load.FindOrAdd(Type) += WorkTime(Vehicle, Type);
		}
	}
	double Best = -1.0;
	for (const TPair<FString, double>& Pair : Load)
	{
		const double Unit = Pair.Value / FMath::Max(1, Count.FindRef(Pair.Key));
		if (Unit > Best)
		{
			Best = Unit;
			Bottleneck = Pair.Key;
		}
	}
}

TSharedPtr<FCELLOSimBottleneckPlan> FCELLOSimCore::BuildPlan(FCELLOSimBottleneckPlan::FMemo* PlanMemo) const
{
	TArray<int32> BottleneckCellIndexes;
	for (int32 C = 0; C < Cells.Num(); ++C)
	{
		if (Cells[C].Def.Type == Bottleneck)
		{
			BottleneckCellIndexes.Add(C);
		}
	}
	if (BottleneckCellIndexes.Num() != 2)
	{
		return nullptr;
	}

	TArray<FString> Models;
	for (const FVehicle& Vehicle : Vehicles)
	{
		Models.AddUnique(Vehicle.Order.Model);
	}
	TArray<TArray<double>> Setup;
	for (const FString& From : Models)
	{
		TArray<double>& Row = Setup.AddDefaulted_GetRef();
		for (const FString& To : Models)
		{
			Row.Add(SetupTime(Cells[BottleneckCellIndexes[0]], From, To));
			if (Row.Last() != SetupTime(Cells[BottleneckCellIndexes[1]], From, To))
			{
				return nullptr;
			}
		}
	}

	TArray<FCELLOSimBottleneckPlan::FJob> Jobs;
	for (int32 K = 0; K < Vehicles.Num(); ++K)
	{
		const FVehicle& Vehicle = Vehicles[K];
		const TArray<FString>& Flow = Input.ProcessFlow.FindChecked(Vehicle.Order.Model);
		const int32 BottleneckStep = Flow.IndexOfByKey(Bottleneck);
		if (BottleneckStep == INDEX_NONE)
		{
			continue;
		}
		FCELLOSimBottleneckPlan::FJob& Job = Jobs.AddDefaulted_GetRef();
		Job.Vehicle = K;
		Job.Model = Models.IndexOfByKey(Vehicle.Order.Model);
		Job.Work = WorkTime(Vehicle, Bottleneck);
		Job.Due = Vehicle.Order.DueSec >= 0.0 ? Vehicle.Order.DueSec : CELLOSimStrategy::NoDue;
		for (int32 P = 0; P < Flow.Num(); ++P)
		{
			const double Move = MinMoveTime(P == 0 ? FString() : Flow[P - 1], Flow[P]);
			const double Work = WorkTime(Vehicle, Flow[P]);
			if (P <= BottleneckStep)
			{
				Job.Head += Move;
			}
			if (P < BottleneckStep)
			{
				Job.Head += Work;
			}
			if (P > BottleneckStep)
			{
				Job.Tail += Work + Move;
			}
		}
	}
	// 나눔 범위 3%, 후보 300개는 Java와 같은 상수다.
	const double Margin = Strategy->Param(TEXT("planMarginSec"), 3600);
	return PlanMemo
		? FCELLOSimBottleneckPlan::MakeOnce(*PlanMemo, Jobs, Setup, BottleneckCellIndexes, Vehicles.Num(), Margin, 0.03, 300)
		: FCELLOSimBottleneckPlan::Make(Jobs, Setup, BottleneckCellIndexes, Vehicles.Num(), Margin, 0.03, 300);
}

double FCELLOSimCore::MinMoveTime(const FString& FromType, const FString& ToType) const
{
	double Best = TNumericLimits<double>::Max();
	for (int32 To = 0; To < Cells.Num(); ++To)
	{
		if (Cells[To].Def.Type != ToType)
		{
			continue;
		}
		if (FromType.IsEmpty())
		{
			Best = FMath::Min(Best, MoveTime(INDEX_NONE, To));
			continue;
		}
		for (int32 From = 0; From < Cells.Num(); ++From)
		{
			if (Cells[From].Def.Type == FromType)
			{
				Best = FMath::Min(Best, MoveTime(From, To));
			}
		}
	}
	return Best == TNumericLimits<double>::Max() ? 0.0 : Best;
}

int32 FCELLOSimCore::InFlowAt(const FString& Type) const
{
	int32 Count = 0;
	for (const FCell& Cell : Cells)
	{
		if (Cell.Def.Type == Type)
		{
			Count += Cell.Reserved.Num();
		}
	}
	return Count;
}

int32 FCELLOSimCore::CapacityAt(const FString& Type) const
{
	int32 Count = 0;
	for (const FCell& Cell : Cells)
	{
		if (Cell.Def.Type == Type)
		{
			Count += 1 + Input.BufferSize.FindRef(Type);
		}
	}
	return Count;
}

double FCELLOSimCore::BottleneckSetup(const FString& FromModel, const FString& ToModel) const
{
	if (FromModel.IsEmpty())
	{
		return 0.0;
	}
	for (const FCell& Cell : Cells)
	{
		if (Cell.Def.Type == Bottleneck)
		{
			return SetupTime(Cell, FromModel, ToModel);
		}
	}
	return 0.0;
}

/** 납기 - (지금 + 현재 공정부터 남은 표준 작업시간 합). 납기가 없으면 NoDue. */
double FCELLOSimCore::SlackOf(int32 VehicleIndex) const
{
	const FVehicle& Vehicle = Vehicles[VehicleIndex];
	if (Vehicle.Order.DueSec < 0.0)
	{
		return CELLOSimStrategy::NoDue;
	}
	const TArray<FString>& Flow = Input.ProcessFlow.FindChecked(Vehicle.Order.Model);
	double Rest = 0.0;
	for (int32 P = Vehicle.ProcessIndex; P < Flow.Num(); ++P)
	{
		Rest += WorkTime(Vehicle, Flow[P]);
	}
	return Vehicle.Order.DueSec - (Now + Rest);
}

void FCELLOSimCore::WaitAndSetup(const FCell& Cell, const FString& Model, double& OutWait, double& OutSetup) const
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
	}
	for (const int32 Index : Cell.Reserved)
	{
		const FVehicle& Other = Vehicles[Index];
		if (Index != Cell.Current && (Other.State == EState::Moving || Other.State == EState::Queued))
		{
			Wait += SetupTime(Cell, Previous, Other.Order.Model) + WorkTime(Other, Cell.Def.Type);
			Previous = Other.Order.Model;
		}
	}
	OutWait = Wait;
	OutSetup = SetupTime(Cell, Previous, Model);
}

FCELLOSimCandidate FCELLOSimCore::MakeCandidate(int32 VehicleIndex, int32 CellIndex) const
{
	const FVehicle& Vehicle = Vehicles[VehicleIndex];
	const FCell& Cell = Cells[CellIndex];
	const FString& Model = Vehicle.Order.Model;
	const TArray<FString>& Flow = Input.ProcessFlow.FindChecked(Model);

	FCELLOSimCandidate X;
	X.Vehicle = VehicleIndex;
	X.Cell = CellIndex;
	X.Seq = VehicleIndex;
	X.Model = Model;
	X.bRequired = IsRequired(VehicleIndex);
	WaitAndSetup(Cell, Model, X.WaitBefore, X.Setup);
	X.Work = WorkTime(Vehicle, Cell.Def.Type);
	X.Arrival = Now + MoveTime(Vehicle.Cell, CellIndex);
	X.Start = FMath::Max(X.Arrival, Now + X.WaitBefore);
	X.F = X.Start + X.Setup + X.Work;
	for (int32 P = Vehicle.ProcessIndex + 1; P < Flow.Num(); ++P)
	{
		X.Remaining += WorkTime(Vehicle, Flow[P]);
	}
	X.TotalWork = X.Work + X.Remaining;
	if (Vehicle.Order.DueSec >= 0.0)
	{
		X.VehicleSlack = Vehicle.Order.DueSec - (Now + X.TotalWork);
		X.PairSlack = Vehicle.Order.DueSec - (X.F + X.Remaining);
		X.CriticalRatio = (Vehicle.Order.DueSec - Now) / FMath::Max(1.0, X.TotalWork);
	}
	if (Vehicle.ProcessIndex + 1 < Flow.Num())
	{
		const FString& Next = Flow[Vehicle.ProcessIndex + 1];
		double BestWait = TNumericLimits<double>::Max();
		for (int32 C2 = 0; C2 < Cells.Num(); ++C2)
		{
			if (Cells[C2].Def.Type != Next)
			{
				continue;
			}
			double Wait2 = 0.0, Setup2 = 0.0;
			WaitAndSetup(Cells[C2], Model, Wait2, Setup2);
			const double Free = Now + Wait2;
			BestWait = FMath::Min(BestWait, FMath::Max(0.0, Free - (X.F + MoveTime(CellIndex, C2))));
		}
		X.W = BestWait == TNumericLimits<double>::Max() ? 0.0 : BestWait;
	}
	if (!Input.Points.IsEmpty())
	{
		X.Distance = RouteDistance(Vehicle.Cell, CellIndex);
	}
	const int32 BottleneckStep = Flow.IndexOfByKey(Bottleneck);
	for (int32 P = Vehicle.ProcessIndex; P < Flow.Num(); ++P)
	{
		const double Work = WorkTime(Vehicle, Flow[P]);
		if (BottleneckStep < Vehicle.ProcessIndex || P > BottleneckStep)
		{
			X.BnTail += Work;
		}
		else if (P < BottleneckStep)
		{
			X.BnHead += Work;
		}
		else
		{
			X.BnWork = Work;
		}
	}
	X.CellAssigned = Cell.AssignedWork;
	X.CellAssignedCount = Cell.AssignedCount;
	X.CellAssignedSetup = Cell.AssignedSetup;
	if (Vehicle.Order.DueSec >= 0.0)
	{
		X.DueSec = Vehicle.Order.DueSec;
	}
	double Sum = 0.0;
	int32 N = 0;
	for (const FCell& Other : Cells)
	{
		if (Other.Def.Type == Cell.Def.Type)
		{
			Sum += Other.AssignedWork;
			++N;
		}
	}
	X.TypeMeanAssigned = N == 0 ? 0.0 : Sum / N;
	return X;
}

void FCELLOSimCore::ReleaseByStrategy()
{
	while (true)
	{
		TArray<int32> Pending;
		for (int32 K = 0; K < Vehicles.Num(); ++K)
		{
			if (Vehicles[K].State == EState::Pending)
			{
				Pending.Add(K);
			}
		}
		if (Pending.IsEmpty())
		{
			return;
		}
		const int32 MaxWip = static_cast<int32>(Strategy->Param(TEXT("maxWip"), 0));
		if (MaxWip > 0 && ActiveCount() >= MaxWip)
		{
			return;
		}
		if (!Strategy->MayRelease(*this))
		{
			return;
		}
		if (FindFreeAgv() == INDEX_NONE)
		{
			FVehicle& Head = Vehicles[Pending[0]];
			if (!Head.bReportedReleaseWait)
			{
				Head.bReportedReleaseWait = true;
				AddEvent(TEXT("vehicle.releaseWait"), &Head, INDEX_NONE, INDEX_NONE);
			}
			return;
		}

		TArray<int32> Pool;
		if (Strategy->StrictOrder())
		{
			Pool.Add(Pending[0]);
		}
		else
		{
			Pool = Strategy->ReleasePool(Pending, *this);
		}
		// v0.4 납기 보호: 납기 위험 차량은 전략의 후보 범위와 상관없이 후보에 넣고 먼저 비교한다.
		TSet<int32> Risk;
		if (!Strategy->StrictOrder() && Strategy->DueGuard())
		{
			Risk = DueRisk(Pending, Strategy->GuardMarginSec());
			for (const int32 K : Pending)
			{
				if (Risk.Contains(K) && !Pool.Contains(K))
				{
					Pool.Add(K);
				}
			}
		}
		// 필수 주문 차량은 전략의 후보 범위와 상관없이 항상 후보에 넣는다.
		for (const int32 K : Pending)
		{
			if (IsRequired(K) && !Pool.Contains(K))
			{
				Pool.Add(K);
			}
		}

		TOptional<FCELLOSimCandidate> Best;
		for (const int32 K : Pool)
		{
			const FString& Type = Input.ProcessFlow.FindChecked(Vehicles[K].Order.Model)[0];
			TOptional<FCELLOSimCandidate> BestCell;
			for (int32 C = 0; C < Cells.Num(); ++C)
			{
				if (Cells[C].Def.Type != Type || !HasRoom(C))
				{
					continue;
				}
				FCELLOSimCandidate X = MakeCandidate(K, C);
				X.bAtRisk = Risk.Contains(K);
				if (!BestCell.IsSet() || Strategy->CompareCells(X, BestCell.GetValue()) < 0)
				{
					BestCell = X;
				}
			}
			if (BestCell.IsSet() && (!Best.IsSet() || Strategy->CompareVehicles(BestCell.GetValue(), Best.GetValue()) < 0))
			{
				Best = BestCell;
			}
		}
		if (!Best.IsSet())
		{
			return;
		}

		const int32 Agv = FindFreeAgv();
		FVehicle& Vehicle = Vehicles[Best->Vehicle];
		Agvs[Agv].bFree = false;
		Vehicle.Agv = Agv;
		// 고장을 몰랐다면 골랐을 셀. 고장 때문에 달라진 배정만 기록하려고 구한다.
		int32 WouldBe = INDEX_NONE;
		if (IsAnyCellDown())
		{
			TOptional<FCELLOSimCandidate> Other;
			for (int32 C = 0; C < Cells.Num(); ++C)
			{
				if (Cells[C].Def.Type != Cells[Best->Cell].Def.Type || !HasSpace(C))
				{
					continue;
				}
				const FCELLOSimCandidate X = MakeCandidate(Best->Vehicle, C);
				if (!Other.IsSet() || Strategy->CompareCells(X, Other.GetValue()) < 0)
				{
					Other = X;
					WouldBe = C;
				}
			}
		}
		Assign(Best.GetValue());
		AddEvent(TEXT("vehicle.released"), &Vehicle, INDEX_NONE, Agv);
		AddEvent(TEXT("vehicle.cellSelected"), &Vehicle, Best->Cell, Agv, Strategy->Id());
		ReportRedirect(Vehicle, WouldBe, Best->Cell);
		Vehicle.Target = Best->Cell;
		Strategy->OnRelease(Vehicle.Order.Model);
		BeginMove(Best->Vehicle, Best->Cell);
		if (Vehicle.State == EState::WaitingMove)
		{
			// 입고 지점이 비기를 기다리는 동안은 더 투입하지 않는다(교통을 켠 실행에서만 생긴다).
			return;
		}
	}
}

int32 FCELLOSimCore::SelectCellByStrategy(const FVehicle& Vehicle, FString& OutRule, bool bIgnoreDown)
{
	const FString& Type = Input.ProcessFlow.FindChecked(Vehicle.Order.Model)[Vehicle.ProcessIndex];
	const int32 VehicleIndex = static_cast<int32>(&Vehicle - Vehicles.GetData());
	TOptional<FCELLOSimCandidate> Best;
	for (int32 C = 0; C < Cells.Num(); ++C)
	{
		if (Cells[C].Def.Type != Type || (!bIgnoreDown && IsExcluded(C)))
		{
			continue;
		}
		const FCELLOSimCandidate X = MakeCandidate(VehicleIndex, C);
		if (!Best.IsSet() || Strategy->CompareCells(X, Best.GetValue()) < 0)
		{
			Best = X;
		}
	}
	checkf(Best.IsSet(), TEXT("공정 %s를 처리할 셀이 없습니다"), *Type);
	if (!bIgnoreDown)
	{
		Assign(Best.GetValue());
	}
	OutRule = Strategy->Id();
	return Best->Cell;
}

int32 FCELLOSimCore::PickQueuedByStrategy(int32 CellIndex)
{
	TArray<FCELLOSimQueued> Queue;
	for (int32 K = 0; K < Vehicles.Num(); ++K)
	{
		const FVehicle& Vehicle = Vehicles[K];
		if (Vehicle.State != EState::Queued || Vehicle.Cell != CellIndex)
		{
			continue;
		}
		FCELLOSimQueued Q;
		Q.Vehicle = K;
		Q.ArrivedAt = Vehicle.Time;
		Q.Seq = K;
		Q.Model = Vehicle.Order.Model;
		Q.Work = WorkTime(Vehicle, Cells[CellIndex].Def.Type);
		Q.Slack = SlackOf(K);
		Q.bRequired = IsRequired(K);
		Queue.Add(Q);
	}
	if (Queue.IsEmpty())
	{
		return INDEX_NONE;
	}
	// 필수 주문 차량이 기다리고 있으면 그중 납기 여유가 가장 작은 차를 먼저 받는다.
	int32 Required = INDEX_NONE;
	for (int32 I = 0; I < Queue.Num(); ++I)
	{
		if (!Queue[I].bRequired)
		{
			continue;
		}
		if (Required == INDEX_NONE || FCELLOSimStrategy::Cmp(Queue[I].Slack, Queue[Required].Slack) < 0)
		{
			Required = I;
		}
	}
	if (Required != INDEX_NONE)
	{
		return Queue[Required].Vehicle;
	}
	return Queue[Strategy->PickQueued(Cells[CellIndex].LastModel, Queue)].Vehicle;
}


void FCELLOSimCore::Assign(const FCELLOSimCandidate& Candidate)
{
	FCell& Cell = Cells[Candidate.Cell];
	Cell.AssignedWork += Candidate.Work;
	++Cell.AssignedCount;
	Cell.AssignedSetup += Candidate.Setup;
	FVehicle& Vehicle = Vehicles[Candidate.Vehicle];
	Vehicle.AssignedCell = Candidate.Cell;
	Vehicle.AssignedWork = Candidate.Work;
	Vehicle.AssignedSetup = Candidate.Setup;
}

int32 FCELLOSimCore::BottleneckCells() const
{
	int32 Count = 0;
	for (const FCell& Cell : Cells)
	{
		Count += Cell.Def.Type == Bottleneck ? 1 : 0;
	}
	return Count;
}

TSet<int32> FCELLOSimCore::DueRisk(const TArray<int32>& Pending, double Margin) const
{
	TSet<int32> Out;
	const int32 M = BottleneckCells();
	if (M == 0)
	{
		return Out;
	}
	// 이미 투입한 차량의 남은 병목 작업(병목 앞 공정도 포함). 다 더한 다음 한 번 나눈다(Java와 부동소수 순서를 맞춘다).
	double Backlog = 0.0;
	for (const FVehicle& Vehicle : Vehicles)
	{
		if (Vehicle.State == EState::Pending || Vehicle.State == EState::Done)
		{
			continue;
		}
		const int32 Idx = Input.ProcessFlow.FindChecked(Vehicle.Order.Model).IndexOfByKey(Bottleneck);
		if (Idx == INDEX_NONE || Vehicle.ProcessIndex > Idx)
		{
			continue;
		}
		const double Work = WorkTime(Vehicle, Bottleneck);
		if (Vehicle.ProcessIndex == Idx && Vehicle.State == EState::Working)
		{
			Backlog += FMath::Max(0.0, Vehicle.Time - Now);
		}
		else if (Vehicle.ProcessIndex == Idx && Vehicle.State == EState::Setup)
		{
			Backlog += FMath::Max(0.0, Vehicle.Time - Now) + Work;
		}
		else
		{
			Backlog += Work;
		}
	}
	Backlog /= M;
	TArray<int32> ByDue;
	for (const int32 K : Pending)
	{
		if (Vehicles[K].Order.DueSec >= 0.0)
		{
			ByDue.Add(K);
		}
	}
	ByDue.StableSort([this](int32 A, int32 B)
	{
		const double Da = Vehicles[A].Order.DueSec;
		const double Db = Vehicles[B].Order.DueSec;
		return Da != Db ? Da < Db : A < B;
	});
	double Ahead = 0.0;
	for (const int32 K : ByDue)
	{
		const FVehicle& Vehicle = Vehicles[K];
		const TArray<FString>& Flow = Input.ProcessFlow.FindChecked(Vehicle.Order.Model);
		const int32 Idx = Flow.IndexOfByKey(Bottleneck);
		double Head = 0.0, Tail = 0.0, Pb = 0.0;
		for (int32 P = 0; P < Flow.Num(); ++P)
		{
			const double W = WorkTime(Vehicle, Flow[P]);
			if (Idx == INDEX_NONE || P < Idx)
			{
				Head += W;
			}
			else if (P == Idx)
			{
				Pb = W;
			}
			else
			{
				Tail += W;
			}
		}
		const double Est = Now + FMath::Max(Head, Backlog + Ahead) + Pb + Tail;
		if (Est + Margin > Vehicle.Order.DueSec)
		{
			Out.Add(K);
		}
		Ahead += Pb / M;
	}
	return Out;
}
