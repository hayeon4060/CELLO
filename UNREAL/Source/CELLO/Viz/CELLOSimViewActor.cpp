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
	constexpr double CellPitch = 1400.0;
	constexpr double RowOffset = 1000.0;
	constexpr double WaitOffset = 450.0;
	const FVector EntryPoint(-CellPitch, 0.0, 40.0);

	const FLinearColor IdleColor(0.25f, 0.25f, 0.28f);
	const FLinearColor SetupColor(0.9f, 0.6f, 0.05f);
	const FLinearColor WorkColor(0.05f, 0.55f, 0.15f);
	const FLinearColor BlockedColor(0.8f, 0.05f, 0.05f);

	FLinearColor ModelColor(const FString& Model)
	{
		return Model == TEXT("M01") ? FLinearColor(0.05f, 0.3f, 0.9f) : FLinearColor(0.85f, 0.85f, 0.85f);
	}
}

ACELLOSimViewActor::ACELLOSimViewActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("OverviewCamera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetRelativeLocationAndRotation(FVector(2600.0, 4200.0, 5000.0), FRotator(-50.0, -90.0, 0.0));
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
	CellSide.Reset();
	CellBoxes.Reset();
	Agvs.Reset();
	CarModels.Reset();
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
	}
	VehicleCount = Input.Vehicles.Num();
	TravelTime = Input.TravelTimeSec;

	// 공정 종류가 열, 같은 종류의 두 번째 셀은 통로 건너편.
	const TArray<FString> Types = { TEXT("TRIM"), TEXT("MRG"), TEXT("FLEX"), TEXT("FINAL"), TEXT("INSP") };
	TMap<FString, int32> Count;
	for (const FCELLOSimCellDef& Def : Input.Cells)
	{
		const int32 Column = FMath::Max(Types.Find(Def.Type), 0);
		const int32 Order = Count.FindOrAdd(Def.Type)++;
		const double Side = Order % 2 == 0 ? -1.0 : 1.0;
		const FVector Center((Column + (Order / 2) * 0.5) * CellPitch, Side * RowOffset, 0.0);
		CellCenters.Add(Def.CellId, Center);
		CellSide.Add(Def.CellId, Side);
		CellBoxes.Add(Def.CellId, AddBox(Center, FVector(1100.0, 700.0, 20.0), IdleColor));
		AddLabel(Center + FVector(0.0, Side * 500.0, 60.0), Def.CellId, 150.f);
	}
	AddBox(FVector(1.75 * CellPitch, 0.0, -20.0), FVector(7.0 * CellPitch, 600.0, 10.0), FLinearColor(0.08f, 0.08f, 0.08f));
	AddLabel(EntryPoint + FVector(-300.0, 0.0, 60.0), TEXT("IN"), 180.f);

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
		const double Side = CellSide.FindRef(Event.CellId);

		if (Event.Kind == TEXT("vehicle.released"))
		{
			FAgvView& Agv = FindOrAddAgv(Event.AgvId);
			MoveAgv(Agv, EntryPoint, Event.Time, 0.0);
			Agv.Car->SetVisibility(true);
			SetColor(Agv.Car, ModelColor(CarModels.FindRef(Event.VehicleId)));
			Agv.Label->SetText(FText::FromString(Event.VehicleId));
			Agv.Label->SetVisibility(true);
			VehicleAgv.Add(Event.VehicleId, Event.AgvId);
		}
		else if (Event.Kind == TEXT("agv.depart") && Center)
		{
			// 도착 지점은 셀 앞 대기 칸. 뒤에 온 차는 옆으로 세운다.
			const int32 AgvNumber = FCString::Atoi(*Event.AgvId.Right(2));
			const FVector Wait = *Center + FVector((AgvNumber % 2 == 0 ? 250.0 : -250.0), -Side * WaitOffset, 40.0);
			MoveAgv(FindOrAddAgv(Event.AgvId), Wait, Event.Time, TravelTime);
		}
		else if ((Event.Kind == TEXT("vehicle.setup") || Event.Kind == TEXT("vehicle.cellIn")) && Center)
		{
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
	Agv.Path.Reset();
	Agv.Path.Add(From);
	// 통로를 따라 간다.
	if (Duration > 5.0)
	{
		Agv.Path.Add(FVector(From.X, 0.0, From.Z));
		Agv.Path.Add(FVector(Target.X, 0.0, Target.Z));
	}
	Agv.Path.Add(Target);
	Agv.PathStart = Start;
	Agv.PathDuration = Duration;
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
