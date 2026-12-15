#include "CELLOSimViewActor.h"

#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimLoader.h"

namespace
{
	// 열 간격 23m × 5열, 행 간격 22m × 3행. 카메라에서 -Y가 위쪽이다.
	constexpr double ColumnPitch = 2300.0;
	constexpr double RowPitch = 2200.0;
	constexpr double UpperAisle = -1100.0;
	constexpr double LowerAisle = 1100.0;
	constexpr double ReturnLane = 3300.0;
	/** 통로에서 셀로 꺾는 지점(열 중심 기준) */
	constexpr double BranchOffset = -1000.0;
	constexpr double BayDepth = 750.0;
	constexpr double BayPitch = 600.0;
	const FVector EntryPoint(-1900.0, UpperAisle, 40.0);

	const FLinearColor IdleColor(0.25f, 0.25f, 0.28f);
	const FLinearColor SetupColor(0.9f, 0.6f, 0.05f);
	const FLinearColor WorkColor(0.05f, 0.55f, 0.15f);
	const FLinearColor BlockedColor(0.8f, 0.05f, 0.05f);

	// 차종 A~H는 차례로 색을 달리한다(인기 님 표의 차체 색을 따름). 그 밖의 차종은 흰색/파랑.
	FLinearColor ModelColor(const FString& Model)
	{
		static const FLinearColor Colors[] = {
			FLinearColor(0.05f, 0.15f, 0.7f),  // A 남색
			FLinearColor(0.9f, 0.9f, 0.9f),    // B 흰색
			FLinearColor(0.0f, 0.6f, 0.6f),    // C 청록색
			FLinearColor(0.02f, 0.02f, 0.02f), // D 검정
			FLinearColor(0.6f, 0.6f, 0.65f),   // E 은색
			FLinearColor(0.85f, 0.05f, 0.05f), // F 빨강
			FLinearColor(0.95f, 0.45f, 0.0f),  // G 주황
			FLinearColor(0.0f, 0.3f, 0.12f),   // H 진녹색
		};
		if (Model.Len() == 1 && Model[0] >= TEXT('A') && Model[0] <= TEXT('H'))
		{
			return Colors[Model[0] - TEXT('A')];
		}
		return Model == TEXT("M01") ? FLinearColor(0.05f, 0.3f, 0.9f) : FLinearColor(0.85f, 0.85f, 0.85f);
	}

	FString OptionShort(const FString& Option)
	{
		return Option == TEXT("ADAS") ? TEXT("AD") : Option == TEXT("SUNROOF") ? TEXT("SR") : Option == TEXT("SEAT") ? TEXT("ST") : Option;
	}
}

ACELLOSimViewActor::ACELLOSimViewActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("OverviewCamera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetRelativeLocationAndRotation(FVector(3900.0, 5800.0, 9000.0), FRotator(-60.0, -90.0, 0.0));
	Camera->SetFieldOfView(70.f);
}

ACELLOSimViewActor::~ACELLOSimViewActor() = default;

void ACELLOSimViewActor::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (Player)
	{
		if (bUseOverviewCamera)
		{
			Player->SetViewTarget(this);
		}
		EnableInput(Player);
		InputComponent->BindKey(EKeys::P, IE_Pressed, this, &ACELLOSimViewActor::TogglePause);
		InputComponent->BindKey(EKeys::Equals, IE_Pressed, this, &ACELLOSimViewActor::Faster);
		InputComponent->BindKey(EKeys::Hyphen, IE_Pressed, this, &ACELLOSimViewActor::Slower);
		InputComponent->BindKey(EKeys::R, IE_Pressed, this, &ACELLOSimViewActor::RestartSim);
	}
	Restart();

#if !UE_BUILD_SHIPPING
	// 화면 확인용: -CELLOShot=<초> 를 주면 그 뒤에 스크린샷을 찍는다.
	float ShotDelay = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("CELLOShot="), ShotDelay))
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, []() { FScreenshotRequest::RequestScreenshot(TEXT("CELLOSim"), true, false); }, ShotDelay, false);
	}
#endif
}

bool ACELLOSimViewActor::Restart()
{
	for (USceneComponent* Component : Spawned)
	{
		if (Component)
		{
			Component->DestroyComponent();
		}
	}
	Spawned.Reset();
	CellCenters.Reset();
	CellAisle.Reset();
	Bays.Reset();
	CellBoxes.Reset();
	Agvs.Reset();
	CarModels.Reset();
	CarLabels.Reset();
	VehicleAgv.Reset();
	Sim.Reset();
	ViewTime = 0.0;
	NextEvent = 0;
	CompletedCount = 0;

	FCELLOSimInput Input;
	FString Error;
	if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData"), Scenario), Input, Error))
	{
		UE_LOG(LogTemp, Error, TEXT("CELLO 시뮬레이션: %s"), *Error);
		return false;
	}
	for (const FCELLOSimVehicleOrder& Vehicle : Input.Vehicles)
	{
		CarModels.Add(Vehicle.VehicleId, Vehicle.Model);
		FString Label = FString::Printf(TEXT("%s %s"), *Vehicle.VehicleId.Right(1), *Vehicle.Model);
		for (const FString& Option : Vehicle.Options)
		{
			Label += TEXT("+") + OptionShort(Option);
		}
		CarLabels.Add(Vehicle.VehicleId, Label);
	}
	VehicleCount = Input.Vehicles.Num();
	TravelTime = Input.TravelTimeSec;

	// 공정 종류가 열. 셀 3개면 위·가운데·아래, 2개면 위·아래(가운데는 리페어·증설 자리).
	const TArray<FString> Types = { TEXT("TRIM"), TEXT("MRG"), TEXT("FLEX"), TEXT("FINAL"), TEXT("INSP") };
	TMap<FString, int32> Total;
	for (const FCELLOSimCellDef& Def : Input.Cells)
	{
		++Total.FindOrAdd(Def.Type);
	}
	TMap<FString, int32> Count;
	for (const FCELLOSimCellDef& Def : Input.Cells)
	{
		const int32 Column = FMath::Max(Types.Find(Def.Type), 0);
		const int32 Order = Count.FindOrAdd(Def.Type)++;
		const int32 Row = Total.FindRef(Def.Type) == 2 ? Order * 2 : Order;
		const FVector Center(Column * ColumnPitch, (Row - 1) * RowPitch, 0.0);
		const double Aisle = Row == 2 ? LowerAisle : UpperAisle;
		CellCenters.Add(Def.CellId, Center);
		CellAisle.Add(Def.CellId, Aisle);
		Bays.Add(Def.CellId).SetNum(3);
		CellBoxes.Add(Def.CellId, AddBox(Center, FVector(1200.0, 800.0, 20.0), IdleColor));
		AddLabel(Center + FVector(0.0, Aisle > Center.Y ? -300.0 : 300.0, 60.0), Def.CellId, 170.f);

		const double BayY = Center.Y + (Aisle > Center.Y ? BayDepth : -BayDepth);
		for (int32 Bay = 0; Bay < 3; ++Bay)
		{
			AddBox(FVector(Center.X + (Bay - 1) * BayPitch, BayY, -5.0), FVector(540.0, 260.0, 10.0), FLinearColor(0.12f, 0.16f, 0.3f));
		}
	}

	const double MiddleX = 2.0 * ColumnPitch;
	for (const double Y : { UpperAisle, LowerAisle, ReturnLane })
	{
		AddBox(FVector(MiddleX, Y, -20.0), FVector(5.0 * ColumnPitch + 1000.0, 320.0, 10.0), FLinearColor(0.08f, 0.08f, 0.08f));
	}
	for (int32 Column = 0; Column < Types.Num(); ++Column)
	{
		AddBox(FVector(Column * ColumnPitch + BranchOffset, 0.0, -22.0), FVector(260.0, 2.0 * RowPitch, 8.0), FLinearColor(0.05f, 0.05f, 0.05f));
	}
	AddLabel(EntryPoint + FVector(0.0, -300.0, 60.0), TEXT("IN"), 220.f);

	Sim = MakeUnique<FCELLOSimCore>(Input);
	return true;
}

void ACELLOSimViewActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Sim)
	{
		return;
	}

	if (!bPaused)
	{
		ViewTime += static_cast<double>(DeltaSeconds) * Speed;
	}
	while (!Sim->IsFinished() && Sim->GetTime() <= ViewTime)
	{
		Sim->Step();
	}
	ApplyEvents();
	UpdateAgvs(ViewTime);

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 0.f, FColor::White,
			FString::Printf(TEXT("t = %.0f s   done %d / %d   x%.0f %s   [P] pause  [=/-] speed  [R] restart"),
				ViewTime, CompletedCount, VehicleCount, Speed, bPaused ? TEXT("(paused)") : TEXT("")),
			true, FVector2D(1.5, 1.5));
	}
}

void ACELLOSimViewActor::ApplyEvents()
{
	const TArray<FCELLOSimEvent>& Events = Sim->GetEvents();
	for (; NextEvent < Events.Num(); ++NextEvent)
	{
		const FCELLOSimEvent& Event = Events[NextEvent];
		const FVector* Center = CellCenters.Find(Event.CellId);
	
		if (Event.Kind == TEXT("vehicle.released"))
		{
			FAgvView& Agv = FindOrAddAgv(Event.AgvId);
			MoveAgv(Agv, EntryPoint, Event.Time, 0.0);
			Agv.Car->SetVisibility(true);
			SetColor(Agv.Car, ModelColor(CarModels.FindRef(Event.VehicleId)));
			Agv.Label->SetText(FText::FromString(CarLabels.FindRef(Event.VehicleId)));
			Agv.Label->SetVisibility(true);
			VehicleAgv.Add(Event.VehicleId, Event.AgvId);
		}
		else if (Event.Kind == TEXT("agv.depart") && Center)
		{
			FreeBay(Event.AgvId);
			MoveAgv(FindOrAddAgv(Event.AgvId), TakeBay(Event.CellId, Event.AgvId), Event.Time, TravelTime);
		}
		else if ((Event.Kind == TEXT("vehicle.setup") || Event.Kind == TEXT("vehicle.cellIn")) && Center)
		{
			FreeBay(Event.AgvId);
			MoveAgv(FindOrAddAgv(Event.AgvId), *Center + FVector(0.0, 0.0, 40.0), Event.Time, 5.0);
			SetColor(CellBoxes.FindRef(Event.CellId), Event.Kind == TEXT("vehicle.setup") ? SetupColor : WorkColor);
		}
		else if (Event.Kind == TEXT("vehicle.cellOut"))
		{
			SetColor(CellBoxes.FindRef(Event.CellId), IdleColor);
		}
		else if (Event.Kind == TEXT("vehicle.blockStart"))
		{
			SetColor(CellBoxes.FindRef(Event.CellId), BlockedColor);
		}
		else if (Event.Kind == TEXT("vehicle.blockEnd"))
		{
			SetColor(CellBoxes.FindRef(Event.CellId), IdleColor);
		}
		else if (Event.Kind == TEXT("vehicle.completed"))
		{
			++CompletedCount;
			FAgvView& Agv = FindOrAddAgv(VehicleAgv.FindRef(Event.VehicleId));
			Agv.Car->SetVisibility(false);
			Agv.Label->SetVisibility(false);
		}
		else if (Event.Kind == TEXT("agv.returnStart"))
		{
			MoveAgv(FindOrAddAgv(Event.AgvId), EntryPoint, Event.Time, TravelTime);
		}
	}
}

void ACELLOSimViewActor::MoveAgv(FAgvView& Agv, const FVector& Target, double Start, double Duration)
{
	const FVector From = Agv.Body->GetRelativeLocation();
	Agv.Path = Duration > 5.0 ? RouteTo(From, Target) : TArray<FVector>{ From, Target };
	Agv.PathStart = Start;
	Agv.PathDuration = Duration;
}

TArray<FVector> ACELLOSimViewActor::RouteTo(const FVector& From, const FVector& Target) const
{
	// 가로 통로는 동쪽 일방통행, 빈 AGV는 맨 아래 복귀로로 입고에 돌아온다.
	auto AisleAt = [this](const FVector& Point) -> double
	{
		for (const TPair<FString, FVector>& Pair : CellCenters)
		{
			if (FMath::Abs(Point.X - Pair.Value.X) <= BayPitch + 1.0 && FMath::Abs(Point.Y - Pair.Value.Y) <= BayDepth + 1.0)
			{
				return CellAisle.FindRef(Pair.Key);
			}
		}
		return UpperAisle;
	};
	auto Branch = [](double X)
	{
		return FMath::RoundToDouble(X / ColumnPitch) * ColumnPitch + BranchOffset;
	};

	const double FromAisle = AisleAt(From);
	TArray<FVector> Path = { From };
	const bool bFromEntry = From.X < BranchOffset;
	if (!bFromEntry)
	{
		Path.Add(FVector(From.X, FromAisle, From.Z));
	}

	if (Target.Equals(EntryPoint, 1.0))
	{
		// 다음 열 앞의 세로 통로로 내려가 복귀로를 탄다.
		const double Down = Branch(From.X) + ColumnPitch;
		Path.Add(FVector(Down, FromAisle, From.Z));
		Path.Add(FVector(Down, ReturnLane, From.Z));
		Path.Add(FVector(EntryPoint.X, ReturnLane, From.Z));
	}
	else
	{
		const double ToAisle = AisleAt(Target);
		const double Turn = Branch(Target.X);
		Path.Add(FVector(Turn, FromAisle, From.Z));
		Path.Add(FVector(Turn, ToAisle, Target.Z));
		Path.Add(FVector(Target.X, ToAisle, Target.Z));
	}
	Path.Add(Target);
	return Path;
}

FVector ACELLOSimViewActor::TakeBay(const FString& CellId, const FString& AgvId)
{
	const FVector Center = CellCenters.FindRef(CellId);
	const double BayY = Center.Y + (CellAisle.FindRef(CellId) > Center.Y ? BayDepth : -BayDepth);
	TArray<FString>& BaySlots = Bays.FindChecked(CellId);
	// 동쪽 칸부터 채운다. 자리가 없으면(작업 위치만 있는 버퍼 0) 가운데로 표시한다.
	for (int32 Bay = BaySlots.Num() - 1; Bay >= 0; --Bay)
	{
		if (BaySlots[Bay].IsEmpty())
		{
			BaySlots[Bay] = AgvId;
			return FVector(Center.X + (Bay - 1) * BayPitch, BayY, 40.0);
		}
	}
	return FVector(Center.X, BayY, 40.0);
}

void ACELLOSimViewActor::FreeBay(const FString& AgvId)
{
	for (TPair<FString, TArray<FString>>& Pair : Bays)
	{
		for (FString& Slot : Pair.Value)
		{
			if (Slot == AgvId)
			{
				Slot.Reset();
			}
		}
	}
}

void ACELLOSimViewActor::UpdateAgvs(double Time)
{
	for (TPair<FString, FAgvView>& Pair : Agvs)
	{
		FAgvView& Agv = Pair.Value;
		if (Agv.Path.Num() < 2)
		{
			continue;
		}
		const double Alpha = Agv.PathDuration > 0.0 ? FMath::Clamp((Time - Agv.PathStart) / Agv.PathDuration, 0.0, 1.0) : 1.0;

		double Total = 0.0;
		for (int32 Index = 1; Index < Agv.Path.Num(); ++Index)
		{
			Total += FVector::Dist(Agv.Path[Index - 1], Agv.Path[Index]);
		}
		double Remaining = Total * Alpha;
		FVector Location = Agv.Path.Last();
		for (int32 Index = 1; Index < Agv.Path.Num(); ++Index)
		{
			const double Length = FVector::Dist(Agv.Path[Index - 1], Agv.Path[Index]);
			if (Remaining <= Length && Length > 0.0)
			{
				Location = FMath::Lerp(Agv.Path[Index - 1], Agv.Path[Index], Remaining / Length);
				break;
			}
			Remaining -= Length;
		}
		Agv.Body->SetRelativeLocation(Location);
		Agv.Car->SetRelativeLocation(Location + FVector(0.0, 0.0, 90.0));
		Agv.Label->SetRelativeLocation(Location + FVector(0.0, 0.0, 260.0));
	}
}

ACELLOSimViewActor::FAgvView& ACELLOSimViewActor::FindOrAddAgv(const FString& AgvId)
{
	if (FAgvView* Found = Agvs.Find(AgvId))
	{
		return *Found;
	}
	FAgvView& Agv = Agvs.Add(AgvId);
	Agv.Body = AddBox(EntryPoint, FVector(400.0, 240.0, 40.0), FLinearColor(0.9f, 0.75f, 0.05f));
	Agv.Car = AddBox(EntryPoint + FVector(0.0, 0.0, 90.0), FVector(460.0, 190.0, 130.0), FLinearColor::White);
	Agv.Car->SetVisibility(false);
	Agv.Label = AddLabel(EntryPoint + FVector(0.0, 0.0, 260.0), FString(), 110.f);
	Agv.Label->SetVisibility(false);
	return Agv;
}

UStaticMeshComponent* ACELLOSimViewActor::AddBox(const FVector& Location, const FVector& SizeCm, const FLinearColor& Color)
{
	UStaticMeshComponent* Box = NewObject<UStaticMeshComponent>(this);
	Box->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetupAttachment(RootComponent);
	Box->SetRelativeLocation(Location);
	Box->SetRelativeScale3D(SizeCm / 100.0);
	Box->RegisterComponent();
	// 큐브의 기본 재질에는 색 파라미터가 없어 BasicShapeMaterial을 지정한다.
	Box->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
	SetColor(Box, Color);
	Spawned.Add(Box);
	return Box;
}

UTextRenderComponent* ACELLOSimViewActor::AddLabel(const FVector& Location, const FString& Text, float Size)
{
	UTextRenderComponent* Label = NewObject<UTextRenderComponent>(this);
	Label->SetupAttachment(RootComponent);
	// 위에서 내려다보는 카메라를 향해 눕힌다.
	Label->SetRelativeLocationAndRotation(Location, FRotator(50.0, 90.0, 0.0));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(Size);
	Label->SetText(FText::FromString(Text));
	Label->RegisterComponent();
	Spawned.Add(Label);
	return Label;
}

void ACELLOSimViewActor::SetColor(UStaticMeshComponent* Box, const FLinearColor& Color)
{
	if (!Box)
	{
		return;
	}
	UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Box->GetMaterial(0));
	if (!Material)
	{
		Material = Box->CreateAndSetMaterialInstanceDynamic(0);
	}
	if (Material)
	{
		Material->SetVectorParameterValue(TEXT("Color"), Color);
	}
}
