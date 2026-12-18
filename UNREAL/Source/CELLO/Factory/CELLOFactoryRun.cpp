#include "CELLOFactoryRun.h"

#include "Components/ChildActorComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimLoader.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogCELLOFactory, Log, All);

namespace
{
	// 맵 좌표(cm). L_Dev_hong_FactoryRun의 배치와 같다.
	constexpr double BufferX = -875.0;        // 셀 중심 기준
	constexpr double SlotPitch = 300.0;
	constexpr double AisleX = -1500.0;        // 셀 사이 통로 가운데
	constexpr double SouthLaneX = -1675.0;
	constexpr double NorthLaneX = -1325.0;
	constexpr double InboundAisleX = 1600.0;
	constexpr double OutboundAisleX = 13600.0;
	constexpr double ReturnY = 6100.0;
	constexpr double LaneFirstX = 14400.0;
	constexpr double LanePitch = 600.0;
	constexpr int32 LaneStops = 22;           // 마지막 정지점 x = 1800
	constexpr double WestX = 975.0;
	constexpr double BayX = 520.0;
	constexpr double BayY[] = { 4750.0, 5050.0, 5350.0, 5650.0 };
	constexpr int32 BayCount = UE_ARRAY_COUNT(BayY);
	const FVector2D DropPos(975.0, 4150.0);
	constexpr double DropExitY = 3640.0;
	const FVector2D LiftPos(14150.0, 4930.0);
	constexpr double LiftWaitY = 4560.0;
	constexpr double LiftExitX = 14850.0;

	// AGV 바닥 면적: 양 끝이 둥근 막대(길이 4.9 m, 폭 2.6 m)로 본다.
	constexpr double HalfCore = 115.0;
	constexpr double Clearance = 270.0;

	constexpr double CarOnAgvZ = 32.0;
	constexpr double LiftRaise = 52.0;           // 바퀴 받침이 차를 더 드는 높이. AGV 받침(최고 65 cm)이 그 밑으로 지나간다
	constexpr double RailZ = 560.0;
	constexpr double HangerCarZ = 330.0;      // 레일에 매달려 갈 때 차 원점 높이
	constexpr double HangerPitch = 620.0;
	constexpr double HangerSpeed = 80.0;
	constexpr int32 HangerCount = 5;
	constexpr int32 PartsPerHanger = 8;       // 대차, 틀, 팔 2, 끈 4
	constexpr int32 FinishedStage = 4;

	const TCHAR* const PostNames[] = { TEXT("Jig_FL"), TEXT("Jig_FR"), TEXT("Jig_RL"), TEXT("Jig_RR") };

	/** 차 원점에서 차체 밑 받침점까지의 높이. 차체 4종(A~D)을 E~H가 다시 쓴다. */
	constexpr double SillZ[] = { 32.6, 23.5, 27.3, 20.5 };

	void SetValue(UObject* Object, const TCHAR* Name, double Value)
	{
		FProperty* Property = Object ? Object->GetClass()->FindPropertyByName(Name) : nullptr;
		if (!Property)
		{
			UE_LOG(LogCELLOFactory, Warning, TEXT("%s에 변수 %s가 없습니다"), *GetNameSafe(Object), Name);
			return;
		}
		void* Address = Property->ContainerPtrToValuePtr<void>(Object);
		if (const FBoolProperty* Bool = CastField<FBoolProperty>(Property))
		{
			Bool->SetPropertyValue(Address, Value != 0.0);
		}
		else if (const FNumericProperty* Number = CastField<FNumericProperty>(Property))
		{
			if (Number->IsFloatingPoint())
			{
				Number->SetFloatingPointPropertyValue(Address, Value);
			}
			else
			{
				Number->SetIntPropertyValue(Address, static_cast<int64>(Value));
			}
		}
	}

	void SetObjectValue(UObject* Object, const TCHAR* Name, UObject* Value)
	{
		if (const FObjectPropertyBase* Property = Object ? CastField<FObjectPropertyBase>(Object->GetClass()->FindPropertyByName(Name)) : nullptr)
		{
			Property->SetObjectPropertyValue_InContainer(Object, Value);
		}
	}

	bool GetBoolValue(const UObject* Object, const TCHAR* Name)
	{
		const FBoolProperty* Property = Object ? CastField<FBoolProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
		return Property && Property->GetPropertyValue_InContainer(Object);
	}

	/** 블루프린트 함수를 부른다. 인자는 정수·불리언만 쓴다. */
	void Call(UObject* Object, const TCHAR* Name, std::initializer_list<int32> Args = {})
	{
		UFunction* Function = Object ? Object->FindFunction(Name) : nullptr;
		if (!Function)
		{
			UE_LOG(LogCELLOFactory, Warning, TEXT("%s에 함수 %s가 없습니다"), *GetNameSafe(Object), Name);
			return;
		}
		FStructOnScope Params(Function);
		const int32* Arg = Args.begin();
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm) && Arg != Args.end(); ++It, ++Arg)
		{
			void* Address = It->ContainerPtrToValuePtr<void>(Params.GetStructMemory());
			if (const FBoolProperty* Bool = CastField<FBoolProperty>(*It))
			{
				Bool->SetPropertyValue(Address, *Arg != 0);
			}
			else if (const FNumericProperty* Number = CastField<FNumericProperty>(*It))
			{
				Number->SetIntPropertyValue(Address, static_cast<int64>(*Arg));
			}
		}
		Object->ProcessEvent(Function, Params.GetStructMemory());
	}

	UActorComponent* FindComponent(const AActor* Actor, const TCHAR* Name)
	{
		if (Actor)
		{
			for (UActorComponent* Component : Actor->GetComponents())
			{
				if (Component && Component->GetName() == Name)
				{
					return Component;
				}
			}
		}
		return nullptr;
	}

	UChildActorComponent* CarComponent(const AActor* Agv)
	{
		return Cast<UChildActorComponent>(FindComponent(Agv, TEXT("Car")));
	}

	void ShowAgvCar(const AActor* Agv, bool bShow)
	{
		const UChildActorComponent* Component = CarComponent(Agv);
		if (AActor* Car = Component ? Component->GetChildActor() : nullptr)
		{
			Car->SetActorHiddenInGame(!bShow);
		}
	}

	/** 목표값까지 Step만큼 옮긴다. 다 왔으면 true. */
	bool Approach(double& Value, double Target, double Step)
	{
		Value += FMath::Clamp(Target - Value, -Step, Step);
		return FMath::IsNearlyEqual(Value, Target, 0.001);
	}
}

ACELLOFactoryRun::ACELLOFactoryRun()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ACELLOFactoryRun::BeginPlay()
{
	Super::BeginPlay();
	if (!LoadPlan())
	{
		SetActorTickEnabled(false);
		return;
	}
	// 엔진 기본 상한은 20배다. 30배속을 쓰려고 올린다.
	GetWorldSettings()->MaxGlobalTimeDilation = FMath::Max(GetWorldSettings()->MaxGlobalTimeDilation, 30.f);
	UGameplayStatics::SetGlobalTimeDilation(this, TimeScale);
	PlaceAgvs();
	SetupHangers();
	LiftHeight = -CarOnAgvZ;
	UpdateLift(0.0);
	LiftPads = AddMesh(LiftPadMesh);
}

bool ACELLOFactoryRun::LoadPlan()
{
	FCELLOSimInput Input;
	FString Error;
	if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), PlanDirectory), Input, Error))
	{
		UE_LOG(LogCELLOFactory, Error, TEXT("생산계획을 읽지 못했습니다: %s"), *Error);
		return false;
	}
	if (CellWorks.Num() != Input.Cells.Num() || CellWorks.Contains(nullptr) || Agvs.IsEmpty() || Agvs.Contains(nullptr) || VehicleClasses.Num() < 8)
	{
		UE_LOG(LogCELLOFactory, Error, TEXT("CellWorks %d개(계획 %d개), Agvs %d개, VehicleClasses %d개를 확인하세요"),
			CellWorks.Num(), Input.Cells.Num(), Agvs.Num(), VehicleClasses.Num());
		return false;
	}
	Input.AgvCount = Agvs.Num();

	FCELLOSimCore Core(Input);
	if (!Core.RunToEnd())
	{
		UE_LOG(LogCELLOFactory, Error, TEXT("계획이 시간 안에 끝나지 않습니다"));
		return false;
	}

	TMap<FString, int32> CellByName;
	for (int32 Index = 0; Index < Input.Cells.Num(); ++Index)
	{
		const FCELLOSimCellDef& Def = Input.Cells[Index];
		CellByName.Add(Def.CellId, Index);
		FCell& Cell = Cells.AddDefaulted_GetRef();
		Cell.Pos = FVector2D(CellWorks[Index]->GetActorLocation());
		Cell.SetupSeconds = Input.SetupTimeSec.FindRef(Def.Type);
		SetValue(CellWorks[Index], TEXT("bAutoPlay"), 0.0);
		SetValue(CellWorks[Index], TEXT("WorkSeconds"), FMath::Max(1.0, Input.WorkTimeSec.FindRef(Def.Type)));
	}

	Input.Vehicles.StableSort([](const FCELLOSimVehicleOrder& A, const FCELLOSimVehicleOrder& B) { return A.ReleaseSeq < B.ReleaseSeq; });
	TMap<FString, int32> CarByName;
	for (const FCELLOSimVehicleOrder& Order : Input.Vehicles)
	{
		CarByName.Add(Order.VehicleId, Plan.Num());
		FPlanCar& Car = Plan.AddDefaulted_GetRef();
		Car.Id = Order.VehicleId;
		Car.Type = FMath::Clamp(FCString::Atoi(*Order.Model.Mid(1)) - 1, 0, 7);
		Car.bSunroof = Plan.Num() % 2 == 0;
		Car.bADAS = Car.Type % 4 == 1 || Car.Type % 4 == 2;
	}
	for (const FCELLOSimEvent& Event : Core.GetEvents())
	{
		if (Event.Kind == TEXT("vehicle.cellSelected"))
		{
			Plan[CarByName.FindChecked(Event.VehicleId)].Route.Add(CellByName.FindChecked(Event.CellId));
		}
	}
	UE_LOG(LogCELLOFactory, Log, TEXT("생산계획 %d대, 셀 %d개, AGV %d대"), Plan.Num(), Cells.Num(), Agvs.Num());
	return true;
}

void ACELLOFactoryRun::PlaceAgvs()
{
	for (int32 Index = 0; Index < Agvs.Num(); ++Index)
	{
		FAgv& Agv = AgvStates.AddDefaulted_GetRef();
		Agv.ThinkAt = 0.05 * Index;
		if (Index == 0)
		{
			Agv.Place = EPlace::Drop;
			Agv.Pose = { DropPos, -90.0 };
			DropOwner = Index;
		}
		else if (Index <= BayCount)
		{
			Agv.Place = EPlace::Bay;
			Agv.Index = Index - 1;
			Agv.Pose = { FVector2D(BayX, BayY[Agv.Index]), 180.0 };
		}
		else
		{
			Agv.Place = EPlace::Lane;
			Agv.Index = LaneStops - (Index - BayCount);
			Agv.Pose = { FVector2D(LaneFirstX - LanePitch * Agv.Index, ReturnY), 180.0 };
		}
		Agvs[Index]->SetActorLocationAndRotation(FVector(Agv.Pose.Pos, Agvs[Index]->GetActorLocation().Z), FRotator(0.0, Agv.Pose.Yaw, 0.0));
		ShowAgvCar(Agvs[Index], false);
	}
}

// ---- 이동 ----

void ACELLOFactoryRun::Sample(const FPose& Start, const TArray<FPose>& Path, TArray<FPose>& Out)
{
	FPose From = Start;
	Out.Add(From);
	for (const FPose& To : Path)
	{
		const double Turn = FMath::FindDeltaAngleDegrees(From.Yaw, To.Yaw);
		const int32 Steps = FMath::Max3(1, FMath::CeilToInt32(FVector2D::Distance(From.Pos, To.Pos) / 60.0), FMath::CeilToInt32(FMath::Abs(Turn) / 15.0));
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			const double Alpha = static_cast<double>(Step) / Steps;
			Out.Add({ FMath::Lerp(From.Pos, To.Pos, Alpha), From.Yaw + Turn * Alpha });
		}
		From = To;
	}
}

bool ACELLOFactoryRun::IsFree(int32 AgvIndex, const FPose& Start, const TArray<FPose>& Leg) const
{
	auto Ends = [](const FPose& Pose, FVector& A, FVector& B)
	{
		const double Rad = FMath::DegreesToRadians(Pose.Yaw);
		const FVector Offset(FMath::Cos(Rad) * HalfCore, FMath::Sin(Rad) * HalfCore, 0.0);
		A = FVector(Pose.Pos, 0.0) - Offset;
		B = FVector(Pose.Pos, 0.0) + Offset;
	};

	TArray<FPose> Mine;
	Sample(Start, Leg, Mine);
	TArray<FPose> Theirs;
	for (int32 Other = 0; Other < AgvStates.Num(); ++Other)
	{
		if (Other == AgvIndex)
		{
			continue;
		}
		Theirs.Reset();
		Sample(AgvStates[Other].Pose, AgvStates[Other].Path, Theirs);
		for (const FPose& Their : Theirs)
		{
			FVector A, B;
			Ends(Their, A, B);
			for (const FPose& My : Mine)
			{
				if (FVector2D::DistSquared(My.Pos, Their.Pos) > FMath::Square(Clearance + 2.0 * HalfCore))
				{
					continue;
				}
				FVector C, D, P, Q;
				Ends(My, C, D);
				FMath::SegmentDistToSegmentSafe(A, B, C, D, P, Q);
				if (FVector::DistSquared(P, Q) < FMath::Square(Clearance))
				{
					return false;
				}
			}
		}
	}
	return true;
}

double ACELLOFactoryRun::RemainingToStop(const FAgv& Agv) const
{
	double Distance = 0.0;
	FPose From = Agv.Pose;
	FVector2D Direction = FVector2D::ZeroVector;
	for (const FPose& To : Agv.Path)
	{
		const FVector2D Delta = To.Pos - From.Pos;
		const double Length = Delta.Size();
		if (Length < 0.1 || FMath::Abs(FMath::FindDeltaAngleDegrees(From.Yaw, To.Yaw)) > 0.1)
		{
			break;
		}
		if (Distance > 0.0 && FVector2D::DotProduct(Direction, Delta / Length) < 0.85)
		{
			break;
		}
		Direction = Delta / Length;
		Distance += Length;
		From = To;
	}
	return Distance;
}

void ACELLOFactoryRun::MoveAgv(FAgv& Agv, double Dt)
{
	while (Dt > 0.0 && !Agv.Path.IsEmpty())
	{
		const double Step = FMath::Min(Dt, 0.05);
		Dt -= Step;
		const FPose To = Agv.Path[0];
		const double Turn = FMath::FindDeltaAngleDegrees(Agv.Pose.Yaw, To.Yaw);
		const double Length = FVector2D::Distance(Agv.Pose.Pos, To.Pos);
		if (FMath::Abs(Turn) >= 0.1)
		{
			// 제자리 회전
			Agv.Speed = 0.0;
			const double Accel = AgvTurnSpeed * 1.2;
			Agv.TurnSpeed = FMath::Min3(Agv.TurnSpeed + Accel * Step, static_cast<double>(AgvTurnSpeed), FMath::Sqrt(2.0 * Accel * FMath::Abs(Turn)) + 1.0);
			Agv.Pose.Yaw += FMath::Clamp(Turn, -Agv.TurnSpeed * Step, Agv.TurnSpeed * Step);
			continue;
		}
		Agv.TurnSpeed = 0.0;
		Agv.Pose.Yaw = To.Yaw;
		const double Limit = FMath::Min(static_cast<double>(AgvSpeed), FMath::Sqrt(2.0 * AgvAccel * RemainingToStop(Agv)) + 2.0);
		Agv.Speed = FMath::Min(Agv.Speed + AgvAccel * Step, Limit);
		const double Move = Agv.Speed * Step;
		if (Move >= Length)
		{
			Agv.Pose.Pos = To.Pos;
			Agv.Path.RemoveAt(0);
		}
		else
		{
			Agv.Pose.Pos += (To.Pos - Agv.Pose.Pos) / Length * Move;
		}
	}
	if (Agv.Path.IsEmpty())
	{
		Agv.Speed = 0.0;
	}
}

bool ACELLOFactoryRun::TryGo(int32 AgvIndex, const TArray<FPose>& Leg, EPlace Place, int32 Index, int32 Slot)
{
	// 갈 길 전체가 비어 있을 때만 출발한다. 길 위에서 서로 기다리는 교착이 생기지 않는다.
	FAgv& Agv = AgvStates[AgvIndex];
	if (!IsFree(AgvIndex, Agv.Path.IsEmpty() ? Agv.Pose : Agv.Path.Last(), Leg))
	{
		return false;
	}
	Agv.Path.Append(Leg);
	Agv.Place = Place;
	Agv.Index = Index;
	Agv.Slot = Slot;
	Agv.WaitingSince = Now;
	Agv.bWarned = false;
	SetLight(AgvIndex, 0);
	return true;
}

ACELLOFactoryRun::FPose ACELLOFactoryRun::SlotPose(int32 CellIndex, int32 Slot) const
{
	return { Cells[CellIndex].Pos + FVector2D(BufferX, (Slot - 1) * SlotPitch), 0.0 };
}

void ACELLOFactoryRun::AddRoute(const FPose& From, const FPose& Slot, TArray<FPose>& Out) const
{
	// 첫 통로는 한 줄, 나머지는 남행(서쪽)·북행(동쪽) 두 줄
	const double CellX = Slot.Pos.X - BufferX;
	const double Dy = Slot.Pos.Y - From.Pos.Y;
	const bool bFirst = CellX + AisleX < InboundAisleX;
	if (FMath::Abs(Dy) <= 700.0)
	{
		// 가까우면 돌지 않고 옆걸음으로 맞춘다.
		const double X = bFirst ? InboundAisleX : CellX + AisleX;
		if (FMath::Abs(Dy) > 1.0)
		{
			Out.Add({ FVector2D(X, From.Pos.Y), 0.0 });
			Out.Add({ FVector2D(X, Slot.Pos.Y), 0.0 });
		}
	}
	else
	{
		// 통로 가운데에서 돌고, 가는 동안만 차선으로 붙는다. 버퍼에 선 차와 닿지 않게 하려는 것이다.
		const double TurnX = bFirst ? InboundAisleX : CellX + AisleX;
		const double LaneX = bFirst ? InboundAisleX : CellX + (Dy > 0.0 ? SouthLaneX : NorthLaneX);
		const double Yaw = Dy > 0.0 ? 90.0 : -90.0;
		const double Merge = Dy > 0.0 ? 400.0 : -400.0;
		Out.Add({ FVector2D(TurnX, From.Pos.Y), 0.0 });
		Out.Add({ FVector2D(TurnX, From.Pos.Y), Yaw });
		Out.Add({ FVector2D(LaneX, From.Pos.Y + Merge), Yaw });
		Out.Add({ FVector2D(LaneX, Slot.Pos.Y - Merge), Yaw });
		Out.Add({ FVector2D(TurnX, Slot.Pos.Y), Yaw });
		Out.Add({ FVector2D(TurnX, Slot.Pos.Y), 0.0 });
	}
	Out.Add(Slot);
}

bool ACELLOFactoryRun::TryEnterBuffer(int32 AgvIndex, int32 CellIndex)
{
	// 버퍼가 다 비었으면 가운데(1)로, 아니면 좌우 빈 칸으로 간다.
	FCell& Cell = Cells[CellIndex];
	TArray<int32> Choices;
	if (Cell.Slots[0] == INDEX_NONE && Cell.Slots[1] == INDEX_NONE && Cell.Slots[2] == INDEX_NONE)
	{
		Choices.Add(1);
	}
	else
	{
		for (int32 Slot = 0; Slot < 3; Slot += 2)
		{
			if (Cell.Slots[Slot] == INDEX_NONE)
			{
				Choices.Add(Slot);
			}
		}
	}

	for (const int32 Slot : Choices)
	{
		TArray<FPose> Leg;
		FPose From = AgvStates[AgvIndex].Pose;
		if (AgvStates[AgvIndex].Place == EPlace::Drop)
		{
			From = { FVector2D(DropPos.X, DropExitY), 0.0 };
			Leg.Add({ From.Pos, -90.0 });
			Leg.Add(From);
		}
		AddRoute(From, SlotPose(CellIndex, Slot), Leg);
		if (TryGo(AgvIndex, Leg, EPlace::Buffer, CellIndex, Slot))
		{
			Cell.Slots[Slot] = AgvIndex;
			return true;
		}
	}
	return false;
}

void ACELLOFactoryRun::ThinkAgv(int32 AgvIndex)
{
	FAgv& Agv = AgvStates[AgvIndex];
	// 복귀로와 리프트 앞은 멈추기 전에 다음 구간을 미리 잡아 부드럽게 이어 간다.
	const bool bPassing = Agv.Place == EPlace::Lane || Agv.Place == EPlace::LiftWait;
	if (!Agv.Path.IsEmpty() && !(bPassing && Agv.Path.Num() == 1 && RemainingToStop(Agv) < 160.0))
	{
		return;
	}

	TArray<FPose> Leg;
	switch (Agv.Place)
	{
	case EPlace::Lane:
		if (Agv.Index + 1 < LaneStops)
		{
			Leg.Add({ FVector2D(LaneFirstX - LanePitch * (Agv.Index + 1), ReturnY), 180.0 });
			TryGo(AgvIndex, Leg, EPlace::Lane, Agv.Index + 1);
			break;
		}
		for (int32 Bay = 0; Bay < BayCount; ++Bay)
		{
			if (AgvStates.ContainsByPredicate([Bay](const FAgv& Other) { return Other.Place == EPlace::Bay && Other.Index == Bay; }))
			{
				continue;
			}
			Leg.Reset();
			Leg.Add({ FVector2D(WestX, ReturnY), 180.0 });
			Leg.Add({ FVector2D(WestX, ReturnY), -90.0 });
			Leg.Add({ FVector2D(WestX, BayY[Bay]), -90.0 });
			Leg.Add({ FVector2D(WestX, BayY[Bay]), 180.0 });
			Leg.Add({ FVector2D(BayX, BayY[Bay]), 180.0 });
			if (TryGo(AgvIndex, Leg, EPlace::Bay, Bay))
			{
				break;
			}
		}
		break;

	case EPlace::Bay:
	{
		// 먼저 들어온 AGV부터 하강 자리로 간다.
		if (DropOwner != INDEX_NONE || Now - Agv.ArrivedAt < ChargeSeconds
			|| AgvStates.ContainsByPredicate([&Agv](const FAgv& Other) { return Other.Place == EPlace::Bay && Other.Path.IsEmpty() && Other.ArrivedAt < Agv.ArrivedAt; }))
		{
			break;
		}
		const double Y = BayY[Agv.Index];
		Leg.Add({ FVector2D(WestX, Y), 180.0 });
		Leg.Add({ FVector2D(WestX, Y), -90.0 });
		Leg.Add({ DropPos, -90.0 });
		if (TryGo(AgvIndex, Leg, EPlace::Drop, INDEX_NONE))
		{
			DropOwner = AgvIndex;
		}
		break;
	}

	case EPlace::Drop:
		// 행거가 올라간 뒤에 출발한다.
		if (Agv.bLoaded && DropHanger == INDEX_NONE && TryEnterBuffer(AgvIndex, Agv.Car.Route[0]))
		{
			DropOwner = INDEX_NONE;
		}
		break;

	case EPlace::Buffer:
	{
		const int32 CellIndex = Agv.Index;
		const int32 Slot = Agv.Slot;
		FCell& Cell = Cells[CellIndex];
		if (Slot == 1)
		{
			Leg.Add({ Cell.Pos, 0.0 });
			if (Cell.Current == INDEX_NONE && TryGo(AgvIndex, Leg, EPlace::Cell, CellIndex))
			{
				Cell.Slots[1] = INDEX_NONE;
				Cell.Current = AgvIndex;
				Cell.Phase = ECellPhase::Empty;
				// 들어오는 동안 이 차에 맞는 부품을 선반에 채운다.
				AActor* Work = CellWorks[CellIndex];
				SetObjectValue(Work, TEXT("AGV"), Agvs[AgvIndex]);
				SetValue(Work, TEXT("Elapsed"), 0.0);
				SetValue(Work, TEXT("bReady"), 0.0);
			}
			break;
		}
		// 가운데가 비면 좌우 중 먼저 온 차가 옮긴다.
		const int32 Other = Cell.Slots[2 - Slot];
		const bool bOtherFirst = Other != INDEX_NONE && AgvStates[Other].Path.IsEmpty() && AgvStates[Other].ArrivedAt < Agv.ArrivedAt;
		Leg.Add(SlotPose(CellIndex, 1));
		if (Cell.Slots[1] == INDEX_NONE && !bOtherFirst && TryGo(AgvIndex, Leg, EPlace::Buffer, CellIndex, 1))
		{
			Cell.Slots[Slot] = INDEX_NONE;
			Cell.Slots[1] = AgvIndex;
		}
		break;
	}

	case EPlace::Cell:
	{
		const int32 CellIndex = Agv.Index;
		FCell& Cell = Cells[CellIndex];
		if (Cell.Phase != ECellPhase::Done)
		{
			break;
		}
		bool bLeft = false;
		if (Agv.Step + 1 < Agv.Car.Route.Num())
		{
			bLeft = TryEnterBuffer(AgvIndex, Agv.Car.Route[Agv.Step + 1]);
			Agv.Step += bLeft ? 1 : 0;
		}
		else if (LiftWaitOwner == INDEX_NONE)
		{
			Leg.Add({ FVector2D(OutboundAisleX, Cell.Pos.Y), 0.0 });
			Leg.Add({ FVector2D(OutboundAisleX, Cell.Pos.Y), 90.0 });
			Leg.Add({ FVector2D(OutboundAisleX, LiftWaitY), 90.0 });
			bLeft = TryGo(AgvIndex, Leg, EPlace::LiftWait, INDEX_NONE);
			LiftWaitOwner = bLeft ? AgvIndex : INDEX_NONE;
		}
		if (bLeft)
		{
			Cell.Current = INDEX_NONE;
			Cell.Phase = ECellPhase::Empty;
			Call(CellWorks[CellIndex], TEXT("ShowCell"), { 0 });
		}
		break;
	}

	case EPlace::LiftWait:
		Leg.Add({ FVector2D(OutboundAisleX, LiftPos.Y), 90.0 });
		Leg.Add({ FVector2D(OutboundAisleX, LiftPos.Y), 0.0 });
		Leg.Add({ LiftPos, 0.0 });
		if (LiftOwner == INDEX_NONE && LiftStep == 0 && TryGo(AgvIndex, Leg, EPlace::Lift, INDEX_NONE))
		{
			LiftWaitOwner = INDEX_NONE;
			LiftOwner = AgvIndex;
		}
		break;

	case EPlace::Lift:
		Leg.Add({ FVector2D(LiftExitX, LiftPos.Y), 0.0 });
		Leg.Add({ FVector2D(LiftExitX, LiftPos.Y), 90.0 });
		Leg.Add({ FVector2D(LiftExitX, ReturnY), 90.0 });
		Leg.Add({ FVector2D(LiftExitX, ReturnY), 180.0 });
		Leg.Add({ FVector2D(LaneFirstX, ReturnY), 180.0 });
		if (LiftStep == 3 && TryGo(AgvIndex, Leg, EPlace::Lane, 0))
		{
			LiftStep = 4;
		}
		break;
	}

	// 흐름이 막혔는지 알아보기 쉽게, 오래 멈춘 AGV는 한 번 기록한다.
	if (Agv.Path.IsEmpty() && Agv.bLoaded && Now - Agv.WaitingSince > 400.0 && !Agv.bWarned)
	{
		Agv.bWarned = true;
		UE_LOG(LogCELLOFactory, Warning, TEXT("AGV %d(%s)가 자리 %d, 번호 %d에서 %.0f초째 멈춰 있습니다"),
			AgvIndex + 1, *Agv.Car.Id, static_cast<int32>(Agv.Place), Agv.Index, Now - Agv.WaitingSince);
	}
}

void ACELLOFactoryRun::OnArrive(int32 AgvIndex)
{
	FAgv& Agv = AgvStates[AgvIndex];
	Agv.ArrivedAt = Now;
	Agv.WaitingSince = Now;
	SetLight(AgvIndex, 2);
	if (Agv.Place == EPlace::Cell)
	{
		Cells[Agv.Index].Phase = ECellPhase::Settle;
		Cells[Agv.Index].PhaseStart = Now;
	}
	else if (Agv.Place == EPlace::Lift)
	{
		LiftStep = 1;
	}
}

// ---- 셀 ----

void ACELLOFactoryRun::UpdateCells()
{
	for (int32 Index = 0; Index < Cells.Num(); ++Index)
	{
		FCell& Cell = Cells[Index];
		if (Cell.Current == INDEX_NONE)
		{
			continue;
		}
		AActor* Work = CellWorks[Index];
		const int32 Type = AgvStates[Cell.Current].Car.Type;
		if (Cell.Phase == ECellPhase::Settle && Now - Cell.PhaseStart >= 1.0)
		{
			const bool bSetup = Cell.LastType != INDEX_NONE && Cell.LastType != Type && Cell.SetupSeconds > 0.0;
			Cell.LastType = Type;
			Cell.Phase = ECellPhase::Setup;
			Cell.PhaseStart = bSetup ? Now : Now - Cell.SetupSeconds;
			if (bSetup)
			{
				Call(Work, TEXT("ShowCell"), { 4 });
				SetLight(Cell.Current, 4);
			}
		}
		else if (Cell.Phase == ECellPhase::Setup && Now - Cell.PhaseStart >= Cell.SetupSeconds)
		{
			Cell.Phase = ECellPhase::Work;
			Call(Work, TEXT("StartWork"));
			SetLight(Cell.Current, 1);
		}
		else if (Cell.Phase == ECellPhase::Work && GetBoolValue(Work, TEXT("bDone")))
		{
			Cell.Phase = ECellPhase::Done;
			SetValue(Work, TEXT("bRunning"), 0.0);
			SetLight(Cell.Current, 2);
			AgvStates[Cell.Current].WaitingSince = Now;
		}
	}
}

// ---- 입고: 천장 레일과 하강 ----

UStaticMeshComponent* ACELLOFactoryRun::AddMesh(UStaticMesh* Mesh)
{
	UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
	Component->SetStaticMesh(Mesh);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetupAttachment(RootComponent);
	Component->RegisterComponent();
	return Component;
}

void ACELLOFactoryRun::SetupHangers()
{
	// 남쪽에서 들어와 하강 자리를 지나고, 빈 행거는 서쪽으로 나간다.
	Rail.Add(FVector(DropPos.X, 7600.0, RailZ));
	for (int32 Step = 0; Step <= 12; ++Step)
	{
		const double Rad = FMath::DegreesToRadians(90.0 * Step / 12);
		Rail.Add(FVector(DropPos.X - 200.0 * (1.0 - FMath::Cos(Rad)), 3500.0 - 200.0 * FMath::Sin(Rad), RailZ));
	}
	Rail.Add(FVector(-900.0, 3300.0, RailZ));
	for (int32 Index = 1; Index < Rail.Num(); ++Index)
	{
		RailLength += FVector::Distance(Rail[Index - 1], Rail[Index]);
	}
	RailDropDist = Rail[0].Y - DropPos.Y;

	HangerCars.SetNum(HangerCount);
	for (int32 Index = 0; Index < HangerCount; ++Index)
	{
		FHanger& Hanger = Hangers.AddDefaulted_GetRef();
		Hanger.Order = Index;
		Hanger.Dist = RailDropDist - HangerPitch * Index;
		for (int32 Part = 0; Part < PartsPerHanger; ++Part)
		{
			UStaticMesh* Mesh = Part == 0 ? HangerTrolleyMesh : Part == 1 ? HangerFrameMesh : Part < 4 ? HangerArmMesh : HangerStrapMesh;
			HangerParts.Add(AddMesh(Mesh));
		}
		StartHangerCar(Index);
	}
}

FTransform ACELLOFactoryRun::RailTransform(double Dist) const
{
	for (int32 Index = 1; Index < Rail.Num(); ++Index)
	{
		const FVector Delta = Rail[Index] - Rail[Index - 1];
		const double Length = Delta.Size();
		if (Dist <= Length || Index == Rail.Num() - 1)
		{
			return FTransform(Delta.Rotation(), Rail[Index - 1] + Delta / Length * Dist);
		}
		Dist -= Length;
	}
	return FTransform::Identity;
}

void ACELLOFactoryRun::StartHangerCar(int32 HangerIndex)
{
	if (NextCar >= Plan.Num())
	{
		if (!bLoopPlan)
		{
			return;
		}
		NextCar = 0;
	}
	FHanger& Hanger = Hangers[HangerIndex];
	Hanger.Car = Plan[NextCar++];
	HangerCars[HangerIndex] = SpawnCar(Hanger.Car, 0, RailTransform(Hanger.Dist));
}

/** 다음 차종의 받침 자리를 읽어 두고, 기둥은 지금 자리에 남긴다. MovePosts가 천천히 옮긴다. */
void ACELLOFactoryRun::PreparePosts(int32 AgvIndex, const FPlanCar& Car)
{
	AActor* Actor = Agvs[AgvIndex];
	FVector Before[4];
	for (int32 Post = 0; Post < 4; ++Post)
	{
		const USceneComponent* Component = Cast<USceneComponent>(FindComponent(Actor, PostNames[Post]));
		Before[Post] = Component ? Component->GetRelativeLocation() : FVector::ZeroVector;
	}
	SetValue(Actor, TEXT("VehicleType"), Car.Type);
	Call(Actor, TEXT("SetVehicle"));
	ShowAgvCar(Actor, false);
	for (int32 Post = 0; Post < 4; ++Post)
	{
		if (USceneComponent* Component = Cast<USceneComponent>(FindComponent(Actor, PostNames[Post])))
		{
			PostTargets[Post] = Component->GetRelativeLocation();
			Component->SetRelativeLocation(Before[Post]);
		}
	}
}

/** 받침 기둥을 목표 자리로 Step만큼 옮긴다. 다 왔으면 true. */
bool ACELLOFactoryRun::MovePosts(int32 AgvIndex, double Step)
{
	if (bDropLanded)
	{
		return true;
	}
	bool bReady = true;
	for (int32 Post = 0; Post < 4; ++Post)
	{
		if (USceneComponent* Component = Cast<USceneComponent>(FindComponent(Agvs[AgvIndex], PostNames[Post])))
		{
			const FVector Delta = PostTargets[Post] - Component->GetRelativeLocation();
			Component->SetRelativeLocation(Component->GetRelativeLocation() + Delta.GetClampedToMaxSize(Step));
			bReady &= Delta.Size() <= Step;
		}
	}
	return bReady;
}

void ACELLOFactoryRun::UpdateDrop(double Dt)
{
	constexpr double FullDrop = HangerCarZ - CarOnAgvZ;
	if (DropHanger == INDEX_NONE)
	{
		const FAgv* Agv = DropOwner != INDEX_NONE ? &AgvStates[DropOwner] : nullptr;
		if (Agv && Agv->Place == EPlace::Drop && Agv->Path.IsEmpty() && !Agv->bLoaded)
		{
			for (int32 Index = 0; Index < Hangers.Num(); ++Index)
			{
				if (HangerCars[Index] && FMath::IsNearlyEqual(Hangers[Index].Dist, RailDropDist, 0.5))
				{
					DropHanger = Index;
					DropTime = Now;
					bDropLanded = false;
					PreparePosts(DropOwner, Hangers[Index].Car);
				}
			}
		}
		return;
	}
	// 받침 기둥이 자리를 잡은 뒤에 차체를 내린다.
	if (!MovePosts(DropOwner, 25.0 * Dt) || Now - DropTime < 1.0)
	{
		return;
	}

	// 내리기 → 팔 벌리기 → 올리기
	FHanger& Hanger = Hangers[DropHanger];
	if (!bDropLanded)
	{
		// 마지막 20 cm는 천천히 앉힌다.
		if (Approach(Hanger.Drop, FullDrop, (FullDrop - Hanger.Drop < 20.0 ? 12.0 : 60.0) * Dt))
		{
			bDropLanded = true;
			LoadCar(DropOwner, Hanger.Car);
			HangerCars[DropHanger]->Destroy();
			HangerCars[DropHanger] = nullptr;
		}
	}
	else if (Approach(Hanger.Open, 1.0, 0.7 * Dt) && Approach(Hanger.Drop, 0.0, 80.0 * Dt))
	{
		DropHanger = INDEX_NONE;
	}
}

void ACELLOFactoryRun::UpdateHangers(double Dt)
{
	UpdateDrop(Dt);
	for (int32 Index = 0; Index < Hangers.Num(); ++Index)
	{
		FHanger& Hanger = Hangers[Index];
		double Target = HangerCars[Index] ? RailDropDist : Index == DropHanger ? Hanger.Dist : RailLength;
		int32 LastOrder = Hanger.Order;
		double LastDist = RailDropDist;
		for (const FHanger& Other : Hangers)
		{
			if (Other.Order == Hanger.Order - 1)
			{
				Target = FMath::Min(Target, Other.Dist - HangerPitch);
			}
			if (Other.Order > LastOrder)
			{
				LastOrder = Other.Order;
				LastDist = Other.Dist;
			}
		}
		Hanger.Dist = FMath::Max(Hanger.Dist, FMath::Min(Target, Hanger.Dist + HangerSpeed * Dt));
		if (!HangerCars[Index] && Hanger.Dist > RailDropDist + 600.0)
		{
			Hanger.Open = FMath::Max(0.0, Hanger.Open - 0.5 * Dt);
		}
		if (Hanger.Dist >= RailLength - 1.0)
		{
			// 나간 행거는 줄 맨 뒤에서 새 차체를 달고 다시 들어온다.
			Hanger.Order = LastOrder + 1;
			Hanger.Dist = FMath::Min(0.0, LastDist - HangerPitch);
			StartHangerCar(Index);
		}

		const FTransform At = RailTransform(Hanger.Dist);
		const FQuat Rotation = At.GetRotation();
		const FVector Frame(At.GetLocation().X, At.GetLocation().Y, HangerCarZ - Hanger.Drop);
		if (HangerCars[Index])
		{
			HangerCars[Index]->SetActorLocationAndRotation(Frame, Rotation);
		}
		const int32 First = Index * PartsPerHanger;
		HangerParts[First]->SetWorldLocationAndRotation(At.GetLocation(), Rotation);
		HangerParts[First + 1]->SetWorldLocationAndRotation(Frame, Rotation);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FQuat Turned = Rotation * FQuat(FVector::UpVector, Side * UE_DOUBLE_PI);
			HangerParts[First + 2 + Side]->SetWorldLocationAndRotation(Frame + Turned.RotateVector(FVector(0.0, 36.0 * Hanger.Open, SillZ[Hanger.Car.Type % 4])), Turned);
		}
		// 끈은 대차 밑(레일 -25 cm)에서 틀 윗면(차 원점 +190 cm)까지
		const double StrapLength = FMath::Max(1.0, RailZ - 25.0 - (Frame.Z + 190.0));
		for (int32 Strap = 0; Strap < 4; ++Strap)
		{
			const FVector Offset((Strap & 1) ? 70.0 : -70.0, (Strap & 2) ? 45.0 : -45.0, -25.0);
			HangerParts[First + 4 + Strap]->SetWorldTransform(FTransform(Rotation, At.TransformPosition(Offset), FVector(1.0, 1.0, StrapLength / 100.0)));
		}
	}
}

void ACELLOFactoryRun::LoadCar(int32 AgvIndex, const FPlanCar& Car)
{
	FAgv& Agv = AgvStates[AgvIndex];
	AActor* Actor = Agvs[AgvIndex];
	Agv.Car = Car;
	Agv.Step = 0;
	Agv.bLoaded = true;
	SetValue(Actor, TEXT("VehicleType"), Car.Type);
	SetValue(Actor, TEXT("bSunroof"), Car.bSunroof);
	SetValue(Actor, TEXT("bADAS"), Car.bADAS);
	SetValue(Actor, TEXT("Stage"), 0.0);
	Call(Actor, TEXT("SetVehicle"));
	Call(Actor, TEXT("ApplyCar"));
	if (UChildActorComponent* Component = CarComponent(Actor))
	{
		Component->SetRelativeLocation(FVector(0.0, 0.0, CarOnAgvZ));
	}
	ShowAgvCar(Actor, true);
}

// ---- 출고: 리프트와 주행 ----

void ACELLOFactoryRun::UpdateLift(double Dt)
{
	// LiftHeight = 받침이 받친 차의 높이 - CarOnAgvZ. 0이면 AGV에 실린 차의 바퀴에 닿고, LiftRest면 받침이 바닥에 누워 있다.
	constexpr double PadThick = 2.0;
	constexpr double LiftRest = PadThick + 2.0 - CarOnAgvZ;
	switch (LiftStep)
	{
	case 1: // 받침이 AGV 모서리 홈 사이로 올라와 바퀴에 닿기
		LiftStep = Approach(LiftHeight, 0.0, 16.0 * Dt) ? 2 : 1;
		break;
	case 2: // 차 들기. AGV와 받침 기둥이 그 밑으로 지나갈 높이까지
	{
		const AActor* Agv = Agvs[LiftOwner];
		UChildActorComponent* Car = CarComponent(Agv);
		const bool bUp = Approach(LiftHeight, LiftRaise, 14.0 * Dt);
		Car->SetRelativeLocation(FVector(0.0, 0.0, CarOnAgvZ + LiftHeight));
		if (bUp)
		{
			LiftCar = SpawnCar(AgvStates[LiftOwner].Car, FinishedStage, Car->GetComponentTransform());
			ShowAgvCar(Agv, false);
			AgvStates[LiftOwner].bLoaded = false;
			Car->SetRelativeLocation(FVector(0.0, 0.0, CarOnAgvZ));
			LiftStep = 3; // ThinkAgv가 AGV를 내보내고 4로 바꾼다.
		}
		break;
	}
	case 4: // AGV가 완전히 빠질 때까지 기다린다.
		if (AgvStates[LiftOwner].Pose.Pos.Y > LiftPos.Y + 600.0)
		{
			LiftOwner = INDEX_NONE;
			LiftStep = 5;
		}
		break;
	case 5: // 바닥에 내리기. 마지막 10 cm는 천천히
		LiftStep = Approach(LiftHeight, LiftRest, (LiftHeight < LiftRest + 10.0 ? 8.0 : 22.0) * Dt) ? 6 : 5;
		LiftCar->SetActorLocation(FVector(LiftPos, CarOnAgvZ + LiftHeight));
		LiftTime = Now;
		break;
	case 6: // 잠깐 뒤 출발
		if (Now - LiftTime > 1.0)
		{
			LeavingCars.AddDefaulted_GetRef().Actor = LiftCar.Get();
			LiftCar = nullptr;
			LiftStep = 7;
			++Completed;
			UE_LOG(LogCELLOFactory, Log, TEXT("%.0f초: %d번째 차 출고"), Now, Completed);
		}
		break;
	case 7: // 차가 빠지면 다음 AGV를 받는다.
		if (LeavingCars.IsEmpty() || LeavingCars.Last().Dist > 600.0)
		{
			LiftStep = 0;
		}
		break;
	default:
		break;
	}

	if (LiftPads)
	{
		// 메시 원점은 바닥. 타이어 밑면은 차 원점보다 2 cm 낮다.
		LiftPads->SetWorldLocation(FVector(LiftPos, FMath::Max(0.0, CarOnAgvZ + LiftHeight - 2.0 - PadThick)));
	}
}

void ACELLOFactoryRun::UpdateLeavingCars(double Dt)
{
	// 문을 지나 오른쪽(남쪽)으로 꺾어 나간다.
	constexpr double Straight = 1900.0;
	constexpr double Radius = 800.0;
	constexpr double ArcLength = Radius * UE_DOUBLE_HALF_PI;
	constexpr double Total = Straight + ArcLength + 3000.0;

	for (int32 Index = LeavingCars.Num() - 1; Index >= 0; --Index)
	{
		FLeavingCar& Car = LeavingCars[Index];
		AActor* Actor = Car.Actor.Get();
		if (!Actor || Car.Dist >= Total)
		{
			if (Actor)
			{
				Actor->Destroy();
			}
			LeavingCars.RemoveAt(Index);
			continue;
		}

		const double OldSpeed = Car.Speed;
		Car.Speed = FMath::Min(Car.Speed + 70.0 * Dt, 280.0);
		Car.Dist += Car.Speed * Dt;
		const double Yaw = FMath::Clamp(Car.Dist - Straight, 0.0, ArcLength) / Radius;
		const FVector2D Pos(LiftPos.X + FMath::Min(Car.Dist, Straight) + Radius * FMath::Sin(Yaw),
			LiftPos.Y + Radius * (1.0 - FMath::Cos(Yaw)) + FMath::Max(0.0, Car.Dist - Straight - ArcLength));
		// 가속할 때 앞이 살짝 들린다.
		const double Pitch = FMath::FInterpTo(Actor->GetActorRotation().Pitch, Car.Speed > OldSpeed ? 0.5 : 0.0, Dt, 2.0);
		Actor->SetActorLocationAndRotation(FVector(Pos, 2.0), FRotator(Pitch, FMath::RadiansToDegrees(Yaw), 0.0));

		const bool bTurning = Car.Dist > Straight - 150.0 && Car.Dist < Straight + ArcLength - 150.0;
		Approach(Car.Steer, bTurning ? 20.0 : 0.0, 25.0 * Dt);
		for (UActorComponent* Component : Actor->GetComponents())
		{
			UStaticMeshComponent* Wheel = Cast<UStaticMeshComponent>(Component);
			if (!Wheel || !Wheel->GetName().StartsWith(TEXT("Wheel_")))
			{
				continue;
			}
			const double Steer = Wheel->GetName().StartsWith(TEXT("Wheel_F")) ? FMath::DegreesToRadians(Car.Steer) : 0.0;
			const double Roll = Car.Dist / FMath::Max(25.0, Wheel->GetRelativeLocation().Z);
			Wheel->SetRelativeRotation(FQuat(FVector::UpVector, Steer) * FQuat(FVector::RightVector, FMath::Fmod(Roll, UE_DOUBLE_TWO_PI)));
		}
	}
}

AActor* ACELLOFactoryRun::SpawnCar(const FPlanCar& Car, int32 Stage, const FTransform& At)
{
	AActor* Actor = GetWorld()->SpawnActor<AActor>(VehicleClasses[Car.Type], FTransform(At.GetRotation(), At.GetLocation()));
	Call(Actor, TEXT("SetBuild"), { Stage, Car.bSunroof ? 1 : 0, Car.bADAS ? 1 : 0 });
	return Actor;
}

void ACELLOFactoryRun::SetLight(int32 AgvIndex, int32 State)
{
	FAgv& Agv = AgvStates[AgvIndex];
	if (Agv.Light != State)
	{
		Agv.Light = State;
		Call(FindComponent(Agvs[AgvIndex], TEXT("Status")), TEXT("ShowState"), { State });
	}
}

// ---- 진행 ----

void ACELLOFactoryRun::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateSpeedKeys();

	// 배속이 높으면 한 프레임이 0.5초까지 커진다. 0.1초씩 나눠 돌려 움직임이 건너뛰지 않게 한다.
	for (double Left = DeltaSeconds; Left > 0.0; Left -= 0.1)
	{
		const double Dt = FMath::Min(Left, 0.1);
		Now += Dt;
		for (int32 Index = 0; Index < AgvStates.Num(); ++Index)
		{
			FAgv& Agv = AgvStates[Index];
			if (Now >= Agv.ThinkAt)
			{
				Agv.ThinkAt = Now + 0.2;
				ThinkAgv(Index);
			}
			if (!Agv.Path.IsEmpty())
			{
				MoveAgv(Agv, Dt);
				Agvs[Index]->SetActorLocationAndRotation(FVector(Agv.Pose.Pos, Agvs[Index]->GetActorLocation().Z), FRotator(0.0, Agv.Pose.Yaw, 0.0));
				if (Agv.Path.IsEmpty())
				{
					OnArrive(Index);
				}
			}
		}
		UpdateCells();
		UpdateHangers(Dt);
		UpdateLift(Dt);
		UpdateLeavingCars(Dt);
	}
	ShowStatus();
}

void ACELLOFactoryRun::UpdateSpeedKeys()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player)
	{
		return;
	}
	// "방금 눌림"은 틱 순서에 따라 놓칠 수 있어서, 눌려 있는지를 보고 직접 가장자리를 잡는다.
	static const TTuple<FKey, FKey, float> Keys[] = {
		{ EKeys::One, EKeys::NumPadOne, 1.f }, { EKeys::Two, EKeys::NumPadTwo, 2.f },
		{ EKeys::Three, EKeys::NumPadThree, 5.f }, { EKeys::Four, EKeys::NumPadFour, 10.f },
		{ EKeys::Five, EKeys::NumPadFive, 30.f } };
	static int32 HeldKey = INDEX_NONE;
	int32 DownKey = INDEX_NONE;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Keys); ++Index)
	{
		if (Player->IsInputKeyDown(Keys[Index].Get<0>()) || Player->IsInputKeyDown(Keys[Index].Get<1>()))
		{
			DownKey = Index;
		}
	}
	if (DownKey != INDEX_NONE && DownKey != HeldKey)
	{
		TimeScale = Keys[DownKey].Get<2>();
		UGameplayStatics::SetGlobalTimeDilation(this, TimeScale);
	}
	HeldKey = DownKey;
}

void ACELLOFactoryRun::ShowStatus() const
{
	if (!GEngine)
	{
		return;
	}
	int32 Loaded = 0;
	for (const FAgv& Agv : AgvStates)
	{
		Loaded += Agv.bLoaded ? 1 : 0;
	}
	const int32 Seconds = FMath::FloorToInt32(Now);
	GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 1.f, FColor::White, FString::Printf(
		TEXT("%02d:%02d   출고 %d대   공정 중 %d대   %.0f배속 (1·2·3·4·5 키 = 1·2·5·10·30배)"), Seconds / 60, Seconds % 60, Completed, Loaded, TimeScale));
}
