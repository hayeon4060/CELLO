#include "CELLOSimViewActor.h"

#include "Components/ChildActorComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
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

	SetActorLocation(FVector(MapOffset.X, MapOffset.Y, 0.0));
	if (FParse::Param(FCommandLine::Get(), TEXT("CELLONoMapGeometry")))
	{
		bDrawMapGeometry = false;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("CELLONoTraffic")))
	{
		bEnableTraffic = false;
	}
	if (bHideRoof)
	{
		for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
		{
			FVector Origin, Extent;
			It->GetActorBounds(false, Origin, Extent);
			if (Origin.Z > 600.0)
			{
				It->SetActorHiddenInGame(true);
			}
		}
	}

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
	FParse::Value(FCommandLine::Get(), TEXT("CELLOScenario="), Scenario);
	FParse::Value(FCommandLine::Get(), TEXT("CELLORunId="), RunId);
	FParse::Value(FCommandLine::Get(), TEXT("CELLOMesUrl="), MesBaseUrl);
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
	for (AActor* Actor : SpawnedActors)
	{
		if (IsValid(Actor))
		{
			Actor->Destroy();
		}
	}
	SpawnedActors.Reset();
	for (USceneComponent* Component : Spawned)
	{
		if (Component)
		{
			Component->DestroyComponent();
		}
	}
	Spawned.Reset();
	if (!AgvBlueprintClass)
	{
		AgvBlueprintClass = StaticLoadClass(AActor::StaticClass(), nullptr, TEXT("/Game/Blueprints/Logistics/BP_AGV.BP_AGV_C"));
	}
	if (!bDrawMapGeometry && AgvBlueprintClass)
	{
		// The level may contain demonstration AGVs. Only simulation-owned AGVs
		// should be visible during a run.
		for (TActorIterator<AActor> It(GetWorld(), AgvBlueprintClass); It; ++It)
		{
			It->SetActorHiddenInGame(true);
			It->SetActorEnableCollision(false);
			TArray<AActor*> ChildActors;
			It->GetAllChildActors(ChildActors);
			for (AActor* Child : ChildActors)
			{
				Child->SetActorHiddenInGame(true);
				Child->SetActorEnableCollision(false);
			}
		}
	}
	CellCenters.Reset();
	CellAisle.Reset();
	Bays.Reset();
	CellBoxes.Reset();
	Agvs.Reset();
	CarModels.Reset();
	CarOptions.Reset();
	CellStages.Reset();
	CarLabels.Reset();
	VehicleAgv.Reset();
	Sim.Reset();
	ViewTime = 0.0;
	NextEvent = 0;
	CompletedCount = 0;
	DueCompletedCount = 0;
	LateCount = 0;
	SetupCount = 0;
	AgvWaitSec = 0.0;
	ActiveAgvWaits.Reset();
	bCompletionLogged = false;
	PendingActuals.Reset();
	ActualsFlushTimer = 0.0;
	if (!MesClient.IsValid())
	{
		MesClient = MakeUnique<FCELLOMesClient>(MesBaseUrl);
	}
	else
	{
		MesClient->SetBaseUrl(MesBaseUrl);
	}

	if (!RunId.IsEmpty())
	{
		LoadRun();
		return true;
	}

	FCELLOSimInput Input;
	FString Error;
	if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), TEXT("TestData"), Scenario), Input, Error))
	{
		UE_LOG(LogTemp, Error, TEXT("CELLO 시뮬레이션: %s"), *Error);
		return false;
	}
	return StartInput(Input);
}

void ACELLOSimViewActor::LoadRun()
{
	MesClient->GetRunWorkOrders(RunId, FCELLOJsonResponseDelegate::CreateWeakLambda(this, [this](bool bOk, const FString& Orders)
	{
		if (!bOk)
		{
			UE_LOG(LogTemp, Error, TEXT("MES %s work-orders failed"), *RunId);
			return;
		}
		MesClient->GetRunLayout(RunId, FCELLOJsonResponseDelegate::CreateWeakLambda(this, [this, Orders](bool bLoaded, const FString& Layout)
		{
			FCELLOSimInput Input;
			FString Error;
			if (!bLoaded || !CELLOSimLoader::LoadJson(Orders, Layout, RunId, Input, Error))
			{
				UE_LOG(LogTemp, Error, TEXT("MES %s input failed: %s"), *RunId, *Error);
				return;
			}
			StartInput(Input);
			MesClient->PostStart(RunId, FCELLOJsonResponseDelegate::CreateWeakLambda(this, [this](bool bStarted, const FString&)
			{
				if (bStarted)
				{
					bRunStarted = true;
				}
				else
				{
					UE_LOG(LogTemp, Error, TEXT("MES %s start failed"), *RunId);
				}
			}));
		}));
	}));
}

bool ACELLOSimViewActor::StartInput(const FCELLOSimInput& Input)
{
	for (const FCELLOSimVehicleOrder& Vehicle : Input.Vehicles)
	{
		CarModels.Add(Vehicle.VehicleId, Vehicle.Model);
		CarOptions.Add(Vehicle.VehicleId, Vehicle.Options);
		FString Label = FString::Printf(TEXT("%s %s"), *Vehicle.VehicleId.Right(1), *Vehicle.Model);
		for (const FString& Option : Vehicle.Options)
		{
			Label += TEXT("+") + OptionShort(Option);
		}
		CarLabels.Add(Vehicle.VehicleId, Label);
	}
	VehicleCount = Input.Vehicles.Num();
	TravelTime = Input.TravelTimeSec;

	bMapMode = !Input.Points.IsEmpty();
	AgvSpeed = Input.AgvSpeedCmPerSec;
	StepSec = Input.StepSec;
	EntryPos = EntryPoint;
	PointPos.Reset();
	if (bMapMode)
	{
		BuildMapLayout(Input);
	}
	else
	{
		BuildGridLayout(Input);
	}

	FCELLOSimInput RunInput = Input;
	RunInput.bEnableTraffic = bEnableTraffic;
	Sim = MakeUnique<FCELLOSimCore>(RunInput);
	return true;
}

void ACELLOSimViewActor::AddCell(const FString& Id, const FString& Type, const FVector& Position)
{
	static const TArray<FString> Types = { TEXT("TRIM"), TEXT("MRG"), TEXT("FLEX"), TEXT("FINAL"), TEXT("INSP") };
	static const TCHAR* Codes[] = { TEXT("TR"), TEXT("CM"), TEXT("FX"), TEXT("FN"), TEXT("IN") };
	const int32 Index = Types.Find(Type);
	if (Index != INDEX_NONE)
	{
		CellStages.Add(Id, Index < 4 ? Index + 1 : 0);
		const FString Path = FString::Printf(TEXT("/Game/Blueprints/Cells/BP_Cell_%s.BP_Cell_%s_C"), Codes[Index], Codes[Index]);
		if (UClass* CellClass = StaticLoadClass(AActor::StaticClass(), nullptr, *Path))
		{
			const FVector WorldPosition = GetActorLocation() + Position;
			if (!bDrawMapGeometry)
			{
				for (TActorIterator<AActor> It(GetWorld(), CellClass); It; ++It)
				{
					if (It->GetActorLocation().Equals(WorldPosition, 1.0))
					{
						CellBoxes.Add(Id, AddBox(Position + FVector(0, -480, 30), FVector(1200, 65, 20), IdleColor));
						return;
					}
				}
				UE_LOG(LogTemp, Warning, TEXT("CELLO: placed cell %s not found at %s; spawning preview cell"), *Id, *WorldPosition.ToString());
			}
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AActor* Cell = GetWorld()->SpawnActor<AActor>(CellClass, GetActorLocation() + Position, FRotator::ZeroRotator, Params))
			{
				Cell->SetActorEnableCollision(false);
				SpawnedActors.Add(Cell);
				CellBoxes.Add(Id, AddBox(Position + FVector(0, -480, 30), FVector(1200, 65, 20), IdleColor));
				return;
			}
		}
	}
	CellBoxes.Add(Id, AddBox(Position, FVector(1200, 800, 20), IdleColor));
}

void ACELLOSimViewActor::BuildGridLayout(const FCELLOSimInput& Input)
{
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
		AddCell(Def.CellId, Def.Type, Center);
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
}

void ACELLOSimViewActor::BuildMapLayout(const FCELLOSimInput& Input)
{
	FVector2D Min(TNumericLimits<double>::Max(), TNumericLimits<double>::Max());
	FVector2D Max(TNumericLimits<double>::Lowest(), TNumericLimits<double>::Lowest());
	for (const FCELLOSimPoint& Point : Input.Points)
	{
		PointPos.Add(Point.Id, FVector(Point.X, Point.Y, 0.0));
		Min = FVector2D(FMath::Min(Min.X, Point.X), FMath::Min(Min.Y, Point.Y));
		Max = FVector2D(FMath::Max(Max.X, Point.X), FMath::Max(Max.Y, Point.Y));
	}

	// 길: 같은 두 지점 사이는 한 번만 그린다(방향은 표시하지 않는다).
	TSet<FString> Drawn;
	for (const FCELLOSimEdge& Edge : Input.Edges)
	{
		if (!bDrawMapGeometry)
		{
			break;
		}
		const FString Key = Edge.From < Edge.To ? Edge.From + TEXT("|") + Edge.To : Edge.To + TEXT("|") + Edge.From;
		if (Drawn.Contains(Key))
		{
			continue;
		}
		Drawn.Add(Key);
		const FVector A = PointPos.FindChecked(Edge.From);
		const FVector B = PointPos.FindChecked(Edge.To);
		const FVector Delta = B - A;
		AddBox((A + B) * 0.5 + FVector(0.0, 0.0, -20.0), FVector(Delta.Size() + 60.0, 180.0, 10.0), FLinearColor(0.08f, 0.08f, 0.08f), FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X)), 0.0));
	}

	for (const FCELLOSimPoint& Point : Input.Points)
	{
		const FVector Position = PointPos.FindChecked(Point.Id);
		if (Point.Type == TEXT("CELL"))
		{
			CellCenters.Add(Point.CellId, Position);
			const auto* Def = Input.Cells.FindByPredicate([&](const auto& Cell) { return Cell.CellId == Point.CellId; });
			AddCell(Point.CellId, Def ? Def->Type : FString(), Position);
			if (bDrawMapGeometry)
			{
				AddLabel(Position + FVector(0.0, 520.0, 60.0), Point.CellId, 260.f);
			}
		}
		else if (!bDrawMapGeometry)
		{
			if (Point.Type == TEXT("INBOUND"))
			{
				EntryPos = Position + FVector(0.0, 0.0, 40.0);
			}
		}
		else if (Point.Type == TEXT("WAIT"))
		{
			AddBox(Position + FVector(0.0, 0.0, -5.0), FVector(540.0, 260.0, 10.0), FLinearColor(0.12f, 0.16f, 0.3f));
		}
		else if (Point.Type == TEXT("JUNCTION"))
		{
			AddBox(Position + FVector(0.0, 0.0, -15.0), FVector(260.0, 260.0, 10.0), FLinearColor(0.2f, 0.2f, 0.05f));
		}
		else if (Point.Type == TEXT("INBOUND"))
		{
			EntryPos = Position + FVector(0.0, 0.0, 40.0);
			AddLabel(Position + FVector(0.0, -300.0, 60.0), TEXT("IN"), 320.f);
		}
		else if (Point.Type == TEXT("OUTBOUND"))
		{
			AddLabel(Position + FVector(0.0, -300.0, 60.0), TEXT("OUT"), 320.f);
		}
		else if (Point.Type == TEXT("CHARGER"))
		{
			AddBox(Position + FVector(0.0, 0.0, -10.0), FVector(500.0, 400.0, 10.0), FLinearColor(0.1f, 0.4f, 0.1f));
			AddLabel(Position + FVector(0.0, -300.0, 60.0), TEXT("CHG"), 260.f);
		}
	}

	// 전체가 한눈에 보이게 카메라를 맞춘다. 남쪽(+Y)에서 북쪽을 내려다본다.
	const FVector Center((Min.X + Max.X) * 0.5, (Min.Y + Max.Y) * 0.5, 0.0);
	const double Distance = FMath::Max((Max.X - Min.X) * 0.85, (Max.Y - Min.Y) * 1.5) + 1500.0;
	const double Pitch = FMath::DegreesToRadians(65.0);
	Camera->SetRelativeLocationAndRotation(Center + FVector(0.0, Distance * FMath::Cos(Pitch), Distance * FMath::Sin(Pitch)), FRotator(-65.0, -90.0, 0.0));
}

void ACELLOSimViewActor::MovePath(FAgvView& Agv, const TArray<FVector>& Path, double Start, double Duration, const TArray<double>& Offsets)
{
	Agv.Path = Path;
	Agv.PathOffsets = Offsets;
	if (Offsets.Num() != Path.Num())
	{
		Agv.PathOffsets.Reset();
		Agv.PathOffsets.Add(0.0);
		for (int32 Index = 1; Index < Path.Num(); ++Index)
		{
			Agv.PathOffsets.Add(Agv.PathOffsets.Last() + FVector::Dist(Path[Index - 1], Path[Index]));
		}
	}
	Agv.PathStart = Start;
	Agv.PathDuration = Duration;
}

void ACELLOSimViewActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Sim || (!RunId.IsEmpty() && !bRunStarted))
	{
		return;
	}

	if (!bPaused && !Sim->IsSettled())
	{
		ViewTime += static_cast<double>(DeltaSeconds) * Speed;
	}
	while (!Sim->IsSettled() && Sim->GetTime() <= ViewTime)
	{
		Sim->Step();
	}
	ApplyEvents();
	if (Sim->IsSettled())
	{
		ViewTime = Sim->GetTime();
	}
	UpdateAgvs(ViewTime);
	if (Sim->IsSettled() && !bCompletionLogged)
	{
		bCompletionLogged = true;
		UE_LOG(LogTemp, Display, TEXT("CELLO run settled: completed %d/%d, on time %d/%d, setups %d, AGV wait %.0f s, t=%.0f s"),
			CompletedCount, VehicleCount, DueCompletedCount - LateCount, DueCompletedCount, SetupCount, AgvWaitSec, Sim->GetTime());
#if !UE_BUILD_SHIPPING
		if (FParse::Param(FCommandLine::Get(), TEXT("CELLOShotOnComplete")))
		{
			FScreenshotRequest::RequestScreenshot(TEXT("CELLOCompletion"), true, false);
		}
#endif
	}

	if (!RunId.IsEmpty())
	{
		Report(DeltaSeconds);
	}

	if (GEngine)
	{
		double DisplayWait = AgvWaitSec;
		for (const auto& Wait : ActiveAgvWaits)
		{
			DisplayWait += FMath::Max(0.0, ViewTime - Wait.Value);
		}
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 0.f, FColor::White,
			FString::Printf(TEXT("t = %.0f s   done %d / %d   setups %d   on time %d / %d   AGV wait %.0f s\n x%.0f %s   [P] pause  [=/-] speed  [R] restart"),
				ViewTime, CompletedCount, VehicleCount, SetupCount, DueCompletedCount - LateCount, DueCompletedCount,
				DisplayWait, Speed, bPaused ? TEXT("(paused)") : TEXT("")),
			true, FVector2D(1.5, 1.5));
	}
}

void ACELLOSimViewActor::Report(float DeltaSeconds)
{
	ActualsFlushTimer += DeltaSeconds;
	RetryDelay -= DeltaSeconds;
	if (bSending || bReported || RetryDelay > 0)
	{
		return;
	}
	const bool bComplete = Sim->IsSettled() && PendingActuals.IsEmpty() && BatchSize < 0;
	if (!bComplete && BatchSize < 0)
	{
		if (!Sim->IsSettled() && PendingActuals.Num() < 200 && ActualsFlushTimer < (bPaused ? 2.0 : 1.0)
			&& !(bPaused && !PendingActuals.IsEmpty()))
		{
			return;
		}
		BatchSize = FMath::Min(PendingActuals.Num(), 200);
		BatchTime = ViewTime;
		BatchSpeed = Speed;
		bBatchPaused = bPaused;
		ActualsFlushTimer = 0;
	}

	bSending = true;
	auto Callback = FCELLOJsonResponseDelegate::CreateWeakLambda(this, [this, bComplete](bool bSuccess, const FString&)
	{
		bSending = false;
		if (!bSuccess)
		{
			RetryDelay = 1.f;
			UE_LOG(LogTemp, Warning, TEXT("MES %s report failed, retrying seq %d"), *RunId, Seq);
			return;
		}
		if (bComplete)
		{
			bReported = true;
			return;
		}
		PendingActuals.RemoveAt(0, BatchSize, EAllowShrinking::No);
		BatchSize = -1;
		++Seq;
	});
	if (bComplete)
	{
		MesClient->PostComplete(RunId, Seq - 1, Sim->GetTime(), Callback);
	}
	else
	{
		MesClient->PostRunActuals(RunId, Seq, MakeArrayView(PendingActuals).Left(BatchSize), BatchTime, bBatchPaused, BatchSpeed, Callback);
	}
}

void ACELLOSimViewActor::ApplyEvents()
{
	const TArray<FCELLOSimEvent>& Events = Sim->GetEvents();
	for (; NextEvent < Events.Num(); ++NextEvent)
	{
		const FCELLOSimEvent& Event = Events[NextEvent];
		if (Event.Kind == TEXT("vehicle.setup"))
		{
			++SetupCount;
		}
		if (Event.Kind == TEXT("agv.blockStart"))
		{
			ActiveAgvWaits.Add(Event.AgvId, Event.Time);
			SetColor(CellBoxes.FindRef(Event.CellId), BlockedColor);
		}
		else if (Event.Kind == TEXT("agv.blockEnd"))
		{
			AgvWaitSec += Event.DurationSec;
			ActiveAgvWaits.Remove(Event.AgvId);
			SetColor(CellBoxes.FindRef(Event.CellId), IdleColor);
		}
		if (!RunId.IsEmpty())
		{
			PendingActuals.Add(Event);
		}
		const FVector* Center = CellCenters.Find(Event.CellId);
	
		if (Event.Kind == TEXT("vehicle.released"))
		{
			FAgvView& Agv = FindOrAddAgv(Event.AgvId);
			MoveAgv(Agv, EntryPos, Event.Time, 0.0);
			const FString Model = CarModels.FindRef(Event.VehicleId);
			if (Agv.Actor)
			{
				const int32 TypeIdx = (!Model.IsEmpty() && Model[0] >= TEXT('A') && Model[0] <= TEXT('H')) ? (Model[0] - TEXT('A')) : 0;
				if (FIntProperty* TypeProp = FindFProperty<FIntProperty>(Agv.Actor->GetClass(), TEXT("VehicleType")))
				{
					TypeProp->SetPropertyValue_InContainer(Agv.Actor, TypeIdx);
				}
				if (UChildActorComponent* Carrier = Agv.Actor->FindComponentByClass<UChildActorComponent>())
				{
					if (Model.Len() == 1 && Model[0] >= 'A' && Model[0] <= 'H')
					{
						const FString Path = FString::Printf(TEXT("/Game/Blueprints/Vehicles/BP_Vehicle_%s.BP_Vehicle_%s_C"), *Model, *Model);
						Carrier->SetChildActorClass(StaticLoadClass(AActor::StaticClass(), nullptr, *Path));
					}
				}
				if (UFunction* SetBuildFn = Agv.Actor->FindFunction(TEXT("SetBuild")))
				{
					struct FSetBuildParams { int32 Stage; bool Sunroof; bool ADAS; };
					const auto& Options = CarOptions.FindChecked(Event.VehicleId);
					FSetBuildParams Params{ 0, Options.Contains(TEXT("SUNROOF")), Options.Contains(TEXT("ADAS")) };
					Agv.Actor->ProcessEvent(SetBuildFn, &Params);
				}
			}
			if (Agv.Car)
			{
				Agv.Car->SetVisibility(true);
				SetColor(Agv.Car, ModelColor(Model));
			}
			Agv.Label->SetText(FText::FromString(CarLabels.FindRef(Event.VehicleId)));
			Agv.Label->SetVisibility(true);
			VehicleAgv.Add(Event.VehicleId, Event.AgvId);
		}
		else if (bMapMode && (Event.Kind == TEXT("agv.depart") || Event.Kind == TEXT("agv.returnStart")) && !Event.Route.IsEmpty())
		{
			// 코어가 계산한 경로의 지점 순서를 그대로 따라간다. 걸리는 시간도 코어와 같게 올림한다.
			TArray<FString> Ids;
			Event.Route.ParseIntoArray(Ids, TEXT(">"));
			TArray<FVector> Path;
			for (const FString& Id : Ids)
			{
				Path.Add(PointPos.FindChecked(Id) + FVector(0.0, 0.0, 40.0));
			}
			const double Duration = FMath::CeilToDouble(Event.Distance / AgvSpeed / StepSec - KINDA_SMALL_NUMBER) * StepSec;
			MovePath(FindOrAddAgv(Event.AgvId), Path, Event.Time, Duration, Sim->GetRouteOffsets(Ids));
		}
		else if (bMapMode && (Event.Kind == TEXT("vehicle.setup") || Event.Kind == TEXT("vehicle.cellIn")))
		{
			SetColor(CellBoxes.FindRef(Event.CellId), Event.Kind == TEXT("vehicle.setup") ? SetupColor : WorkColor);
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
			if (FAgvView* Agv = Agvs.Find(VehicleAgv.FindRef(Event.VehicleId)))
			{
				if (Agv->Actor)
				{
					const int32 Stage = CellStages.FindRef(Event.CellId);
					if (Stage > 0)
					{
						if (UFunction* SetBuildFn = Agv->Actor->FindFunction(TEXT("SetBuild")))
						{
							struct FSetBuildParams { int32 Stage; bool Sunroof; bool ADAS; };
							const auto& Options = CarOptions.FindChecked(Event.VehicleId);
							FSetBuildParams Params{ Stage, Options.Contains(TEXT("SUNROOF")), Options.Contains(TEXT("ADAS")) };
							Agv->Actor->ProcessEvent(SetBuildFn, &Params);
						}
					}
				}
			}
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
			if (Event.DueSec >= 0.0)
			{
				++DueCompletedCount;
				LateCount += Event.MarginSec < 0.0 ? 1 : 0;
			}
			FAgvView& Agv = FindOrAddAgv(VehicleAgv.FindRef(Event.VehicleId));
			if (Agv.Car)
			{
				Agv.Car->SetVisibility(false);
			}
			if (Agv.Actor)
			{
				if (UChildActorComponent* Carrier = Agv.Actor->FindComponentByClass<UChildActorComponent>())
				{
					Carrier->SetChildActorClass(nullptr);
				}
			}
			Agv.Label->SetVisibility(false);
		}
		else if (Event.Kind == TEXT("agv.returnStart") && !bMapMode)
		{
			MoveAgv(FindOrAddAgv(Event.AgvId), EntryPoint, Event.Time, TravelTime);
		}
	}
}

void ACELLOSimViewActor::MoveAgv(FAgvView& Agv, const FVector& Target, double Start, double Duration)
{
	const FVector From = Agv.Actor ? (Agv.Actor->GetActorLocation() - GetActorLocation()) : Agv.Body->GetRelativeLocation();
	MovePath(Agv, Duration > 5.0 ? RouteTo(From, Target) : TArray<FVector>{ From, Target }, Start, Duration);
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

		double Remaining = Agv.PathOffsets.Last() * Alpha;
		FVector Location = Agv.Path.Last();
		FVector Dir = FVector::ZeroVector;
		for (int32 Index = 1; Index < Agv.Path.Num(); ++Index)
		{
			const double Length = Agv.PathOffsets[Index] - Agv.PathOffsets[Index - 1];
			if (Remaining <= Length && Length > 0.0)
			{
				Location = FMath::Lerp(Agv.Path[Index - 1], Agv.Path[Index], Remaining / Length);
				Dir = (Agv.Path[Index] - Agv.Path[Index - 1]).GetSafeNormal2D();
				break;
			}
			Remaining -= Length;
		}
		if (Agv.Actor)
		{
			Agv.Actor->SetActorLocation(GetActorLocation() + Location);
			if (!Dir.IsNearlyZero())
			{
				Agv.Actor->SetActorRotation(Dir.Rotation());
			}
		}
		if (Agv.Body)
		{
			Agv.Body->SetRelativeLocation(Location);
		}
		if (Agv.Car)
		{
			Agv.Car->SetRelativeLocation(Location + FVector(0.0, 0.0, 100.0));
		}
		Agv.Label->SetRelativeLocation(Location + FVector(0.0, 0.0, 300.0));
	}
}

ACELLOSimViewActor::FAgvView& ACELLOSimViewActor::FindOrAddAgv(const FString& AgvId)
{
	if (FAgvView* Found = Agvs.Find(AgvId))
	{
		return *Found;
	}
	FAgvView& Agv = Agvs.Add(AgvId);
	if (AgvBlueprintClass && GetWorld())
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Agv.Actor = GetWorld()->SpawnActor<AActor>(AgvBlueprintClass, GetActorLocation() + EntryPos, FRotator::ZeroRotator, Params);
		if (Agv.Actor)
		{
			SpawnedActors.Add(Agv.Actor);
		}
	}
	if (!Agv.Actor)
	{
		// 위에서 내려다볼 때 잘 보이도록 실제 AGV(약 1.7m × 3.8m)보다 크게 그리고, 눈에 띄는 색을 쓴다.
		Agv.Body = AddBox(EntryPos, FVector(700.0, 400.0, 40.0), FLinearColor(1.0f, 0.3f, 0.0f));
		Agv.Car = AddBox(EntryPos + FVector(0.0, 0.0, 100.0), FVector(620.0, 260.0, 150.0), FLinearColor::White);
		Agv.Car->SetVisibility(false);
	}
	Agv.Label = AddLabel(EntryPos + FVector(0.0, 0.0, 300.0), FString(), 200.f);
	if (!bDrawMapGeometry)
	{
		// 밝은 바닥 위에서는 검은 글자가 읽힌다.
		Agv.Label->SetTextRenderColor(FColor::Black);
	}
	Agv.Label->SetVisibility(false);
	return Agv;
}

UStaticMeshComponent* ACELLOSimViewActor::AddBox(const FVector& Location, const FVector& SizeCm, const FLinearColor& Color, const FRotator& Rotation)
{
	UStaticMeshComponent* Box = NewObject<UStaticMeshComponent>(this);
	Box->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetupAttachment(RootComponent);
	Box->SetRelativeLocation(Location);
	Box->SetRelativeRotation(Rotation);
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
