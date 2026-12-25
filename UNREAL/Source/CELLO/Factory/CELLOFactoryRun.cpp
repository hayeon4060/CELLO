#include "CELLOFactoryRun.h"

#include "CELLOCellCard.h"
#include "CELLOFactoryCamera.h"
#include "Camera/CameraComponent.h"
#include "Components/ChildActorComponent.h"
#include "Components/InputComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "CELLORunFeed.h"
#include "CELLORunReporter.h"
#include "CELLORunSwitch.h"
#include "../Sim/CELLOMesClient.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOSimLoader.h"
#include "../Sim/CELLOSimRoutes.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogCELLOFactory, Log, All);

namespace
{
	// 맵 좌표(cm). L_Dev_hong_FactoryRun의 배치와 같다. 길은 길 표(MapDirectory)를 쓰고, 여기는 연출 자리만 둔다.
	constexpr double ReturnY = 6100.0;
	const FVector2D DropPos(975.0, 4150.0);   // = 길 표 INBOUND
	const FVector2D LiftPos(14150.0, 4930.0); // = 길 표 OUTBOUND. 리프트 둘레(앞뒤 2 m)가 출고 구역(x 13900~15000) 안에 들어온다
	constexpr double OutFloorZ = 2.3;         // 출고 구역 바닥판 윗면. 리프트와 차가 이 위에 선다
	constexpr double OutFloorEndX = 15000.0;
	constexpr double LiftExitX = 14850.0;

	// 코어 따르기
	constexpr double CoreLookahead = 600.0;   // 코어를 화면보다 이만큼 앞서 돌린다(초)
	constexpr double SlotDepth = 525.0;       // 통로에서 대기 칸까지 거리(cm)
	constexpr double DropLead = 15.0;         // 투입 시각보다 이만큼 먼저 하강을 시작한다(초)
	constexpr double CatchUp = 2.5;           // 늦었을 때 낼 수 있는 속도(기본 속도의 배수)
	constexpr double DefaultAgvSpeed = 40.0;  // 계획에 AGV 속도가 없을 때(cm/s, 문서값 0.4 m/s)
	constexpr double QueueGap = 600.0;        // 빈 AGV 줄 간격
	constexpr double SidestepMax = 700.0;     // 이보다 짧은 직선은 돌지 않고 옆으로 간다
	constexpr double TurnShort = 60.0;        // 맞은편 대기 칸에 차가 있을 때 꺾는 지점을 이만큼 앞당긴다
	constexpr double LookAhead = 120.0;       // 이만큼 앞에서 다른 AGV와 닿는지 본다

	// AGV 바닥 면적: 양 끝이 둥근 막대(길이 4.9 m, 폭 2.6 m)로 본다.
	constexpr double HalfCore = 115.0;
	constexpr double Clearance = 270.0;
	constexpr double DeadlockSlack = 15.0;   // 서로 막고 섰을 때만 줄여 주는 간격(cm)
	constexpr double DeadlockBackAfter = 20.0;   // 서로 막고 이만큼(초) 서 있으면 한쪽이 물러난다
	constexpr double DeadlockBack = 200.0;        // 물러나는 거리(cm)
	constexpr double DeadlockGhostAfter = 180.0;  // 그래도 안 풀리면 한쪽이 그대로 지나간다

	constexpr double CarOnAgvZ = 32.0;
	constexpr double LiftRaise = 52.0;           // 바퀴 받침이 차를 더 드는 높이. AGV 받침(최고 65 cm)이 그 밑으로 지나간다
	constexpr double RailZ = 560.0;
	constexpr double HangerCarZ = 330.0;      // 레일에 매달려 갈 때 차 원점 높이
	constexpr double HangerPitch = 620.0;
	constexpr double HangerSpeed = 80.0;
	constexpr int32 HangerCount = 5;
	constexpr int32 PartsPerHanger = 8;       // 대차, 틀, 팔 2, 끈 4
	constexpr int32 FinishedStage = 4;

	/**
	 * 화면 규칙을 돌리는 고정 간격(가상 초). 배속·프레임과 상관없이 늘 이 간격으로만 나아가야 같은 계획이 같은 결과를 낸다.
	 * 1배속 60프레임에서 한 프레임이 한 걸음이라 움직임도 매끄럽다.
	 */
	constexpr double FixedStep = 1.0 / 60.0;
	constexpr int32 MaxStepsPerFrame = 4800;  // 한 프레임에 따라잡는 한도(80초). 넘으면 그만큼 느리게 갈 뿐 결과는 같다
	constexpr float MinTimeScale = 1.f;       // 1배속이 실제 공정 시간이다. 이 아래로는 내리지 않는다
	constexpr float MaxTimeScale = 2400.f;
	// 빨리 감기 때 한 프레임에 걸음 계산에 쓰는 실제 시간(초). 길수록 빨리 끝나지만 화면과 웹 명령이 그만큼 늦게 반응한다.
	constexpr double FastForwardFrameSeconds = 0.2;

	/** 걸음 안의 일마다 걸린 시간을 모은다(실행 인자 -CELLOStepProfile). 꺼져 있으면 재지 않는다. */
	struct FStepProfile
	{
		static constexpr int32 Count = 9;
		bool bOn = false;
		uint64 Cycles[Count] = {};
		uint64 Last = 0;
		void Begin()
		{
			if (bOn)
			{
				Last = FPlatformTime::Cycles64();
			}
		}
		void Mark(int32 Index)
		{
			if (bOn)
			{
				const uint64 Time = FPlatformTime::Cycles64();
				Cycles[Index] += Time - Last;
				Last = Time;
			}
		}
	};
	FStepProfile StepProfile;
	const TCHAR* const StepProfileNames[FStepProfile::Count] = { TEXT("코어"), TEXT("투입 짝짓기"), TEXT("AGV 사건"), TEXT("줄·대기 칸"), TEXT("AGV 이동"),
		TEXT("셀"), TEXT("행거"), TEXT("리프트·출고 차"), TEXT("끝 확인") };

	/** 사건 목록이 같은지 견주는 값. 보통 재생과 빨리 감기의 결과가 같은지 볼 때 쓴다. */
	uint32 EventFingerprint(const TArray<FCELLOSimEvent>& Events)
	{
		uint32 Crc = 0;
		for (const FCELLOSimEvent& Event : Events)
		{
			Crc = FCrc::StrCrc32(*FString::Printf(TEXT("%.4f|%s|%s|%s|%s|%.4f"), Event.Time, *Event.Kind, *Event.VehicleId, *Event.AgvId, *Event.CellId, Event.DurationSec), Crc);
		}
		return Crc;
	}

	/** 고장·복구와 그 때문에 달라진 일만 로그에 남긴다(docs/21). */
	void LogDisruption(const FCELLOSimEvent& Event)
	{
		if (Event.Kind == TEXT("cell.down") || Event.Kind == TEXT("cell.up"))
		{
			UE_LOG(LogCELLOFactory, Log, TEXT("SIM %.0f | %s | %s | %s -> %s | %.0f초 | %s"), Event.Time, *Event.Kind, *Event.CellId, *Event.From, *Event.To, Event.DurationSec, *Event.Rule);
		}
		else if (Event.Kind == TEXT("vehicle.redirected") || Event.Kind == TEXT("vehicle.reassigned"))
		{
			UE_LOG(LogCELLOFactory, Log, TEXT("SIM %.0f | %s | %s | %s -> %s"), Event.Time, *Event.Kind, *Event.VehicleId, *Event.From, *Event.To);
		}
		else if (Event.Kind == TEXT("vehicle.workDelayed"))
		{
			UE_LOG(LogCELLOFactory, Log, TEXT("SIM %.0f | %s | %s | %s | +%.0f초 | %s"), Event.Time, *Event.Kind, *Event.VehicleId, *Event.CellId, Event.DurationSec, *Event.Rule);
		}
		else if (Event.Kind == TEXT("vehicle.workPaused") || Event.Kind == TEXT("vehicle.workResumed") || Event.Kind == TEXT("vehicle.recoveryWait"))
		{
			UE_LOG(LogCELLOFactory, Log, TEXT("SIM %.0f | %s | %s | %s | 남은 작업 %.0f초"), Event.Time, *Event.Kind, *Event.VehicleId, *Event.CellId, Event.DurationSec);
		}
	}

	constexpr double ActivePollSeconds = 2.0;
	constexpr double ActiveSafetySeconds = 5.0; // 실행 변경 알림을 받고 있을 때의 확인 간격. 알림을 놓쳤을 때 따라잡는 용도다
	constexpr double PrepareNextSeconds = 10.0; // 끝난 화면을 이만큼 보여 준 뒤 다음 실행을 위해 레벨을 미리 연다(-CELLOPrepareNext=초, 0이면 끔)

	// 자유 시점이 움직일 수 있는 범위(cm). 건물 안, 바닥 위, 천장 아래
	const FVector FreeMin(-300.0, -300.0, 120.0);
	const FVector FreeMax(15500.0, 6800.0, 1900.0);
	// 카메라가 지붕 위에 있으면 이 높이(cm)보다 위는 그리지 않는다. 셀 카드(CardRoofMaxZ)보다 높고 천장 구조물보다 낮다.
	constexpr double RoofCutZ = 1000.0;

	// 셀 카드를 얹을 천장 찾기
	constexpr double CardRoofFallback = 300.0; // 둘레에서 아무것도 못 찾았을 때
	constexpr double CardRoofReach = 500.0;    // 셀 가운데에서 이 거리 안의 물체를 본다
	constexpr double CardRoofMaxExtent = 800.0;
	constexpr double CardRoofMaxZ = 900.0;
	constexpr float CarShotLift = 0.45f;       // 차 사진 밝기 보정(1보다 작을수록 밝다)
	constexpr double CardRingTop = 500.0;      // 천장 고리 윗면 높이(셀 모델 cello_cell.py의 RING_Z)

	// 셀 카드에 넣을 차 사진
	const FIntPoint CarShotSize(560, 280);
	constexpr int32 CarShotWait = 20;         // 차를 만든 뒤 찍기까지 기다리는 프레임(메시·텍스처가 올라오는 동안)
	constexpr int32 CarShotTakes = 4;         // 이어 찍는 횟수. 첫 장은 조명 계산이 덜 돼 거칠다
	/** CellWorks 순서의 공정 번호(0 TRIM ~ 4 INSP) */
	constexpr int32 CellStage[] = { 0, 0, 0, 1, 1, 2, 2, 2, 3, 3, 4, 4 };
	const FVector CarShotPos(7600.0, 3250.0, 1100.0); // 차 사진을 찍는 자리(건물 안 공중)

	/** 실행을 바꿀 때 레벨을 다시 열면서 넘겨주는 값 */
	struct FCarryOver
	{
		bool bValid = false;
		FString RunId;
		float TimeScale = MinTimeScale;
		int32 CameraIndex = INDEX_NONE;
		FVector FreeLoc = FVector::ZeroVector;
		FRotator FreeRot = FRotator::ZeroRotator;
		bool bFastForward = false;
	};
	FCarryOver Carry;

	constexpr double BlockedAfter = 5.0;      // 작업을 마치고 이만큼 못 떠나면 막힘으로 본다
	constexpr float PausedDilation = 0.0001f; // 엔진 최소값. 일시정지 중에도 키와 카메라가 움직이게 한다

	/** CellWorks의 순서 */
	const TCHAR* const CellTypes[] = { TEXT("TRIM"), TEXT("TRIM"), TEXT("TRIM"), TEXT("MRG"), TEXT("MRG"),
		TEXT("FLEX"), TEXT("FLEX"), TEXT("FLEX"), TEXT("FINAL"), TEXT("FINAL"), TEXT("INSP"), TEXT("INSP") };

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

	double GetValue(const UObject* Object, const TCHAR* Name)
	{
		const FProperty* Property = Object ? Object->GetClass()->FindPropertyByName(Name) : nullptr;
		if (const FDoubleProperty* Double = CastField<FDoubleProperty>(Property))
		{
			return Double->GetPropertyValue_InContainer(Object);
		}
		if (const FFloatProperty* Float = CastField<FFloatProperty>(Property))
		{
			return Float->GetPropertyValue_InContainer(Object);
		}
		return 0.0;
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

	/** 차종 코드 → 0~7. 서버는 A~H, 연습용 계획은 M01~M08을 쓴다. 모르는 코드는 INDEX_NONE. */
	int32 ModelIndex(const FString& Model)
	{
		const int32 Index = Model.Len() == 1 ? FChar::ToUpper(Model[0]) - TEXT('A') : FCString::Atoi(*Model.Mid(1)) - 1;
		return Index >= 0 && Index < 8 ? Index : INDEX_NONE;
	}

	/**
	 * 움직이는 부품의 겹침 감지와 길 찾기 갱신을 끈다. 이 화면은 둘 다 쓰지 않는데, 차와 AGV가 움직일 때마다 부품 수만큼 계산된다.
	 * 충돌 모양은 남긴다. 화면에서 차나 셀을 클릭하는 기능에 쓸 수 있다.
	 */
	void StopOverlapChecks(AActor* Actor)
	{
		if (!Actor || Actor->IsA<APawn>())
		{
			return;
		}
		for (UActorComponent* Component : Actor->GetComponents())
		{
			UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component);
			if (Primitive && Primitive->Mobility == EComponentMobility::Movable)
			{
				Primitive->SetGenerateOverlapEvents(false);
				Primitive->SetCanEverAffectNavigation(false);
			}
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
	CameraPresets = {
		{ TEXT("overview"), FVector(300.0, 6300.0, 1850.0), FRotator(-27.0, -32.0, 0.0) },
		{ TEXT("inbound"), FVector(2300.0, 5600.0, 900.0), FRotator(-22.0, -130.0, 0.0) },
		{ TEXT("cells"), FVector(4000.0, 5300.0, 1100.0), FRotator(-28.0, -65.0, 0.0) },
		{ TEXT("outbound"), FVector(12600.0, 5900.0, 800.0), FRotator(-20.0, -32.0, 0.0) },
		// 지붕 위에서 바로 아래로. 공장이 가로로 놓이고 입고가 왼쪽, 출고가 오른쪽이다.
		{ TEXT("top"), FVector(7600.0, 3250.0, 17800.0), FRotator(-90.0, -90.0, 0.0), 50.f } };
}

void ACELLOFactoryRun::BeginPlay()
{
	Super::BeginPlay();
	// 엔진 기본 상한은 20배다. 60배속을 쓰려고 올린다.
	GetWorldSettings()->MaxGlobalTimeDilation = FMath::Max(GetWorldSettings()->MaxGlobalTimeDilation, MaxTimeScale);
	FParse::Value(FCommandLine::Get(), TEXT("CELLOTimeScale="), TimeScale);
	const bool bCarried = Carry.bValid;
	const FString CarriedRunId = Carry.RunId;
	const bool bCarriedFast = bCarried && Carry.bFastForward;
	if (bCarried)
	{
		// 배속과 시점만 잇는다. 일시정지는 잇지 않는다(새로 고른 실행이 멈춘 채로 시작하면 안 된다).
		TimeScale = Carry.TimeScale;
		CameraIndex = Carry.CameraIndex;
		FreeLoc = Carry.FreeLoc;
		FreeRot = Carry.FreeRot;
		bRestoreCamera = true;
		// 한 번만 쓴다(에디터에서 다시 재생할 때 남아 있지 않게).
		Carry = FCarryOver();
	}
	TimeScale = FMath::Clamp(TimeScale, MinTimeScale, MaxTimeScale);
	ApplyTimeScale();
	UE_LOG(LogCELLOFactory, Log, TEXT("시작 배속 %.0f배(최소 %.0f배)"), TimeScale, MinTimeScale);

	if (CellWorks.Num() != UE_ARRAY_COUNT(CellTypes) || CellWorks.Contains(nullptr) || Agvs.IsEmpty() || Agvs.Contains(nullptr) || VehicleClasses.Num() < 8)
	{
		UE_LOG(LogCELLOFactory, Error, TEXT("CellWorks %d개(12개여야 함), Agvs %d개, VehicleClasses %d개를 확인하세요"),
			CellWorks.Num(), Agvs.Num(), VehicleClasses.Num());
		SetActorTickEnabled(false);
		return;
	}
	for (AActor* Work : CellWorks)
	{
		SetValue(Work, TEXT("bAutoPlay"), 0.0);
		// 셀 블루프린트가 먼저 돌게 한다. 스스로 바꾼 상태 색을 같은 프레임에 UpdateCellLights가 고쳐 깜박이지 않는다.
		AddTickPrerequisiteActor(Work);
	}
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		StopOverlapChecks(*It);
	}
	// 차는 공정마다 새로 생긴다.
	GetWorld()->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateWeakLambda(this, [](AActor* Actor) { StopOverlapChecks(Actor); }));

	StepProfile = FStepProfile();
	StepProfile.bOn = FParse::Param(FCommandLine::Get(), TEXT("CELLOStepProfile"));
	const bool bStartFast = bFastForward || bCarriedFast || FParse::Param(FCommandLine::Get(), TEXT("CELLOFastForward"));
	bFastForward = false;
	SetFastForward(bStartFast);

	SetupCards();
	if (APlayerController* Player = GetWorld()->GetFirstPlayerController())
	{
		EnableInput(Player);
		InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &ACELLOFactoryRun::OnWheelUp).bConsumeInput = false;
		InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &ACELLOFactoryRun::OnWheelDown).bConsumeInput = false;
	}

	FParse::Value(FCommandLine::Get(), TEXT("CELLORunId="), RunId);
	// 시험용: 다른 계획 폴더(프로젝트 폴더 기준)로 돌린다.
	FParse::Value(FCommandLine::Get(), TEXT("CELLOPlan="), PlanDirectory);
	// 서버 주소만 주고 실행 id를 안 주면 서버의 /runs/active를 따라간다(웹에서 고른 실행을 스스로 받는다).
	bFollowActive = FParse::Value(FCommandLine::Get(), TEXT("CELLOMesUrl="), MesBaseUrl) && RunId.IsEmpty();
	if (bFollowActive)
	{
		RunId = bCarried ? CarriedRunId : FString();
		UE_LOG(LogCELLOFactory, Log, TEXT("서버(%s)의 실행을 따라갑니다. 지금 실행: %s"), *MesBaseUrl, RunId.IsEmpty() ? TEXT("없음(기다림)") : *RunId);
		Feed = GetGameInstance()->GetSubsystem<UCELLORunFeed>();
		if (Feed)
		{
			// 알림에 담긴 실행 id는 쓰지 않는다. 바로 한 번 확인하면 알림이 밀려 있어도 마지막 실행만 따라간다.
			// 확인 중에 온 알림은 응답을 받은 다음 틱에 한 번 더 확인한다.
			Feed->OnActiveChanged.AddWeakLambda(this, [this]() { ActivePollDelay = 0.0; });
		}
	}
	else if (RunId.IsEmpty())
	{
		LoadPracticePlan();
		return;
	}
	MesClient = MakeShared<FCELLOMesClient>(MesBaseUrl);
	if (!RunId.IsEmpty())
	{
		RequestRun();
	}
}

// ---- 계획 읽기 ----

void ACELLOFactoryRun::RequestRun()
{
	bRequesting = true;
	const FString Requested = RunId;
	MesClient->GetRunWorkOrders(Requested, FCELLOJsonResponseDelegate::CreateWeakLambda(this, [this, Requested](bool bOrders, const FString& Orders)
	{
		if (Requested != RunId)
		{
			bRequesting = false; // 받는 사이에 실행이 바뀌었다. 다음 틱에 새 실행을 받는다
			return;
		}
		if (!bOrders)
		{
			OnLoadFailed(TEXT("작업지시를 받지 못했습니다"));
			return;
		}
		MesClient->GetRunLayout(Requested, FCELLOJsonResponseDelegate::CreateWeakLambda(this, [this, Requested, Orders](bool bLayout, const FString& Layout)
		{
			if (Requested != RunId)
			{
				bRequesting = false;
				return;
			}
			if (!bLayout)
			{
				OnLoadFailed(TEXT("레이아웃을 받지 못했습니다"));
				return;
			}
			bRequesting = false;
			FCELLOSimInput Input;
			FString Error;
			if (CELLOSimLoader::LoadJson(Orders, Layout, RunId, Input, Error) && SetServerStrategy(Orders, Input, Error) && BuildPlan(Input, true, Error))
			{
				StartFactory();
				return;
			}
			// 내용이 잘못된 것은 다시 받아도 같다. 실행 ID를 받았으면 연습용 계획으로 넘어가지 않고 멈춘다.
			LoadError = FString::Printf(TEXT("%s 작업지시를 쓸 수 없습니다: %s"), *RunId, *Error);
			UE_LOG(LogCELLOFactory, Error, TEXT("%s"), *LoadError);
		}));
	}));
}

void ACELLOFactoryRun::OnLoadFailed(const FString& Reason)
{
	bRequesting = false;
	++LoadFailures;
	LoadRetryDelay = 2.0;
	UE_LOG(LogCELLOFactory, Warning, TEXT("%s %s (%d/%d번째, %s)"), *RunId, *Reason, LoadFailures, MesLoadAttempts, *MesBaseUrl);
	if (LoadFailures >= MesLoadAttempts)
	{
		// 실행 ID를 받았으면 서버의 계획만 돌린다. 연습용 계획으로 넘어가면 다른 계획을 서버 실행으로 착각하게 된다.
		LoadError = FString::Printf(TEXT("%s 서버 연결 실패(%s): %s"), *RunId, *MesBaseUrl, *Reason);
		UE_LOG(LogCELLOFactory, Error, TEXT("%s. 실행을 멈춥니다"), *LoadError);
	}
}

// ---- 서버의 실행 따라가기 ----

void ACELLOFactoryRun::PollActive()
{
	bActiveRequesting = true;
	ActivePollDelay = Feed && Feed->IsConnected() ? ActiveSafetySeconds : ActivePollSeconds;
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(MesBaseUrl / TEXT("runs/active"));
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(5.f);
	Request->OnProcessRequestComplete().BindWeakLambda(this, [this](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		bActiveRequesting = false;
		const int32 Code = bConnected && Response.IsValid() ? Response->GetResponseCode() : 0;
		// 204 = 지금 돌릴 실행이 없다
		FString ActiveId;
		TSharedPtr<FJsonObject> Root;
		if (Code == 200 && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Root) && Root.IsValid())
		{
			Root->TryGetStringField(TEXT("runId"), ActiveId);
		}
		bActiveFailed = Code != 204 && ActiveId.IsEmpty();
		if (!bActiveFailed)
		{
			OnActiveRun(ActiveId);
		}
	});
	Request->ProcessRequest();
}

void ACELLOFactoryRun::OnActiveRun(const FString& ActiveId)
{
	switch (CELLORunSwitch::Decide(RunId, ActiveId, bStarted, Core && Core->IsFinished(), !LoadError.IsEmpty()))
	{
	case CELLORunSwitch::EAction::Keep:
		return;
	case CELLORunSwitch::EAction::Take:
		// 아직 시작하지 않아 공장이 처음 상태다. 레벨을 다시 열지 않고 실행만 바꾼다.
		RunId = ActiveId;
		LoadFailures = 0;
		LoadRetryDelay = 0.0;
		if (RunId.IsEmpty())
		{
			UE_LOG(LogCELLOFactory, Log, TEXT("시작하기 전에 실행이 닫혔습니다. 다음 실행을 기다립니다"));
		}
		else
		{
			UE_LOG(LogCELLOFactory, Log, TEXT("서버가 실행 %s를 열었습니다. 받아서 시작합니다"), *RunId);
		}
		return;
	case CELLORunSwitch::EAction::Reopen:
		// 실행이 바뀌었거나 서버가 멈췄다. 차·AGV·셀을 하나씩 되돌리지 않고 레벨을 다시 열어, 앞 실행의 상태와 실적이 섞이지 않게 한다.
		UE_LOG(LogCELLOFactory, Log, TEXT("실행 %s을(를) 끝내고 %s"), *RunId,
			ActiveId.IsEmpty() ? TEXT("기다립니다(서버에서 멈춤)") : *FString::Printf(TEXT("%s로 바꿉니다"), *ActiveId));
		ReopenLevel(ActiveId);
		return;
	}
}

void ACELLOFactoryRun::PrepareNextRun(double RealSeconds)
{
	static const double Hold = []()
	{
		double Value = PrepareNextSeconds;
		FParse::Value(FCommandLine::Get(), TEXT("CELLOPrepareNext="), Value);
		return Value;
	}();
	// 마지막 차의 출고, AGV 복귀, 서버 보고까지 모두 끝나야 한다. 하나라도 남았으면 다시 센다.
	const bool bDone = bFollowActive && !bPaused && Core && Core->IsSettled() && Completed >= Plan.Num() && NextEvent >= Core->GetEvents().Num()
		&& LiftStep == 0 && DropOwner == INDEX_NONE && LeavingCars.IsEmpty() && Reporter && Reporter->GetState() == FCELLORunReporter::EState::Done
		&& !AgvStates.ContainsByPredicate([](const FAgv& Agv) { return Agv.Job != EJob::Queue; });
	FinishedSeconds = bDone ? FinishedSeconds + RealSeconds : 0.0;
	if (Hold > 0.0 && FinishedSeconds >= Hold)
	{
		UE_LOG(LogCELLOFactory, Log, TEXT("실행 %s이(가) 끝나 다음 실행을 받을 준비를 합니다"), *RunId);
		ReopenLevel(FString());
	}
}

void ACELLOFactoryRun::ReopenLevel(const FString& NextRunId)
{
	Carry.bValid = true;
	Carry.RunId = NextRunId;
	Carry.TimeScale = TimeScale;
	Carry.CameraIndex = CameraIndex;
	Carry.FreeLoc = Camera ? Camera->GetActorLocation() : FreeLoc;
	Carry.FreeRot = Camera ? Camera->GetActorRotation() : FreeRot;
	// 웹은 ▶를 누르면서 빨리 감기를 켠다. 그 명령이 레벨을 다시 열기 전에 와도 새 실행에 이어지게 한다.
	// 서버에서 멈춰 다음 실행이 없을 때는 잇지 않는다.
	Carry.bFastForward = bFastNext || (bFastForward && !NextRunId.IsEmpty());
	// 보내던 실적은 버린다. 앞 실행은 서버에서 이미 닫혔다.
	Reporter.Reset();
	bFollowActive = false;
	SetActorTickEnabled(false);
	UGameplayStatics::OpenLevel(this, FName(*UWorld::RemovePIEPrefix(GetWorld()->GetOutermost()->GetName())));
}

bool ACELLOFactoryRun::SetServerStrategy(const FString& Orders, FCELLOSimInput& Input, FString& OutError)
{
	// 작업지시의 strategy(docs/19 §실행)를 그대로 코어에 넘긴다. 전략 ID와 규칙 버전은 서버가 정한 값이다.
	TSharedPtr<FJsonObject> Root;
	const TSharedPtr<FJsonObject>* Strategy = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Orders), Root) || !Root.IsValid()
		|| !Root->TryGetObjectField(TEXT("strategy"), Strategy))
	{
		OutError = TEXT("작업지시에 strategy가 없습니다");
		return false;
	}
	FString StrategyJson;
	FJsonSerializer::Serialize(Strategy->ToSharedRef(), TJsonWriterFactory<>::Create(&StrategyJson));
	if (!CELLOSimLoader::SetStrategy(Input, StrategyJson, OutError))
	{
		OutError = TEXT("strategy를 쓸 수 없습니다: ") + OutError;
		return false;
	}
	UE_LOG(LogCELLOFactory, Log, TEXT("%s 서버 전략 %s(%s)로 돌립니다"), *RunId, *Input.Strategy.StrategyId, *Input.Strategy.RuleSetVersion);
	return true;
}

bool ACELLOFactoryRun::LoadPracticePlan()
{
	FCELLOSimInput Input;
	FString Error;
	if (!CELLOSimLoader::LoadFromDirectory(FPaths::Combine(FPaths::ProjectDir(), PlanDirectory), Input, Error))
	{
		UE_LOG(LogCELLOFactory, Error, TEXT("생산계획을 읽지 못했습니다: %s"), *Error);
		SetActorTickEnabled(false);
		return false;
	}
	Input.AgvCount = Agvs.Num();
	// 폴더에 strategy.json(docs/11 §2)이 있으면 확정된 투입 순서 대신 그 전략으로 돌린다.
	FString StrategyJson;
	if (FFileHelper::LoadFileToString(StrategyJson, *FPaths::Combine(FPaths::ProjectDir(), PlanDirectory, TEXT("strategy.json"))))
	{
		// 실행 옵션 -CELLOStrategy=SLACK 으로 전략 이름만 바꿔 돌릴 수 있다(비교 실행용).
		FString StrategyId;
		TSharedPtr<FJsonObject> Spec;
		if (FParse::Value(FCommandLine::Get(), TEXT("CELLOStrategy="), StrategyId)
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(StrategyJson), Spec) && Spec.IsValid())
		{
			Spec->SetStringField(TEXT("strategyId"), StrategyId);
			StrategyJson.Reset();
			FJsonSerializer::Serialize(Spec.ToSharedRef(), TJsonWriterFactory<>::Create(&StrategyJson));
		}
		if (!CELLOSimLoader::SetStrategy(Input, StrategyJson, Error))
		{
			UE_LOG(LogCELLOFactory, Error, TEXT("strategy.json을 쓸 수 없습니다: %s"), *Error);
			SetActorTickEnabled(false);
			return false;
		}
		UE_LOG(LogCELLOFactory, Log, TEXT("전략 %s(%s)로 돌립니다"), *Input.Strategy.StrategyId, *Input.Strategy.RuleSetVersion);
	}
	if (!BuildPlan(Input, false, Error))
	{
		UE_LOG(LogCELLOFactory, Error, TEXT("%s"), *Error);
		SetActorTickEnabled(false);
		return false;
	}
	StartFactory();
	return true;
}

bool ACELLOFactoryRun::BuildPlan(FCELLOSimInput& Input, bool bFromServer, FString& OutError)
{
	// 서버가 보낸 셀 순서와 상관없이 레벨의 셀과 짝을 맞춘다.
	auto TypeRank = [](const FString& Type)
	{
		int32 Rank = 0;
		while (Rank < UE_ARRAY_COUNT(CellTypes) && Type != CellTypes[Rank])
		{
			++Rank;
		}
		return Rank;
	};
	Input.Cells.StableSort([&TypeRank](const FCELLOSimCellDef& A, const FCELLOSimCellDef& B)
	{
		const int32 RankA = TypeRank(A.Type);
		const int32 RankB = TypeRank(B.Type);
		return RankA != RankB ? RankA < RankB : A.CellId < B.CellId;
	});
	bool bSameCells = Input.Cells.Num() == CellWorks.Num();
	for (int32 Index = 0; bSameCells && Index < Input.Cells.Num(); ++Index)
	{
		bSameCells = Input.Cells[Index].Type == CellTypes[Index];
	}
	if (!bSameCells)
	{
		OutError = TEXT("셀 구성이 레벨(TRIM 3, MRG 2, FLEX 3, FINAL 2, INSP 2)과 다릅니다");
		return false;
	}
	if (Input.AgvCount > Agvs.Num())
	{
		OutError = FString::Printf(TEXT("AGV %d대가 필요하지만 레벨에는 %d대가 있습니다"), Input.AgvCount, Agvs.Num());
		return false;
	}
	if (!LoadLevelMap(Input, OutError))
	{
		return false;
	}

	// 차마다 셀별 작업 시간을 미리 구해 둔다. 셀 블루프린트가 동작 길이를 알아야 해서다.
	// 화면이 따르는 순서·배정·시각은 아래에서 따로 돌리는 코어의 사건이다.
	// 화면 지연을 코어에 알리면(bConfirmToCore) 배정이 이 계산과 달라질 수 있다. 작업 시간은 공정 종류가 같으면 같다.
	Input.bExternalCompletion = false;
	FCELLOSimCore Preview(Input, &PlanMemo);
	if (!Preview.RunToEnd())
	{
		OutError = TEXT("계획이 시간 안에 끝나지 않습니다");
		return false;
	}

	CellIndexById.Reset();
	for (int32 Index = 0; Index < Input.Cells.Num(); ++Index)
	{
		CellIndexById.Add(Input.Cells[Index].CellId, Index);
	}

	TArray<FPlanCar> NewPlan;
	Input.Vehicles.StableSort([](const FCELLOSimVehicleOrder& A, const FCELLOSimVehicleOrder& B) { return A.ReleaseSeq < B.ReleaseSeq; });
	CarIndexById.Reset();
	for (const FCELLOSimVehicleOrder& Order : Input.Vehicles)
	{
		const int32 Type = ModelIndex(Order.Model);
		if (Type == INDEX_NONE)
		{
			OutError = FString::Printf(TEXT("%s의 차종 %s를 모릅니다"), *Order.VehicleId, *Order.Model);
			return false;
		}
		CarIndexById.Add(Order.VehicleId, NewPlan.Num());
		FPlanCar& Car = NewPlan.AddDefaulted_GetRef();
		Car.Id = Order.VehicleId;
		Car.Type = Type;
		// 연습용 계획에 옵션이 없으면 골고루 보이게 정한다.
		const bool bNoOptions = !bFromServer && Order.Options.IsEmpty();
		Car.bSunroof = bNoOptions ? NewPlan.Num() % 2 == 0 : Order.Options.Contains(TEXT("SUNROOF"));
		Car.bADAS = bNoOptions ? Type % 4 == 1 || Type % 4 == 2 : Order.Options.Contains(TEXT("ADAS"));
	}

	TMap<FString, double> WorkStart;
	for (const FCELLOSimEvent& Event : Preview.GetEvents())
	{
		const int32* CarIndex = CarIndexById.Find(Event.VehicleId);
		if (!CarIndex)
		{
			continue;
		}
		FPlanCar& Car = NewPlan[*CarIndex];
		if (Event.Kind == TEXT("vehicle.cellSelected"))
		{
			Car.Route.AddDefaulted_GetRef().Cell = CellIndexById.FindChecked(Event.CellId);
		}
		else if (Event.Kind == TEXT("vehicle.setup"))
		{
			Car.Route.Last().SetupSeconds = Event.DurationSec;
		}
		else if (Event.Kind == TEXT("vehicle.cellIn"))
		{
			WorkStart.Add(Event.VehicleId, Event.Time);
		}
		else if (Event.Kind == TEXT("vehicle.cellOut"))
		{
			Car.Route.Last().WorkSeconds = FMath::Max(1.0, Event.Time - WorkStart.FindRef(Event.VehicleId));
		}
	}

	Plan = MoveTemp(NewPlan);
	Cells.Reset();
	for (int32 Index = 0; Index < CellWorks.Num(); ++Index)
	{
		FCell& Cell = Cells.AddDefaulted_GetRef();
		Cell.Id = Input.Cells[Index].CellId;
		Cell.Pos = FVector2D(CellWorks[Index]->GetActorLocation());
		for (int32 Slot = 0; Slot < 3; ++Slot)
		{
			const FVector2D* Wait = Points.Find(FString::Printf(TEXT("%s-W%d"), *Cell.Id, Slot + 1));
			if (!Wait)
			{
				OutError = FString::Printf(TEXT("길 표에 %s-W%d 지점이 없습니다"), *Cell.Id, Slot + 1);
				return false;
			}
			Cell.Wait[Slot] = *Wait;
		}
		if (FVector2D::Distance(Points.FindRef(Cell.Id), Cell.Pos) > 20.0)
		{
			UE_LOG(LogCELLOFactory, Warning, TEXT("%s: 길 표 지점과 레벨 셀 위치가 %.0f cm 다릅니다"), *Cell.Id, FVector2D::Distance(Points.FindRef(Cell.Id), Cell.Pos));
		}
	}
	// 계획보다 많은 AGV는 숨긴다.
	for (int32 Index = Input.AgvCount; Index < Agvs.Num(); ++Index)
	{
		Agvs[Index]->SetActorHiddenInGame(true);
		ShowAgvCar(Agvs[Index], false);
	}
	Agvs.SetNum(Input.AgvCount);
	AgvSpeed = Input.AgvSpeedCmPerSec;
	CoreInput = Input;
	CoreInput.bExternalCompletion = bConfirmToCore;
	if (!LoadDisruption(CoreInput, OutError))
	{
		return false;
	}
	LoadWorkDelays();
	if (bFromServer)
	{
		bLoopPlan = false;
		Reporter = MakeShared<FCELLORunReporter>(MesBaseUrl, RunId);
	}
	UE_LOG(LogCELLOFactory, Log, TEXT("생산계획 %d대(%s), 셀 %d개, AGV %d대 %.0f cm/s, 계산상 끝 %.0f초"),
		Plan.Num(), bFromServer ? *RunId : *PlanDirectory, Cells.Num(), Agvs.Num(), AgvSpeed, Preview.GetTime());
	return true;
}

bool ACELLOFactoryRun::LoadDisruption(FCELLOSimInput& Input, FString& OutError) const
{
	FString File = DisruptionFile;
	FParse::Value(FCommandLine::Get(), TEXT("CELLODisruption="), File);
	if (File.IsEmpty())
	{
		return true;
	}
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(FPaths::ProjectDir(), File)))
	{
		OutError = FString::Printf(TEXT("돌발상황 시나리오를 읽지 못했습니다: %s"), *File);
		return false;
	}
	// 같은 시나리오 파일로 대응 방식만 바꿔 비교할 수 있게 실행 인자로도 받는다.
	FString Response;
	if (!CELLOSimLoader::SetDisruption(Input, Json, OutError)
		|| (FParse::Value(FCommandLine::Get(), TEXT("CELLODisruptionResponse="), Response) && !CELLOSimLoader::SetDisruptionResponse(Input, Response, OutError)))
	{
		return false;
	}
	UE_LOG(LogCELLOFactory, Log, TEXT("돌발상황 시나리오 %s: 셀 상태 변화 %d건, 대응 %s"), *File, Input.CellStatusChanges.Num(),
		Input.bAvoidDownCells ? TEXT("RULE(고장 셀을 후보에서 뺌)") : TEXT("LIMITED(대응 제한 기준안)"));
	return true;
}

bool ACELLOFactoryRun::SetCellAvailable(const FString& CellId, bool bAvailable, double DurationSec)
{
	FCELLOSimCellStatusChange Change;
	Change.CellId = CellId;
	Change.bAvailable = bAvailable;
	Change.DurationSec = DurationSec;
	Change.Source = TEXT("MANUAL");
	return Core && Core->ApplyCellStatus(Change);
}

bool ACELLOFactoryRun::DelayCellWork(const FString& CellId, double ExtraSec)
{
	return Core && Core->DelayCellWork(CellId, ExtraSec);
}

void ACELLOFactoryRun::LoadWorkDelays()
{
	// -CELLOWorkDelay=TRIM-01@12600+600,MRG-01@20000+900 : 셀@시각(가상 초)+늘릴 시간(가상 초)
	WorkDelays.Reset();
	FString Text;
	if (!FParse::Value(FCommandLine::Get(), TEXT("CELLOWorkDelay="), Text, false))
	{
		return;
	}
	TArray<FString> Items;
	Text.ParseIntoArray(Items, TEXT(","));
	for (const FString& Item : Items)
	{
		FString CellId, Rest, At, Extra;
		if (Item.Split(TEXT("@"), &CellId, &Rest) && Rest.Split(TEXT("+"), &At, &Extra) && FCString::Atod(*Extra) > 0.0)
		{
			WorkDelays.Add({ CellId.TrimStartAndEnd(), FCString::Atod(*At), FCString::Atod(*Extra) });
		}
		else
		{
			UE_LOG(LogCELLOFactory, Warning, TEXT("-CELLOWorkDelay의 '%s'를 읽지 못했습니다. 형식: 셀@시각+초 (예: TRIM-01@12600+600)"), *Item);
		}
	}
	WorkDelays.StableSort([](const FWorkDelay& A, const FWorkDelay& B) { return A.At < B.At; });
}

bool ACELLOFactoryRun::LoadLevelMap(FCELLOSimInput& Input, FString& OutError)
{
	const FString Directory = FPaths::Combine(FPaths::ProjectDir(), MapDirectory);
	TArray<FString> PointLines, EdgeLines;
	if (!FFileHelper::LoadFileToStringArray(PointLines, *FPaths::Combine(Directory, TEXT("points.csv")))
		|| !FFileHelper::LoadFileToStringArray(EdgeLines, *FPaths::Combine(Directory, TEXT("edges.csv"))))
	{
		OutError = FString::Printf(TEXT("%s의 points.csv, edges.csv를 읽지 못했습니다"), *MapDirectory);
		return false;
	}
	TArray<FCELLOSimPoint> MapPoints;
	TArray<FCELLOSimEdge> MapEdges;
	for (int32 Line = 1; Line < PointLines.Num(); ++Line)
	{
		TArray<FString> Columns;
		if (PointLines[Line].ParseIntoArray(Columns, TEXT(","), false) >= 5)
		{
			MapPoints.Add({ Columns[0].TrimStartAndEnd(), Columns[1].TrimStartAndEnd(), Columns[2].TrimStartAndEnd(),
				FCString::Atod(*Columns[3]), FCString::Atod(*Columns[4]) });
		}
	}
	for (int32 Line = 1; Line < EdgeLines.Num(); ++Line)
	{
		TArray<FString> Columns;
		if (EdgeLines[Line].ParseIntoArray(Columns, TEXT(","), false) >= 3)
		{
			MapEdges.Add({ Columns[0].TrimStartAndEnd(), Columns[1].TrimStartAndEnd(), FCString::Atod(*Columns[2]) });
		}
	}
	TSharedPtr<FCELLOSimRoutes> NewRoutes = MakeShared<FCELLOSimRoutes>();
	if (!NewRoutes->Build(MapPoints, MapEdges, OutError))
	{
		return false;
	}

	Points.Reset();
	NodeCell.Reset();
	InboundId.Reset();
	OutboundId.Reset();
	TMap<FString, const FCELLOSimPoint*> ById;
	for (const FCELLOSimPoint& Point : MapPoints)
	{
		ById.Add(Point.Id, &Point);
		Points.Add(Point.Id, FVector2D(Point.X, Point.Y) + MapOffset);
		if (Point.Type == TEXT("INBOUND") && InboundId.IsEmpty())
		{
			InboundId = Point.Id;
		}
		else if (Point.Type == TEXT("OUTBOUND") && OutboundId.IsEmpty())
		{
			OutboundId = Point.Id;
		}
	}
	for (const FCELLOSimEdge& Edge : MapEdges)
	{
		const FCELLOSimPoint* const* To = ById.Find(Edge.To);
		if (To && (*To)->Type == TEXT("WAIT"))
		{
			NodeCell.Add(Edge.From, (*To)->CellId);
		}
	}

	// 빈 AGV 줄: 입고 지점에서 복귀로를 거슬러 올라간다.
	QueueLine.Reset();
	QueueLength = 0.0;
	for (const TCHAR* Id : { *InboundId, TEXT("CHG-OUT"), TEXT("CHG-IN"), TEXT("RET-W"), TEXT("RET-E") })
	{
		const FVector2D* Point = Points.Find(Id);
		if (!Point)
		{
			OutError = FString::Printf(TEXT("길 표에 %s 지점이 없습니다(빈 AGV 줄에 씀)"), Id);
			return false;
		}
		QueueLength += QueueLine.IsEmpty() ? 0.0 : FVector2D::Distance(QueueLine.Last(), *Point);
		QueueLine.Add(*Point);
	}
	if (OutboundId.IsEmpty())
	{
		OutError = TEXT("길 표에 OUTBOUND 지점이 없습니다");
		return false;
	}
	// 셀 이름이 길 표에 없으면 코어가 길을 못 찾아 멈춘다. 서버 데이터가 다를 때 여기서 알린다.
	for (const FCELLOSimCellDef& Cell : Input.Cells)
	{
		if (!Points.Contains(Cell.CellId))
		{
			OutError = FString::Printf(TEXT("길 표 %s에 셀 %s 지점이 없습니다"), *MapDirectory, *Cell.CellId);
			return false;
		}
	}

	if (!Input.Points.IsEmpty() && Input.Points.Num() != MapPoints.Num())
	{
		UE_LOG(LogCELLOFactory, Warning, TEXT("계획의 맵(지점 %d개) 대신 이 레벨의 맵 %s(지점 %d개)로 돌립니다"), Input.Points.Num(), *MapDirectory, MapPoints.Num());
	}
	Input.Points = MoveTemp(MapPoints);
	Input.Edges = MoveTemp(MapEdges);
	if (Input.AgvSpeedCmPerSec <= 0.0)
	{
		Input.AgvSpeedCmPerSec = DefaultAgvSpeed;
	}
	Routes = NewRoutes;
	return true;
}

void ACELLOFactoryRun::StartFactory()
{
	PlaceAgvs();
	SetupHangers();
	LiftHeight = -CarOnAgvZ;
	UpdateLift(0.0);
	LiftPads = AddMesh(LiftPadMesh);
	RestartCore();
	bStarted = true;
}

void ACELLOFactoryRun::PlaceAgvs()
{
	for (int32 Index = 0; Index < Agvs.Num(); ++Index)
	{
		FAgv& Agv = AgvStates.AddDefaulted_GetRef();
		Agv.QueueDist = QueueGap * Index;
		Agv.Pose = QueuePose(Agv.QueueDist);
		IdleOrder.Add(Index);
		Agvs[Index]->SetActorLocationAndRotation(FVector(Agv.Pose.Pos, Agvs[Index]->GetActorLocation().Z), FRotator(0.0, Agv.Pose.Yaw, 0.0));
		ShowAgvCar(Agvs[Index], false);
		SetLight(Index, 2);
	}
}

// ---- 코어 ----

void ACELLOFactoryRun::RestartCore()
{
	Core = MakeShared<FCELLOSimCore>(CoreInput, &PlanMemo);
	// 다시 시작할 때마다 실행 코어가 어떤 전략으로 도는지 남긴다(웹에서 고른 값과 맞는지 확인용).
	UE_LOG(LogCELLOFactory, Log, TEXT("실행 코어: 전략 %s, 규칙 %s, 계획 %s"),
		CoreInput.bHasStrategy ? *CoreInput.Strategy.StrategyId : TEXT("없음(고정 순서)"),
		CoreInput.bHasStrategy ? *CoreInput.Strategy.RuleSetVersion : TEXT("-"),
		RunId.IsEmpty() ? *PlanDirectory : *RunId);
	CoreOffset = Now;
	NextEvent = 0;
	NextWorkDelay = 0;
	CoreQueues.Reset();
	CoreToScreen.Reset();
	PendingRelease.Reset();
	Completed = 0;
	LastShipTime = -1.0;
	for (FAgv& Agv : AgvStates)
	{
		Agv.Core.Reset();
		Agv.bArrivalSent = false;
		Agv.bArrivalDue = false;
		Agv.bWorkDue = false;
		Agv.bReturnDue = false;
	}
}

double ACELLOFactoryRun::TravelSeconds(double Distance) const
{
	const double Step = FMath::Max(CoreInput.StepSec, 0.001);
	return FMath::CeilToDouble(Distance / CoreInput.AgvSpeedCmPerSec / Step - KINDA_SMALL_NUMBER) * Step;
}

void ACELLOFactoryRun::PumpCore()
{
	// 완료를 코어에 알릴 때: 코어는 화면 시계와 같이 간다. 도착·복귀 예정 시각이 됐는데 화면이 아직이면 코어가 멈춰 기다린다.
	// 알리지 않을 때: 코어를 화면보다 조금 앞서 돌린다(투입 전에 하강을 시작하고, 대기 칸 순서를 미리 안다).
	const double Ahead = CoreInput.bExternalCompletion ? 0.0 : CoreLookahead;
	while (!Core->IsSettled() && Core->GetTime() + CoreOffset <= Now + Ahead)
	{
		for (; NextWorkDelay < WorkDelays.Num() && WorkDelays[NextWorkDelay].At <= Core->GetTime(); ++NextWorkDelay)
		{
			const FWorkDelay& Delay = WorkDelays[NextWorkDelay];
			if (!Core->DelayCellWork(Delay.CellId, Delay.ExtraSec, TEXT("SCENARIO")))
			{
				UE_LOG(LogCELLOFactory, Warning, TEXT("작업 지연을 넣지 못했습니다: 모르는 셀 %s"), *Delay.CellId);
			}
		}
		Core->Step();
		if (Core->IsHolding())
		{
			break;
		}
	}
	// 코어가 화면의 완료를 오래 기다리면 누구를 기다리는지 한 번 남긴다.
	if (!Core->IsHolding())
	{
		HoldSince = Now;
		bHoldLogged = false;
		HoldLogAt = 300.0;
	}
	else if (Now - HoldSince > HoldLogAt)
	{
		HoldLogAt += 1200.0;
		bHoldLogged = true;
		for (const FCELLOSimCore::FInFlight& Item : Core->GetInFlight())
		{
			if (!Item.bAwaiting)
			{
				continue;
			}
			const int32* Screen = CoreToScreen.Find(Item.AgvId);
			const FAgv* Agv = Screen ? &AgvStates[*Screen] : nullptr;
			const TArray<FCELLOSimEvent>* Queue = CoreQueues.Find(Item.AgvId);
			UE_LOG(LogCELLOFactory, Warning, TEXT("코어가 %.0f초째 기다림: %s %s %s 예정 %.0f | 화면 AGV %d 일 %d 셀 %d 칸 %d 길 %d 도착알림 %d 복귀대기 %d 다음 사건 %s"),
				Now - HoldSince, *Item.Kind, *Item.AgvId, *Item.VehicleId, Item.DueTime + CoreOffset,
				Screen ? *Screen + 1 : 0, Agv ? static_cast<int32>(Agv->Job) : -1, Agv ? Agv->Cell : -1, Agv ? Agv->Slot : -1, Agv ? Agv->Path.Num() : -1,
				Agv ? Agv->bArrivalSent : 0, Agv ? Agv->bReturnDue : 0, Queue && !Queue->IsEmpty() ? *(*Queue)[0].Kind : TEXT("없음"));
			if (Agv)
			{
				UE_LOG(LogCELLOFactory, Warning, TEXT("  이 AGV 위치 (%.0f, %.0f) 방향 %.0f, 다음 길 (%.0f, %.0f), 막는 AGV %d, 도착 재시도 %d"), Agv->Pose.Pos.X, Agv->Pose.Pos.Y, Agv->Pose.Yaw,
					Agv->Path.IsEmpty() ? 0.0 : Agv->Path[0].Pos.X, Agv->Path.IsEmpty() ? 0.0 : Agv->Path[0].Pos.Y, Agv->BlockedBy + 1, Agv->bArrivalDue);
				if (AgvStates.IsValidIndex(Agv->BlockedBy))
				{
					const FAgv& By = AgvStates[Agv->BlockedBy];
					UE_LOG(LogCELLOFactory, Warning, TEXT("  막는 AGV %d 위치 (%.0f, %.0f) 방향 %.0f 일 %d 셀 %d 칸 %d 길 %d 막는 AGV %d"), Agv->BlockedBy + 1, By.Pose.Pos.X, By.Pose.Pos.Y, By.Pose.Yaw,
						static_cast<int32>(By.Job), By.Cell, By.Slot, By.Path.Num(), By.BlockedBy + 1);
				}
			}
			if (Agv && Cells.IsValidIndex(Agv->Cell))
			{
				const FCell& Cell = Cells[Agv->Cell];
				for (int32 Who : { Cell.Current, Cell.Slots[0], Cell.Slots[1], Cell.Slots[2] })
				{
					if (!AgvStates.IsValidIndex(Who))
					{
						UE_LOG(LogCELLOFactory, Warning, TEXT("  %s 자리 비어 있음(셀 단계 %d)"), *Cell.Id, static_cast<int32>(Cell.Phase));
						continue;
					}
					const FAgv& Other = AgvStates[Who];
					const TArray<FCELLOSimEvent>* OtherQueue = CoreQueues.Find(Other.Core);
					UE_LOG(LogCELLOFactory, Warning, TEXT("  위치 (%.0f, %.0f) 방향 %.0f, 다음 길 (%.0f, %.0f) 방향 %.0f, 칸 W1 (%.0f, %.0f) W2 (%.0f, %.0f)"), Other.Pose.Pos.X, Other.Pose.Pos.Y, Other.Pose.Yaw,
						Other.Path.IsEmpty() ? 0.0 : Other.Path[0].Pos.X, Other.Path.IsEmpty() ? 0.0 : Other.Path[0].Pos.Y, Other.Path.IsEmpty() ? 0.0 : Other.Path[0].Yaw,
						Cell.Wait[0].X, Cell.Wait[0].Y, Cell.Wait[1].X, Cell.Wait[1].Y);
					UE_LOG(LogCELLOFactory, Warning, TEXT("  %s AGV %d %s 일 %d 칸 %d 길 %d 움직임 %d 셀 단계 %d 다음 사건 %s %s"), *Cell.Id, Who + 1, *Other.Car.Id,
						static_cast<int32>(Other.Job), Other.Slot, Other.Path.Num(), Other.bMoving, static_cast<int32>(Cell.Phase),
						OtherQueue && !OtherQueue->IsEmpty() ? *(*OtherQueue)[0].Kind : TEXT("없음"), OtherQueue && !OtherQueue->IsEmpty() ? *(*OtherQueue)[0].CellId : TEXT(""));
				}
			}
		}
	}
	const TArray<FCELLOSimEvent>& Events = Core->GetEvents();
	for (; NextEvent < Events.Num(); ++NextEvent)
	{
		const FCELLOSimEvent& Event = Events[NextEvent];
		if (Reporter)
		{
			Reporter->Add(Event);
		}
		LogDisruption(Event);
		if (Event.Kind == TEXT("vehicle.workDelayed"))
		{
			// 코어는 이 차가 셀에 도착한 뒤에만 작업을 시작하므로, 이때 화면의 AGV는 이미 그 셀에 있다.
			const int32* Screen = CoreToScreen.Find(Event.AgvId);
			const int32* CellIndex = CellIndexById.Find(Event.CellId);
			if (Screen && CellIndex)
			{
				AgvStates[*Screen].WorkExtra += Event.DurationSec;
				if (Cells[*CellIndex].Current == *Screen && Cells[*CellIndex].Phase == ECellPhase::Work)
				{
					// 남은 팔 동작을 늘어난 시간에 맞춰 다시 짜게 한다(UpdateCells).
					Cells[*CellIndex].WorkScale = -1.f;
				}
			}
			continue;
		}
		if (Event.AgvId.IsEmpty())
		{
			continue;
		}
		if (Event.Kind == TEXT("vehicle.released"))
		{
			PendingRelease.Add(Event.AgvId);
		}
		else if (Event.Kind == TEXT("agv.depart"))
		{
			if (const int32* CellIndex = CellIndexById.Find(Event.CellId))
			{
				Cells[*CellIndex].Incoming.Add({ Event.VehicleId, Event.Time + CoreOffset + TravelSeconds(Event.Distance) });
			}
		}
		CoreQueues.FindOrAdd(Event.AgvId).Add(Event);
	}
}

void ACELLOFactoryRun::BindReleases()
{
	// 화면 AGV와 코어 AGV는 투입할 때 짝을 짓는다. 줄 앞부터 맡기므로 코어가 어느 AGV를 골랐는지와 상관없이 줄이 꼬이지 않는다.
	while (!PendingRelease.IsEmpty() && !CoreToScreen.Contains(PendingRelease[0]))
	{
		const int32* Free = IdleOrder.FindByPredicate([this](int32 Index) { return AgvStates[Index].Core.IsEmpty(); });
		if (!Free)
		{
			return;
		}
		// 줄에서 더 앞에 선 AGV가 아직 코어의 복귀 완료 사건을 기다리는 중이면, 그 남은 이름을 뒤의 빈 AGV에 넘기고
		// 앞 AGV가 새 투입을 맡는다. (줄은 앞에서부터만 나갈 수 있다. 넘기지 않으면 뒤 AGV가 투입을 맡고도 못 나가
		// 코어가 그 도착을 기다리며 멈추고, 코어가 멈춰 있어 앞 AGV의 복귀 완료도 오지 않는다.)
		int32 Taker = *Free;
		for (int32 Index : IdleOrder)
		{
			if (Index == *Free)
			{
				break;
			}
			FAgv& Front = AgvStates[Index];
			const TArray<FCELLOSimEvent>* Left = CoreQueues.Find(Front.Core);
			const bool bAwaitsReturnEnd = !Left || Left->IsEmpty() || (*Left)[0].Kind == TEXT("agv.returnEnd");
			if (Front.Job == EJob::Queue && !Front.Core.IsEmpty() && bAwaitsReturnEnd)
			{
				FAgv& Back = AgvStates[*Free];
				Back.Core = Front.Core;
				Back.bReturnDue = Front.bReturnDue;
				CoreToScreen.Add(Back.Core, *Free);
				Front.Core.Reset();
				Front.bReturnDue = false;
				Taker = Index;
				break;
			}
		}
		AgvStates[Taker].Core = PendingRelease[0];
		CoreToScreen.Add(PendingRelease[0], Taker);
		PendingRelease.RemoveAt(0);
	}
}

void ACELLOFactoryRun::CheckLoop()
{
	if (!bLoopPlan || !Core->IsSettled() || NextEvent < Core->GetEvents().Num() || LiftStep != 0 || DropOwner != INDEX_NONE)
	{
		return;
	}
	for (const TPair<FString, TArray<FCELLOSimEvent>>& Queue : CoreQueues)
	{
		if (!Queue.Value.IsEmpty())
		{
			return;
		}
	}
	if (AgvStates.ContainsByPredicate([](const FAgv& Agv) { return Agv.Job != EJob::Queue; }))
	{
		return;
	}
	// 한 바퀴 결과 요약(전략 비교용): 실제로 실행된 사건 기준
	int32 Setups = 0;
	double SetupSec = 0.0, LastDone = 0.0;
	for (const FCELLOSimEvent& Event : Core->GetEvents())
	{
		if (Event.Kind == TEXT("vehicle.setup"))
		{
			++Setups;
			SetupSec += Event.DurationSec;
		}
		else if (Event.Kind == TEXT("vehicle.completed"))
		{
			LastDone = FMath::Max(LastDone, Event.Time);
		}
	}
	UE_LOG(LogCELLOFactory, Log, TEXT("실행 결과: 전략 %s, 마지막 완료 %.0f초(코어 시각), 셋업 %d회 %.0f분, 사건 %d개(지문 %08X), 화면 시각 %.2f초"),
		CoreInput.bHasStrategy ? *CoreInput.Strategy.StrategyId : TEXT("없음"), LastDone, Setups, SetupSec / 60.0,
		Core->GetEvents().Num(), EventFingerprint(Core->GetEvents()), Now);
	// 되풀이하는 계획은 한 바퀴만 빨리 감는다.
	SetFastForward(false);
	// 시험용: 한 바퀴의 사건을 파일로 남기고 끝낸다.
	FString EventFile;
	if (FParse::Value(FCommandLine::Get(), TEXT("CELLOEventFile="), EventFile))
	{
		FString Text = TEXT("time,kind,vehicle,agv,cell,duration,from,to,rule\n");
		for (const FCELLOSimEvent& Event : Core->GetEvents())
		{
			Text += FString::Printf(TEXT("%.0f,%s,%s,%s,%s,%.2f,%s,%s,%s\n"), Event.Time, *Event.Kind, *Event.VehicleId, *Event.AgvId, *Event.CellId, Event.DurationSec,
				*Event.From, *Event.To, *Event.Rule);
		}
		FFileHelper::SaveStringToFile(Text, *FPaths::Combine(FPaths::ProjectSavedDir(), EventFile));
		FPlatformMisc::RequestExit(false);
		SetActorTickEnabled(false);
		return;
	}
	UE_LOG(LogCELLOFactory, Log, TEXT("%.0f초: 계획을 처음부터 다시 돌립니다"), Now);
	RestartCore();
}

// ---- AGV: 코어 사건 따르기 ----

int32 ACELLOFactoryRun::FindAgvWithCar(const FString& VehicleId) const
{
	return AgvStates.IndexOfByPredicate([&VehicleId](const FAgv& Agv) { return Agv.bLoaded && Agv.Car.Id == VehicleId; });
}

bool ACELLOFactoryRun::IsFirstIn(int32 CellIndex, const FString& VehicleId) const
{
	// 코어가 이미 다음 차를 골랐으면(셋업·작업 시작 사건이 와 있으면) 그 차가 다음이다. 전략은 도착 순서대로 고르지 않는다.
	const FAgv* Picked = nullptr;
	double PickedTime = TNumericLimits<double>::Max();
	for (const FAgv& Agv : AgvStates)
	{
		const TArray<FCELLOSimEvent>* Queue = Agv.Cell == CellIndex && (Agv.Job == EJob::Slot || Agv.Job == EJob::Drive) ? CoreQueues.Find(Agv.Core) : nullptr;
		if (Queue && !Queue->IsEmpty() && ((*Queue)[0].Kind == TEXT("vehicle.setup") || (*Queue)[0].Kind == TEXT("vehicle.cellIn"))
			&& (*Queue)[0].CellId == Cells[CellIndex].Id && (*Queue)[0].Time < PickedTime)
		{
			Picked = &Agv;
			PickedTime = (*Queue)[0].Time;
		}
	}
	if (Picked)
	{
		return Picked->Car.Id == VehicleId;
	}
	// Incoming은 코어가 보낸(투입) 순서로 쌓이므로, 도착 시각이 같으면 앞에 있는 차가 먼저다.
	// 주문서 번호로 정하면 안 된다. 전략이 뒤 번호부터 투입하면 줄 맨 뒤 차가 W2를 차지해 통로가 막힌다.
	const FIncoming* First = nullptr;
	for (const FIncoming& Incoming : Cells[CellIndex].Incoming)
	{
		if (!First || Incoming.ArriveAt < First->ArriveAt)
		{
			First = &Incoming;
		}
	}
	return First && First->VehicleId == VehicleId;
}

double ACELLOFactoryRun::WorkSecondsFor(const FPlanCar& Car, int32 CellIndex) const
{
	const FPlanStep* Step = Car.Route.FindByPredicate([CellIndex](const FPlanStep& Item) { return Item.Cell == CellIndex; });
	if (!Step && CoreInput.Cells.IsValidIndex(CellIndex))
	{
		// 미리 계산한 것과 다른 셀로 갔다. 같은 공정의 다른 셀 값을 쓴다.
		const FString& Type = CoreInput.Cells[CellIndex].Type;
		Step = Car.Route.FindByPredicate([this, &Type](const FPlanStep& Item) { return CoreInput.Cells.IsValidIndex(Item.Cell) && CoreInput.Cells[Item.Cell].Type == Type; });
	}
	return Step ? Step->WorkSeconds : 1.0;
}

void ACELLOFactoryRun::UpdateAgv(int32 AgvIndex)
{
	FAgv& Agv = AgvStates[AgvIndex];
	FPose Cur = Agv.Pose;
	switch (Agv.Job)
	{
	case EJob::Drive:
		if (Agv.bMoving || Agv.Path.IsEmpty())
		{
			Agv.StoppedAt = Now;
		}
		else if (CoreInput.bExternalCompletion && !Agv.bArrivalSent && Now >= Agv.Deadline && Now - Agv.StoppedAt > 5.0)
		{
			// 앞 AGV에 막혀 셀 앞 줄 끝에 서 있다. 여기까지를 도착으로 알린다.
			// (알리지 않으면 코어 시간이 멈춰 앞 차가 셀에서 못 나오고, 그러면 이 차도 영영 못 간다.)
			Agv.bArrivalSent = true;
			Agv.bArrivalDue = true;
		}
		if (Agv.Path.IsEmpty())
		{
			// 대기 칸으로 갈라지는 지점에 닿았다. 코어에 실제 도착 시각을 알린다.
			if (CoreInput.bExternalCompletion && !Agv.bArrivalSent)
			{
				Agv.bArrivalSent = true;
				Agv.bArrivalDue = true;
			}
			ChooseSlot(AgvIndex);
		}
		break;
	case EJob::LiftGate:
		if (Agv.Path.IsEmpty() && LiftOwner == INDEX_NONE && LiftStep == 0)
		{
			// 리프트 받침이 AGV 모서리 홈에 맞게 동쪽을 보고 들어간다.
			AddTurn(Cur, 0.0, Agv.Path);
			AddPath(Cur, { LiftPos }, EYaw::Hold, 0.0, Agv.Path);
			LiftOwner = AgvIndex;
			Agv.Job = EJob::Lift;
			SetLight(AgvIndex, 0);
		}
		break;
	case EJob::Lift:
		if (Agv.Path.IsEmpty() && LiftStep == 3)
		{
			// 들린 차 밑으로 동쪽으로 빠져나가 복귀로로 간다.
			AddPath(Cur, { FVector2D(LiftExitX, LiftPos.Y), FVector2D(LiftExitX, ReturnY), QueueLine.Last() }, EYaw::Face, 0.0, Agv.Path);
			LiftStep = 4;
			Agv.Job = EJob::Exit;
			SetLight(AgvIndex, 0);
		}
		break;
	case EJob::Exit:
		if (Agv.Path.IsEmpty())
		{
			Agv.Job = EJob::Queue;
			Agv.QueueDist = QueueLength;
			IdleOrder.Add(AgvIndex);
			Agv.bReturnDue = true;
		}
		break;
	default:
		break;
	}
	// 코어가 받을 때까지 도착을 다시 알린다.
	if (Agv.bArrivalDue && Core->ConfirmArrival(Agv.Car.Id, Now - CoreOffset))
	{
		Agv.bArrivalDue = false;
		UE_LOG(LogCELLOFactory, Verbose, TEXT("%.0f초: %s 도착 알림(%s, 길 %d)"), Now, *Agv.Car.Id, *Cells[Agv.Cell].Id, Agv.Path.Num());
	}
	if (Agv.bWorkDue && Core->ConfirmWorkDone(Agv.Car.Id, Now - CoreOffset))
	{
		Agv.bWorkDue = false;
	}
	// 복귀 줄에 섰다. 코어에 실제 복귀 시각을 알린다.
	if (Agv.bReturnDue && (!CoreInput.bExternalCompletion || Agv.Core.IsEmpty() || Core->ConfirmReturn(Agv.Core, Now - CoreOffset)))
	{
		Agv.bReturnDue = false;
	}

	TArray<FCELLOSimEvent>* Queue = Agv.Core.IsEmpty() ? nullptr : CoreQueues.Find(Agv.Core);
	while (Queue && !Queue->IsEmpty())
	{
		if (!HandleEvent(AgvIndex, (*Queue)[0]))
		{
			Lag = FMath::Max(Lag, Now - ((*Queue)[0].Time + CoreOffset));
			// 흐름이 막혔는지 알아보기 쉽게, 오래 못 넘어간 사건은 한 번 기록한다.
			if (!Agv.bWarned && Now - ((*Queue)[0].Time + CoreOffset) > 600.0)
			{
				Agv.bWarned = true;
				UE_LOG(LogCELLOFactory, Warning, TEXT("AGV %d(%s, %s)가 사건 %s(%s)를 %.0f초째 기다립니다. 일 %d, 셀 %d, 칸 %d"),
					AgvIndex + 1, *Agv.Core, *Agv.Car.Id, *(*Queue)[0].Kind, *(*Queue)[0].CellId, Now - ((*Queue)[0].Time + CoreOffset),
					static_cast<int32>(Agv.Job), Agv.Cell, Agv.Slot);
			}
			break;
		}
		Agv.bWarned = false;
		Queue->RemoveAt(0);
		if (Agv.Core.IsEmpty())
		{
			break;
		}
	}

	// 코어 도착 시각에 맞춰 속도를 정한다. 늦었으면 CatchUp배까지 빨리 간다.
	const double Left = Agv.Deadline - Now;
	// 완료를 코어에 알릴 때는 따라잡지 않는다. 늦은 만큼 코어가 뒤 결정을 늦춘다.
	const double Wanted = Agv.Deadline < 0.0 || CoreInput.bExternalCompletion ? AgvSpeed : Left > 1.0 ? PathLength(Agv) / Left : AgvSpeed * CatchUp;
	Agv.MaxSpeed = FMath::Clamp(Wanted, static_cast<double>(AgvSpeed), AgvSpeed * CatchUp);
}

bool ACELLOFactoryRun::HandleEvent(int32 AgvIndex, const FCELLOSimEvent& Event)
{
	FAgv& Agv = AgvStates[AgvIndex];
	const double At = Event.Time + CoreOffset;
	const FString& Kind = Event.Kind;
	const bool bCellDone = Agv.Job == EJob::Cell && (Cells[Agv.Cell].Phase == ECellPhase::Done || Cells[Agv.Cell].Phase == ECellPhase::Blocked);
	FPose Cur = Agv.Pose;

	if (Kind == TEXT("vehicle.released"))
	{
		if (Agv.Job == EJob::Load)
		{
			// 행거가 다시 올라가면 끝
			if (!Agv.bLoaded || DropHanger != INDEX_NONE)
			{
				return false;
			}
			DropOwner = INDEX_NONE;
			return true;
		}
		// 줄 맨 앞(입고 지점)에서 투입 시각보다 조금 일찍 하강을 시작한다.
		if (Agv.Job != EJob::Queue || IdleOrder.IsEmpty() || IdleOrder[0] != AgvIndex || !Agv.Path.IsEmpty() || Agv.QueueDist > 1.0
			|| Now < At - DropLead || !StartDrop(AgvIndex, Event.VehicleId))
		{
			return false;
		}
		Agv.Job = EJob::Load;
		return false;
	}
	if (Kind == TEXT("agv.depart"))
	{
		if ((Agv.Job != EJob::Load && !bCellDone) || Now < At)
		{
			return false;
		}
		const int32* CellIndex = CellIndexById.Find(Event.CellId);
		if (!CellIndex)
		{
			UE_LOG(LogCELLOFactory, Error, TEXT("모르는 셀 %s"), *Event.CellId);
			return true;
		}
		if (Agv.Job == EJob::Cell)
		{
			LeaveCell(AgvIndex);
		}
		IdleOrder.Remove(AgvIndex);
		Agv.Cell = *CellIndex;
		Agv.Slot = INDEX_NONE;
		Agv.SetupSeconds = 0.0;
		Agv.bArrivalSent = false;
		Agv.bArrivalDue = false;
		Agv.WorkSeconds = WorkSecondsFor(Agv.Car, *CellIndex);
		Agv.WorkExtra = 0.0;

		// 코어 경로를 따라가다 대기 칸으로 들어갈 수 있는 첫 지점에서 멈추고 칸을 고른다.
		TArray<FString> Nodes;
		Event.Route.ParseIntoArray(Nodes, TEXT(">"));
		int32 Stop = Nodes.IndexOfByPredicate([this, &Event](const FString& Node) { return NodeCell.FindRef(Node) == Event.CellId; });
		if (Stop <= 0)
		{
			Stop = FMath::Max(0, Nodes.Num() - 3);
			UE_LOG(LogCELLOFactory, Warning, TEXT("%s 경로에 %s 대기 칸으로 들어가는 지점이 없습니다: %s"), *Event.VehicleId, *Event.CellId, *Event.Route);
		}
		TArray<FVector2D> Line;
		RoutePoints(Nodes, 1, Stop, Line);
		AddPath(Cur, Line, EYaw::Auto, 0.0, Agv.Path);
		Agv.Decision = Nodes.IsValidIndex(Stop) ? Nodes[Stop] : FString();
		Agv.Deadline = At + TravelSeconds(Event.Distance);
		Agv.Job = EJob::Drive;
		SetLight(AgvIndex, 0);
		return true;
	}
	if (Kind == TEXT("vehicle.setup") || Kind == TEXT("vehicle.cellIn"))
	{
		// 작업 시간은 코어가 작업 시작 사건에 실어 준다. 전략이 어느 셀을 골라도 값이 있다.
		if (Kind == TEXT("vehicle.cellIn") && Event.DurationSec > 0.0 && (Agv.Job == EJob::Cell || (Agv.Job == EJob::Slot && Agv.Slot == 1)))
		{
			Agv.WorkSeconds = Event.DurationSec;
		}
		if (Agv.Job == EJob::Cell)
		{
			return true;
		}
		// W2에서 셀이 빌 때까지 기다렸다가 들어간다.
		if (Agv.Job != EJob::Slot || Agv.Slot != 1 || !Agv.Path.IsEmpty() || Now < At || Cells[Agv.Cell].Current != INDEX_NONE)
		{
			return false;
		}
		Agv.SetupSeconds = Kind == TEXT("vehicle.setup") ? Event.DurationSec : 0.0;
		EnterCell(AgvIndex);
		return true;
	}
	if (Kind == TEXT("vehicle.cellOut") || Kind == TEXT("vehicle.completed"))
	{
		return bCellDone;
	}
	if (Kind == TEXT("agv.returnStart"))
	{
		if (!bCellDone || Now < At)
		{
			return false;
		}
		LeaveCell(AgvIndex);
		Agv.Cell = INDEX_NONE;
		TArray<FString> Nodes;
		Event.Route.ParseIntoArray(Nodes, TEXT(">"));
		const int32 Outbound = Nodes.IndexOfByKey(OutboundId);
		TArray<FVector2D> Line;
		RoutePoints(Nodes, 1, Outbound > 0 ? Outbound - 1 : Nodes.Num() - 1, Line);
		AddPath(Cur, Line, EYaw::Auto, 0.0, Agv.Path);
		Agv.Deadline = -1.0;
		Agv.Job = EJob::LiftGate;
		SetLight(AgvIndex, 0);
		return true;
	}
	if (Kind == TEXT("agv.returnEnd"))
	{
		if (Agv.Job != EJob::Queue)
		{
			return false;
		}
		CoreToScreen.Remove(Agv.Core);
		Agv.Core.Reset();
		return true;
	}
	// cellSelected, arrive, queueIn, blockStart/End: 화면에서 따로 할 일이 없다.
	return true;
}

void ACELLOFactoryRun::RoutePoints(const TArray<FString>& Nodes, int32 First, int32 Last, TArray<FVector2D>& Out) const
{
	for (int32 Index = First; Index <= Last && Nodes.IsValidIndex(Index); ++Index)
	{
		if (const FVector2D* Point = Points.Find(Nodes[Index]))
		{
			Out.Add(*Point);
		}
	}
}

void ACELLOFactoryRun::ChooseSlot(int32 AgvIndex)
{
	// 코어가 다음에 넣을 차만 W2에 선다. 나머지는 W1, W3. 칸이 다 차 있으면 갈림 지점에서 기다린다.
	FAgv& Agv = AgvStates[AgvIndex];
	FCell& Cell = Cells[Agv.Cell];
	int32 Slot = INDEX_NONE;
	if (IsFirstIn(Agv.Cell, Agv.Car.Id) && Cell.Slots[1] == INDEX_NONE)
	{
		Slot = 1;
	}
	else
	{
		Slot = Cell.Slots[0] == INDEX_NONE ? 0 : Cell.Slots[2] == INDEX_NONE ? 2 : INDEX_NONE;
	}
	if (Slot == INDEX_NONE)
	{
		return;
	}

	Cell.Slots[Slot] = AgvIndex;
	Agv.Slot = Slot;
	Agv.Job = EJob::Slot;
	// 통로를 따라 그 칸 바로 앞까지 간 다음, 칸 쪽으로 돌고 나서 앞으로 들어간다.
	// (옆 칸을 거쳐 옆걸음으로 들어가거나, 칸 안에서 도는 일이 없게 한다.)
	FPose Cur = Agv.Pose;
	const FVector2D Wait = Cell.Wait[Slot];
	// 세 칸 모두 W2와 같은 방향(셀 정면)으로 선다. 옆 칸에서 셀을 비스듬히 보면 W2로 들어오는 차와 닿는다.
	const FVector2D ToCell = (Cell.Pos - Cell.Wait[1]).GetSafeNormal();
	const FVector2D Front = Cur.Pos + ToCell.GetRotated(90.0) * FVector2D::DotProduct(Wait - Cur.Pos, ToCell.GetRotated(90.0));
	AddPath(Cur, { Front }, EYaw::Face, 0.0, Agv.Path);
	const double SlotYaw = FMath::RadiansToDegrees(FMath::Atan2(ToCell.Y, ToCell.X));
	AddTurn(Cur, SlotYaw, Agv.Path);
	AddPath(Cur, { Wait }, EYaw::Hold, SlotYaw, Agv.Path);
}

void ACELLOFactoryRun::UpdateSlots()
{
	// W2가 비면, 코어가 다음에 넣을 차가 W1·W3에 서 있을 때 W2로 당긴다.
	for (int32 CellIndex = 0; CellIndex < Cells.Num(); ++CellIndex)
	{
		FCell& Cell = Cells[CellIndex];
		if (Cell.Slots[1] != INDEX_NONE)
		{
			// W2에 선 차가 다음 차가 아니고, 다음 차가 옆 칸에 있으면 자리를 바꾼다.
			// W2 차는 통로로 물러났다가 옆 칸(비어 있으면 그 칸, 없으면 다음 차가 있던 칸)으로 들어간다.
			const int32 Holder = Cell.Slots[1];
			if (!AgvStates[Holder].Path.IsEmpty() || IsFirstIn(CellIndex, AgvStates[Holder].Car.Id))
			{
				continue;
			}
			for (int32 Side = 0; Side < 3; Side += 2)
			{
				const int32 NextAgv = Cell.Slots[Side];
				if (NextAgv == INDEX_NONE || !AgvStates[NextAgv].Path.IsEmpty() || !IsFirstIn(CellIndex, AgvStates[NextAgv].Car.Id))
				{
					continue;
				}
				const int32 To = Cell.Slots[2 - Side] == INDEX_NONE ? 2 - Side : Side;
				const FVector2D Back = (Cell.Wait[1] - Cell.Pos).GetSafeNormal() * SlotDepth;
				FAgv& Out = AgvStates[Holder];
				FPose Cur = Out.Pose;
				AddPath(Cur, { Cell.Wait[1] + Back, Cell.Wait[To] + Back, Cell.Wait[To] }, EYaw::Hold, 0.0, Out.Path);
				FAgv& In = AgvStates[NextAgv];
				Cur = In.Pose;
				AddPath(Cur, { Cell.Wait[1] }, EYaw::Hold, 0.0, In.Path);
				Cell.Slots[Side] = INDEX_NONE;
				Cell.Slots[To] = Holder;
				Cell.Slots[1] = NextAgv;
				Out.Slot = To;
				In.Slot = 1;
				SetLight(Holder, 0);
				SetLight(NextAgv, 0);
				break;
			}
			continue;
		}
		for (int32 Side = 0; Side < 3; Side += 2)
		{
			const int32 AgvIndex = Cell.Slots[Side];
			if (AgvIndex == INDEX_NONE || !AgvStates[AgvIndex].Path.IsEmpty() || !IsFirstIn(CellIndex, AgvStates[AgvIndex].Car.Id))
			{
				continue;
			}
			FAgv& Agv = AgvStates[AgvIndex];
			FPose Cur = Agv.Pose;
			AddPath(Cur, { Cell.Wait[1] }, EYaw::Hold, 0.0, Agv.Path);
			Cell.Slots[Side] = INDEX_NONE;
			Cell.Slots[1] = AgvIndex;
			Agv.Slot = 1;
			SetLight(AgvIndex, 0);
			break;
		}
	}
}

void ACELLOFactoryRun::EnterCell(int32 AgvIndex)
{
	FAgv& Agv = AgvStates[AgvIndex];
	FCell& Cell = Cells[Agv.Cell];
	Cell.Slots[1] = INDEX_NONE;
	Cell.Current = AgvIndex;
	Cell.Phase = ECellPhase::Empty;
	Cell.Incoming.RemoveAll([&Agv](const FIncoming& Incoming) { return Incoming.VehicleId == Agv.Car.Id; });
	Agv.Slot = INDEX_NONE;
	Agv.Job = EJob::Cell;
	Agv.Deadline = -1.0;
	FPose Cur = Agv.Pose;
	AddPath(Cur, { Cell.Pos }, EYaw::Hold, 0.0, Agv.Path);
	SetLight(AgvIndex, 0);
	// 들어오는 동안 이 차에 맞는 부품을 선반에 채운다.
	AActor* Work = CellWorks[Agv.Cell];
	SetObjectValue(Work, TEXT("AGV"), Agvs[AgvIndex]);
	SetValue(Work, TEXT("Elapsed"), 0.0);
	SetValue(Work, TEXT("bReady"), 0.0);
}

void ACELLOFactoryRun::LeaveCell(int32 AgvIndex)
{
	FCell& Cell = Cells[AgvStates[AgvIndex].Cell];
	Cell.Current = INDEX_NONE;
	Cell.Phase = ECellPhase::Empty;
}

bool ACELLOFactoryRun::StartDrop(int32 AgvIndex, const FString& VehicleId)
{
	if (DropOwner != INDEX_NONE || DropHanger != INDEX_NONE)
	{
		return false;
	}
	for (int32 Index = 0; Index < Hangers.Num(); ++Index)
	{
		FHanger& Hanger = Hangers[Index];
		if (!HangerCars[Index] || !FMath::IsNearlyEqual(Hanger.Dist, RailDropDist, 0.5))
		{
			continue;
		}
		// 행거의 차가 코어가 투입한 차와 다르면 바꿔 단다(투입 순서가 계획 순서와 다를 때).
		if (Hanger.Car.Id != VehicleId)
		{
			const int32* CarIndex = CarIndexById.Find(VehicleId);
			if (!CarIndex)
			{
				return false;
			}
			HangerCars[Index]->Destroy();
			Hanger.Car = Plan[*CarIndex];
			HangerCars[Index] = SpawnCar(Hanger.Car, 0, RailTransform(Hanger.Dist));
		}
		DropOwner = AgvIndex;
		DropHanger = Index;
		DropTime = Now;
		bDropLanded = false;
		PreparePosts(AgvIndex, Hanger.Car);
		return true;
	}
	return false;
}

// ---- AGV: 빈 AGV 줄 ----

ACELLOFactoryRun::FPose ACELLOFactoryRun::QueuePose(double Dist) const
{
	// 줄은 입고 지점을 바라본다.
	for (int32 Index = 1; Index < QueueLine.Num(); ++Index)
	{
		const FVector2D Delta = QueueLine[Index] - QueueLine[Index - 1];
		const double Length = Delta.Size();
		if (Dist <= Length || Index == QueueLine.Num() - 1)
		{
			const FVector2D Dir = Delta / Length;
			return { QueueLine[Index - 1] + Dir * FMath::Min(Dist, Length), FMath::RadiansToDegrees(FMath::Atan2(-Dir.Y, -Dir.X)) };
		}
		Dist -= Length;
	}
	return {};
}

void ACELLOFactoryRun::QueuePath(int32 AgvIndex, double To)
{
	FAgv& Agv = AgvStates[AgvIndex];
	TArray<FVector2D> Line;
	double Corner = QueueLength;
	for (int32 Index = QueueLine.Num() - 2; Index >= 1; --Index)
	{
		Corner -= FVector2D::Distance(QueueLine[Index], QueueLine[Index + 1]);
		if (Corner < Agv.QueueDist - 1.0 && Corner > To + 1.0)
		{
			Line.Add(QueueLine[Index]);
		}
	}
	const FPose End = QueuePose(To);
	Line.Add(End.Pos);
	FPose Cur = Agv.Pose;
	AddPath(Cur, Line, EYaw::Face, 0.0, Agv.Path);
	AddTurn(Cur, End.Yaw, Agv.Path);
	Agv.QueueDist = To;
}

void ACELLOFactoryRun::UpdateQueue()
{
	for (int32 Place = 0; Place < IdleOrder.Num(); ++Place)
	{
		const int32 AgvIndex = IdleOrder[Place];
		FAgv& Agv = AgvStates[AgvIndex];
		if (Agv.Job == EJob::Queue && Agv.Path.IsEmpty() && Agv.QueueDist > QueueGap * Place + 1.0)
		{
			QueuePath(AgvIndex, QueueGap * Place);
			SetLight(AgvIndex, 0);
		}
	}
}

// ---- AGV: 이동 ----

void ACELLOFactoryRun::AddTurn(FPose& Cur, double Yaw, TArray<FPose>& Out)
{
	if (FMath::Abs(FMath::FindDeltaAngleDegrees(Cur.Yaw, Yaw)) > 0.1)
	{
		Cur.Yaw = Yaw;
		Out.Add(Cur);
	}
}

void ACELLOFactoryRun::AddPath(FPose& Cur, const TArray<FVector2D>& Line, EYaw Mode, double HoldYaw, TArray<FPose>& Out)
{
	// 한 방향으로 이어진 구간은 하나로 합친다.
	TArray<FVector2D> Corners = { Cur.Pos };
	for (const FVector2D& Point : Line)
	{
		if (FVector2D::Distance(Corners.Last(), Point) < 1.0)
		{
			continue;
		}
		if (Corners.Num() >= 2)
		{
			const FVector2D A = (Corners.Last() - Corners.Last(1)).GetSafeNormal();
			const FVector2D B = (Point - Corners.Last()).GetSafeNormal();
			if (FVector2D::DotProduct(A, B) > 0.999)
			{
				Corners.Last() = Point;
				continue;
			}
		}
		Corners.Add(Point);
	}
	for (int32 Index = 1; Index < Corners.Num(); ++Index)
	{
		const FVector2D Delta = Corners[Index] - Corners[Index - 1];
		const double Heading = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
		const double Yaw = Mode == EYaw::Hold ? HoldYaw : Mode == EYaw::Face || Delta.Size() > SidestepMax ? Heading : Cur.Yaw;
		AddTurn(Cur, Yaw, Out);
		Cur.Pos = Corners[Index];
		Out.Add(Cur);
	}
}

double ACELLOFactoryRun::PathLength(const FAgv& Agv)
{
	double Length = 0.0;
	FVector2D From = Agv.Pose.Pos;
	for (const FPose& To : Agv.Path)
	{
		Length += FVector2D::Distance(From, To.Pos);
		From = To.Pos;
	}
	return Length;
}

bool ACELLOFactoryRun::IsBlocked(int32 AgvIndex, const FVector2D& Dir, double Ahead, int32* Blocker) const
{
	// 조금 앞으로 간 자리에서 다른 AGV와 몸이 닿으면 멈춘다. 뒤나 옆에 있는 AGV는 보지 않는다.
	auto Ends = [](const FVector2D& Pos, double Yaw, FVector& A, FVector& B)
	{
		const double Rad = FMath::DegreesToRadians(Yaw);
		const FVector Offset(FMath::Cos(Rad) * HalfCore, FMath::Sin(Rad) * HalfCore, 0.0);
		A = FVector(Pos, 0.0) - Offset;
		B = FVector(Pos, 0.0) + Offset;
	};
	const FAgv& Me = AgvStates[AgvIndex];
	FVector C, D;
	// 서려는 자리 너머는 보지 않는다. 옆 칸에 선 차 때문에 제 칸 바로 앞에서 멈추는 일이 없게 한다.
	Ends(Me.Pose.Pos + Dir * FMath::Min(Ahead, LookAhead), Me.Pose.Yaw, C, D);
	for (int32 Other = 0; Other < AgvStates.Num(); ++Other)
	{
		const FAgv& Them = AgvStates[Other];
		const FVector2D Delta = Them.Pose.Pos - Me.Pose.Pos;
		if (Other == AgvIndex || Other == Me.PassThrough || Delta.SizeSquared() > FMath::Square(Clearance + 2.0 * HalfCore + LookAhead) || FVector2D::DotProduct(Delta, Dir) <= 0.0)
		{
			continue;
		}
		FVector A, B, P, Q;
		Ends(Them.Pose.Pos, Them.Pose.Yaw, A, B);
		FMath::SegmentDistToSegmentSafe(A, B, C, D, P, Q);
		if (FVector::DistSquared(P, Q) >= FMath::Square(Clearance))
		{
			continue;
		}
		// 마주 오는 둘은 번호가 작은 쪽이 먼저 간다.
		if (Them.bMoving && FVector2D::DotProduct(Them.MoveDir, Delta) < 0.0 && AgvIndex < Other)
		{
			continue;
		}
		// 서로를 앞차로 보고 둘 다 선 경우(같은 갈림 지점으로 다른 쪽에서 다가올 때)에는
		// 나아가도 상대와 더 가까워지지 않는 쪽이 먼저 간다.
		if (Them.BlockedBy == AgvIndex && !Them.bMoving)
		{
			const double After = FVector::Dist(P, Q);
			FVector E, F;
			Ends(Me.Pose.Pos, Me.Pose.Yaw, E, F);
			FMath::SegmentDistToSegmentSafe(A, B, E, F, P, Q);
			if (After >= FVector::Dist(P, Q) - 1.0)
			{
				continue;
			}
			// 둘 다 가까워지는 방향이면 번호가 작은 쪽이 조금씩 나아간다. 이때만 간격 기준을 조금 줄인다
			// (통로와 셀 출구가 만나는 자리에서 기준보다 몇 cm 모자라 둘 다 영영 서는 일이 있다).
			Ends(Me.Pose.Pos + Dir * FMath::Min(Ahead, 10.0), Me.Pose.Yaw, E, F);
			FMath::SegmentDistToSegmentSafe(A, B, E, F, P, Q);
			if (AgvIndex < Other && FVector::DistSquared(P, Q) >= FMath::Square(Clearance - DeadlockSlack))
			{
				continue;
			}
		}
		if (Blocker)
		{
			*Blocker = Other;
		}
		return true;
	}
	return false;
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

void ACELLOFactoryRun::MoveAgv(int32 AgvIndex, double Dt)
{
	FAgv& Agv = AgvStates[AgvIndex];
	Agv.bMoving = false;
	Agv.BlockedBy = INDEX_NONE;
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
		if (Length < 0.01)
		{
			Agv.Path.RemoveAt(0);
			continue;
		}
		const FVector2D Dir = (To.Pos - Agv.Pose.Pos) / Length;
		// 이 지점에서 서거나 꺾으면 그 너머는 보지 않는다. (꺾을 지점이 코앞인데 직진 방향 너머 대기 칸에 선 차를
		// 앞차로 보고, 그 차가 셀에 들어갈 때까지 통로에 서 있던 일이 있었다.)
		const bool bStopsHere = Agv.Path.Num() == 1 || FMath::Abs(FMath::FindDeltaAngleDegrees(To.Yaw, Agv.Path[1].Yaw)) >= 0.1
			|| FVector2D::DotProduct((Agv.Path[1].Pos - To.Pos).GetSafeNormal(), Dir) < 0.99;
		if (IsBlocked(AgvIndex, Dir, bStopsHere ? Length : LookAhead, &Agv.BlockedBy))
		{
			// 꺾을 지점 맞은편 대기 칸에 차가 서 있으면, 끝까지 가서 돌 때 차 간격이 몇십 cm 모자라 통로에 들어서지 못하고
			// 그 차가 셀에 들어갈 때까지 서 있게 된다. 이때는 꺾는 지점을 조금 앞당겨 거기서 돌아 나간다.
			const double Short = Length - TurnShort;
			int32 Still = INDEX_NONE;
			if (bStopsHere && Short > 0.0 && Short <= LookAhead && AgvStates.IsValidIndex(Agv.BlockedBy)
				&& AgvStates[Agv.BlockedBy].Job == EJob::Slot && !AgvStates[Agv.BlockedBy].bMoving && !IsBlocked(AgvIndex, Dir, Short, &Still))
			{
				// 같은 자리에서 방향만 바꾸는 다음 지점도 함께 옮긴다.
				if (Agv.Path.Num() > 1 && Agv.Path[1].Pos.Equals(To.Pos, 0.01))
				{
					Agv.Path[1].Pos = To.Pos - Dir * TurnShort;
				}
				Agv.Path[0].Pos = To.Pos - Dir * TurnShort;
				Agv.BlockedBy = INDEX_NONE;
				continue;
			}
			Agv.Speed = 0.0;
			break;
		}
		const double Limit = FMath::Min(Agv.MaxSpeed, FMath::Sqrt(2.0 * AgvAccel * RemainingToStop(Agv)) + 2.0);
		Agv.Speed = FMath::Min(Agv.Speed + AgvAccel * Step, Limit);
		Agv.MoveDir = Dir;
		Agv.bMoving = true;
		const double Move = Agv.Speed * Step;
		if (Move >= Length)
		{
			Agv.Pose.Pos = To.Pos;
			Agv.Path.RemoveAt(0);
		}
		else
		{
			Agv.Pose.Pos += Dir * Move;
		}
	}
	if (Agv.Path.IsEmpty())
	{
		Agv.Speed = 0.0;
	}
	// AGV는 대기 칸·입고 줄·셀 안에서만 기다려야 한다. 통로에서 오래 서면 한 번 남긴다.
	{
		const bool bInAisle = (Agv.Job == EJob::Drive || Agv.Job == EJob::Exit) && !Agv.bMoving && !Agv.Path.IsEmpty();
		if (!bInAisle)
		{
			if (Agv.bAisleLogged)
			{
				UE_LOG(LogCELLOFactory, Warning, TEXT("통로 정지 끝: AGV %d, %.0f초 동안 서 있었음"), AgvIndex + 1, Now - Agv.AisleSince);
			}
			Agv.AisleSince = Now;
			Agv.bAisleLogged = false;
		}
		else if (!Agv.bAisleLogged && Now - Agv.AisleSince > 60.0)
		{
			Agv.bAisleLogged = true;
			UE_LOG(LogCELLOFactory, Warning, TEXT("통로 정지: AGV %d(%s)가 (%.0f, %.0f)에서 60초째 서 있음. 가는 셀 %d, 다음 길 (%.0f, %.0f), 막는 AGV %d"),
				AgvIndex + 1, *Agv.Car.Id, Agv.Pose.Pos.X, Agv.Pose.Pos.Y, Agv.Cell, Agv.Path[0].Pos.X, Agv.Path[0].Pos.Y, Agv.BlockedBy + 1);
		}
	}

	// 서로 막고 오래 서 있으면 번호가 큰 쪽이 온 길로 조금 물러나 길을 터 준다.
	// 그래도 안 풀리면 번호가 작은 쪽이 상대를 무시하고 지나간다(영영 멈추는 것보다 낫다).
	if (AgvStates.IsValidIndex(Agv.PassThrough) && FVector2D::Distance(AgvStates[Agv.PassThrough].Pose.Pos, Agv.Pose.Pos) > Clearance + 2.0 * HalfCore + LookAhead)
	{
		Agv.PassThrough = INDEX_NONE;
	}
	const bool bMutual = !Agv.bMoving && AgvStates.IsValidIndex(Agv.BlockedBy) && AgvStates[Agv.BlockedBy].BlockedBy == AgvIndex && !Agv.Path.IsEmpty();
	if (!bMutual)
	{
		Agv.MutualSince = -1.0;
	}
	else if (Agv.MutualSince < 0.0)
	{
		Agv.MutualSince = Now;
	}
	else if (Now - Agv.MutualSince > DeadlockGhostAfter && AgvIndex < Agv.BlockedBy)
	{
		UE_LOG(LogCELLOFactory, Warning, TEXT("%.0f초: AGV %d와 %d가 서로 막고 풀리지 않아 AGV %d가 그대로 지나갑니다"), Now, AgvIndex + 1, Agv.BlockedBy + 1, AgvIndex + 1);
		Agv.PassThrough = Agv.BlockedBy;
		Agv.MutualSince = -1.0;
	}
	else if (Now - Agv.MutualSince > DeadlockBackAfter && AgvIndex > Agv.BlockedBy && !Agv.bBackedOff)
	{
		const FVector2D Delta = Agv.Path[0].Pos - Agv.Pose.Pos;
		if (Delta.Size() > 1.0 && FMath::Abs(FMath::FindDeltaAngleDegrees(Agv.Pose.Yaw, Agv.Path[0].Yaw)) < 0.1 && !IsBlocked(AgvIndex, -Delta.GetSafeNormal(), DeadlockBack))
		{
			Agv.Path.Insert(FPose{ Agv.Pose.Pos - Delta.GetSafeNormal() * DeadlockBack, Agv.Pose.Yaw }, 0);
			Agv.bBackedOff = true;
			UE_LOG(LogCELLOFactory, Log, TEXT("%.0f초: AGV %d와 %d가 서로 막아 AGV %d가 물러납니다"), Now, AgvIndex + 1, Agv.BlockedBy + 1, AgvIndex + 1);
		}
	}
	if (Agv.Path.IsEmpty())
	{
		Agv.bBackedOff = false;
	}
}

void ACELLOFactoryRun::PlaceAgv(int32 AgvIndex)
{
	const FPose& Pose = AgvStates[AgvIndex].Pose;
	Agvs[AgvIndex]->SetActorLocationAndRotation(FVector(Pose.Pos, Agvs[AgvIndex]->GetActorLocation().Z), FRotator(0.0, Pose.Yaw, 0.0));
}

void ACELLOFactoryRun::OnArrive(int32 AgvIndex)
{
	FAgv& Agv = AgvStates[AgvIndex];
	SetLight(AgvIndex, 2);
	if (Agv.Job == EJob::Cell)
	{
		Cells[Agv.Cell].Phase = ECellPhase::Settle;
		Cells[Agv.Cell].PhaseStart = Now;
	}
	else if (Agv.Job == EJob::Lift && LiftOwner == AgvIndex && LiftStep == 0)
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
		AActor* Work = CellWorks[Index];
		const bool bWasDown = Cell.bDown;
		Cell.bDown = Core->IsCellDown(Cell.Id);
		if (Cell.Current == INDEX_NONE)
		{
			continue;
		}
		const FAgv& Agv = AgvStates[Cell.Current];
		if (Cell.Phase == ECellPhase::Settle || Cell.Phase == ECellPhase::Setup || Cell.Phase == ECellPhase::Work)
		{
			if (Cell.bDown)
			{
				// 하던 일을 멈춘다. 시작 시각을 같이 미뤄 남은 시간을 그대로 둔다(코어도 같은 만큼 미룬다).
				Cell.PhaseStart += FixedStep;
				Cell.WorkStart += FixedStep;
				if (!bWasDown && Cell.Phase == ECellPhase::Work)
				{
					SetValue(Work, TEXT("bRunning"), 0.0);
				}
				continue;
			}
			if (bWasDown && Cell.Phase == ECellPhase::Work && !GetBoolValue(Work, TEXT("bDone")))
			{
				SetValue(Work, TEXT("bRunning"), 1.0);
			}
		}
		if (Cell.Phase >= ECellPhase::Done && GetBoolValue(Work, TEXT("bDone")) && GetBoolValue(Work, TEXT("bRunning")))
		{
			// 팔이 마지막 동작까지 마친 뒤에 세운다(작업 끝보다 한두 프레임 늦을 수 있다).
			SetValue(Work, TEXT("bRunning"), 0.0);
		}
		if (Cell.Phase == ECellPhase::Settle && Now - Cell.PhaseStart >= 1.0)
		{
			Cell.Phase = ECellPhase::Setup;
			Cell.PhaseStart = Now;
			if (Agv.SetupSeconds > 0.0)
			{
				SetLight(Cell.Current, 4);
			}
		}
		else if (Cell.Phase == ECellPhase::Setup && Now - Cell.PhaseStart >= Agv.SetupSeconds)
		{
			Cell.Phase = ECellPhase::Work;
			// 팔은 배속보다 덜 빨라진다(ArmRate). 동작 길이를 그만큼 줄여 짜고, 끝나는 시각은 작업 시간과 맞춘다.
			Cell.WorkStart = Now;
			Cell.WorkScale = TimeScale;
			SetValue(Work, TEXT("WorkSeconds"), FMath::Max((Agv.WorkSeconds + Agv.WorkExtra) * ArmRate() / TimeScale, 1.0));
			SetValue(Work, TEXT("SpeedScale"), ArmRate() / TimeScale);
			Call(Work, TEXT("StartWork"));
			SetLight(Cell.Current, 1);
		}
		else if (Cell.Phase == ECellPhase::Work && Cell.WorkScale != TimeScale && !GetBoolValue(Work, TEXT("bDone")))
		{
			// 작업 중에 배속이 바뀌면 남은 동작을 새 배속에 맞춰 다시 짠다. 진행 비율은 그대로 둔다.
			Cell.WorkScale = TimeScale;
			const double OldWork = FMath::Max(GetValue(Work, TEXT("WorkSeconds")), 1.0);
			const double Progress = FMath::Clamp(GetValue(Work, TEXT("Elapsed")) / OldWork, 0.0, 0.99);
			const double Left = FMath::Max(Cell.WorkStart + Agv.WorkSeconds + Agv.WorkExtra - Now, 1.0);
			const double NewWork = FMath::Max(Left * ArmRate() / TimeScale / (1.0 - Progress), 1.0);
			SetValue(Work, TEXT("WorkSeconds"), NewWork);
			SetValue(Work, TEXT("Elapsed"), Progress * NewWork);
			SetValue(Work, TEXT("SpeedScale"), ArmRate() / TimeScale);
			Call(Work, TEXT("BuildSegs"));
		}
		else if (Cell.Phase == ECellPhase::Work && Now - Cell.WorkStart >= Agv.WorkSeconds + Agv.WorkExtra)
		{
			// 작업의 끝은 팔 동작(bDone)이 아니라 작업 시간으로 정한다. 팔은 프레임마다 움직여 끝나는 때가 배속과 프레임에 따라 달라진다.
			if (Agv.WorkExtra > 0.0)
			{
				UE_LOG(LogCELLOFactory, Log, TEXT("작업 끝: %s %s 정해진 %.2f초 + 지연 %.2f초, 실제 %.2f초"), *Cell.Id, *Agv.Car.Id, Agv.WorkSeconds, Agv.WorkExtra, Now - Cell.WorkStart);
			}
			else
			{
				UE_LOG(LogCELLOFactory, Log, TEXT("작업 끝: %s %s 정해진 %.2f초, 실제 %.2f초"), *Cell.Id, *Agv.Car.Id, Agv.WorkSeconds, Now - Cell.WorkStart);
			}
			Cell.Phase = ECellPhase::Done;
			Cell.PhaseStart = Now;
			// 실제로 작업이 끝난 시각을 코어에 알린다(UpdateAgv에서 코어가 받을 때까지 보낸다).
			AgvStates[Cell.Current].bWorkDue = CoreInput.bExternalCompletion;
			// 상태등은 떠날 때까지 초록으로 둔다(막혀도 그대로). 빨강은 고장에만 쓴다.
		}
		else if (Cell.Phase == ECellPhase::Done && Now - Cell.PhaseStart >= BlockedAfter)
		{
			Cell.Phase = ECellPhase::Blocked;
		}
	}
}

void ACELLOFactoryRun::UpdateCellLights()
{
	// BP_StateLight의 번호: 1 초록, 2 파랑, 3 빨강(고장 전용), 4 노랑
	for (int32 Index = 0; Index < CellWorks.Num(); ++Index)
	{
		int32 Light = 2;
		if (Cells.IsValidIndex(Index) && Cells[Index].bDown)
		{
			Light = 3; // 비어 있어도, 작업 중이어도 고장이 먼저다
		}
		else if (Cells.IsValidIndex(Index) && Cells[Index].Current != INDEX_NONE)
		{
			const FCell& Cell = Cells[Index];
			if (Cell.Phase >= ECellPhase::Work)
			{
				Light = 1; // 작업, 완료, 막힘
			}
			else if (Cell.Phase == ECellPhase::Setup && AgvStates[Cell.Current].SetupSeconds > 0.0)
			{
				Light = 4;
			}
		}
		Call(CellWorks[Index], TEXT("ShowCell"), { Light });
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
	// 하강은 StartDrop이 시작한다.
	if (DropHanger == INDEX_NONE)
	{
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
	// 계획의 차를 다 내보냈으면 빈 행거는 레일 끝에 줄지어 서고, 다시 들어오지 않는다.
	const bool bNoMoreCars = NextCar >= Plan.Num() && !bLoopPlan;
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
		if (Hanger.Dist >= RailLength - 1.0 && !bNoMoreCars)
		{
			// 나간 행거는 줄 맨 뒤에서 새 차체를 달고 다시 들어온다.
			Hanger.Order = LastOrder + 1;
			Hanger.Dist = FMath::Min(0.0, LastDist - HangerPitch);
			StartHangerCar(Index);
		}
	}
}

void ACELLOFactoryRun::PlaceHangers()
{
	for (int32 Index = 0; Index < Hangers.Num(); ++Index)
	{
		const FHanger& Hanger = Hangers[Index];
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
	constexpr double LiftRest = OutFloorZ + PadThick + 2.0 - CarOnAgvZ;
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
		if (bUp)
		{
			Car->SetRelativeLocation(FVector(0.0, 0.0, CarOnAgvZ + LiftHeight));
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
			if (!bLoopPlan && Completed >= Plan.Num())
			{
				LastShipTime = Now;
			}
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
}

void ACELLOFactoryRun::PlaceLift()
{
	constexpr double PadThick = 2.0;
	if (LiftStep == 2 && LiftOwner != INDEX_NONE)
	{
		CarComponent(Agvs[LiftOwner])->SetRelativeLocation(FVector(0.0, 0.0, CarOnAgvZ + LiftHeight));
	}
	if (LiftCar && (LiftStep == 5 || LiftStep == 6))
	{
		LiftCar->SetActorLocation(FVector(LiftPos, CarOnAgvZ + LiftHeight));
	}
	if (LiftPads)
	{
		// 메시 원점은 바닥. 타이어 밑면은 차 원점보다 2 cm 낮다.
		LiftPads->SetWorldLocation(FVector(LiftPos, FMath::Max(OutFloorZ, CarOnAgvZ + LiftHeight - 2.0 - PadThick)));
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
		// 가속할 때 앞이 살짝 들린다.
		Car.Pitch = FMath::FInterpTo(Car.Pitch, Car.Speed > OldSpeed ? 0.5 : 0.0, Dt, 2.0);
		const bool bTurning = Car.Dist > Straight - 150.0 && Car.Dist < Straight + ArcLength - 150.0;
		Approach(Car.Steer, bTurning ? 20.0 : 0.0, 25.0 * Dt);
	}
}

void ACELLOFactoryRun::PlaceLeavingCars()
{
	constexpr double Straight = 1900.0;
	constexpr double Radius = 800.0;
	constexpr double ArcLength = Radius * UE_DOUBLE_HALF_PI;

	for (const FLeavingCar& Car : LeavingCars)
	{
		AActor* Actor = Car.Actor.Get();
		if (!Actor)
		{
			continue;
		}
		const double Yaw = FMath::Clamp(Car.Dist - Straight, 0.0, ArcLength) / Radius;
		const FVector2D Pos(LiftPos.X + FMath::Min(Car.Dist, Straight) + Radius * FMath::Sin(Yaw),
			LiftPos.Y + Radius * (1.0 - FMath::Cos(Yaw)) + FMath::Max(0.0, Car.Dist - Straight - ArcLength));
		// 받침(두께 2 cm)에서 구역 바닥판으로 내려서고, 판이 끝나면 바깥 도로 높이로 내려간다.
		const double Z = 2.0 + 2.0 * (1.0 - FMath::SmoothStep(20.0, 80.0, Car.Dist))
			+ OutFloorZ * (1.0 - FMath::SmoothStep(OutFloorEndX - 150.0, OutFloorEndX + 150.0, Pos.X));
		Actor->SetActorLocationAndRotation(FVector(Pos, Z), FRotator(Car.Pitch, FMath::RadiansToDegrees(Yaw), 0.0));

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
	const double RealSeconds = GetWorld()->DeltaRealTimeSeconds;
	if (!bShowPeople && !bPeopleHidden)
	{
		// 작업자와 스팟을 숨긴다. 움직임도 멈춰 보이지 않는 동안 계산하지 않게 한다.
		bPeopleHidden = true;
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			const FString ClassName = It->GetClass()->GetName();
			if (ClassName.StartsWith(TEXT("BP_Spot")) || ClassName.StartsWith(TEXT("BP_Worker")))
			{
				It->SetActorHiddenInGame(true);
				It->SetActorTickEnabled(false);
			}
		}
	}
	// 부하 재기(-CELLOFpsLog): 5초마다 초당 장수와 실제로 나온 배속을 기록한다.
	static const bool bFpsLog = FParse::Param(FCommandLine::Get(), TEXT("CELLOFpsLog"));
	if (bFpsLog && bStarted)
	{
		static int32 LogFrames = 0;
		static double LogSeconds = 0.0, LogWorst = 0.0, LogSimStart = 0.0;
		++LogFrames;
		LogSeconds += RealSeconds;
		LogWorst = FMath::Max(LogWorst, RealSeconds);
		if (LogSeconds >= 5.0)
		{
			UE_LOG(LogCELLOFactory, Log, TEXT("부하: %.0f배속, 초당 %.1f장, 가장 느린 장 %.0f ms, 달성 %.0f배속, 시각 %.0f초"),
				TimeScale, LogFrames / LogSeconds, LogWorst * 1000.0, (Now - LogSimStart) / LogSeconds, Now);
			LogFrames = 0;
			LogSeconds = LogWorst = 0.0;
			LogSimStart = Now;
		}
	}
	UpdateKeys();
	UpdateCamera(RealSeconds);
	UpdateCards(RealSeconds);
	if (bFollowActive)
	{
		ActivePollDelay -= RealSeconds;
		if (ActivePollDelay <= 0.0 && !bActiveRequesting)
		{
			PollActive();
		}
	}
	if (!bStarted)
	{
		LoadRetryDelay -= RealSeconds;
		if (!RunId.IsEmpty() && !bRequesting && LoadError.IsEmpty() && LoadRetryDelay <= 0.0)
		{
			RequestRun();
		}
		UpdateCellLights();
		ShowStatus();
		return;
	}

	if (!bAnimateSpots && !bSpotsStopped)
	{
		// 스팟(강아지 로봇)은 세워만 둔다. 모든 액터의 BeginPlay가 끝난 뒤에 꺼야 다시 켜지지 않는다.
		bSpotsStopped = true;
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			if (It->GetClass()->GetName().StartsWith(TEXT("BP_Spot")))
			{
				It->SetActorTickEnabled(false);
			}
		}
	}

	// 프레임 길이만큼 모아 두었다가 고정 간격으로만 돌린다. 남은 자투리는 다음 프레임으로 넘긴다.
	// 2400배속처럼 한 프레임이 길 때는 한도까지만 따라잡는다(느려질 뿐 걸음 수와 순서는 같다).
	if (bFastForward && !bPaused)
	{
		// 빨리 감기: 프레임 길이와 상관없이, 정해 둔 실제 시간 동안 걸음을 이어서 돌린다. 걸음 자체는 보통 재생과 같다.
		StepCarry = 0.0;
		if (FastSteps == 0)
		{
			FastWallStart = FPlatformTime::Seconds();
			FastStartNow = Now;
		}
		FastFrameStart = FPlatformTime::Seconds();
		double Spent = 0.0;
		while (bFastForward && IsActorTickEnabled() && Spent < FastForwardFrameSeconds)
		{
			// 시계는 걸음 64번에 한 번만 읽는다.
			for (int32 Batch = 0; Batch < 64 && bFastForward && IsActorTickEnabled(); ++Batch)
			{
				StepFixed();
				++FastSteps;
				if (!bLoopPlan && IsRunDone())
				{
					SetFastForward(false);
				}
			}
			Spent = FPlatformTime::Seconds() - FastFrameStart;
		}
		if (bFastForward)
		{
			FastSeconds += Spent; // 이 프레임에서 꺼졌으면 SetFastForward가 이미 더했다
		}
		FastFrameStart = 0.0;
	}
	else
	{
		StepCarry = FMath::Min(StepCarry + (bPaused ? 0.0 : static_cast<double>(DeltaSeconds)), FixedStep * MaxStepsPerFrame);
		while (StepCarry >= FixedStep && IsActorTickEnabled())
		{
			StepCarry -= FixedStep;
			StepFixed();
		}
	}
	if (!bLoopPlan && !bDoneLogged && IsRunDone())
	{
		bDoneLogged = true;
		UE_LOG(LogCELLOFactory, Log, TEXT("실행 끝: 마지막 출고 %.2f초, 사건 %d개(지문 %08X), 화면 시각 %.2f초"),
			LastShipTime, Core->GetEvents().Num(), EventFingerprint(Core->GetEvents()), Now);
	}
	// 자리만 옮기는 일은 한 프레임에 한 번이면 된다.
	for (int32 Index = 0; Index < AgvStates.Num(); ++Index)
	{
		if (!AgvStates[Index].Path.IsEmpty())
		{
			PlaceAgv(Index);
		}
	}
	PlaceHangers();
	PlaceLift();
	PlaceLeavingCars();
	UpdateCellLights();
	if (Reporter)
	{
		Reporter->Tick(RealSeconds, Core ? Core->GetTime() : 0.0, bPaused, TimeScale, Core && Core->IsSettled() && Completed >= Plan.Num());
	}
	ShowStatus();
	PrepareNextRun(RealSeconds);
}

void ACELLOFactoryRun::StepFixed()
{
	constexpr double Dt = FixedStep;
	Now += Dt;
	Lag = 0.0;
	StepProfile.Begin();
	PumpCore();
	StepProfile.Mark(0);
	BindReleases();
	StepProfile.Mark(1);
	for (int32 Index = 0; Index < AgvStates.Num(); ++Index)
	{
		UpdateAgv(Index);
	}
	StepProfile.Mark(2);
	UpdateQueue();
	UpdateSlots();
	StepProfile.Mark(3);
	for (int32 Index = 0; Index < AgvStates.Num(); ++Index)
	{
		FAgv& Agv = AgvStates[Index];
		if (!Agv.Path.IsEmpty())
		{
			MoveAgv(Index, Dt);
			if (Agv.Path.IsEmpty())
			{
				PlaceAgv(Index);
				OnArrive(Index);
			}
		}
	}
	StepProfile.Mark(4);
	UpdateCells();
	StepProfile.Mark(5);
	UpdateHangers(Dt);
	StepProfile.Mark(6);
	UpdateLift(Dt);
	UpdateLeavingCars(Dt);
	StepProfile.Mark(7);
	CheckLoop();
	StepProfile.Mark(8);
}

bool ACELLOFactoryRun::IsRunDone() const
{
	// PrepareNextRun의 조건에서 서버 보고만 뺀 것이다.
	return Core && Completed >= Plan.Num() && Core->IsSettled() && NextEvent >= Core->GetEvents().Num() && LiftStep == 0 && DropOwner == INDEX_NONE
		&& LeavingCars.IsEmpty() && !AgvStates.ContainsByPredicate([](const FAgv& Agv) { return Agv.Job != EJob::Queue || !Agv.Path.IsEmpty(); });
}

void ACELLOFactoryRun::SetFastForward(bool bOn)
{
	// 한 번만 도는 실행이 이미 끝났으면 더 감을 것이 없다. 켜 두면 끝났는지 보는 걸음에서 바로 꺼지므로, 다음 실행에 켜도록 적어만 둔다.
	const bool bNext = bOn && bStarted && !bLoopPlan && IsRunDone();
	if (bNext != bFastNext)
	{
		bFastNext = bNext;
		UE_LOG(LogCELLOFactory, Log, TEXT("빨리 감기: 다음 실행에 %s"), bNext ? TEXT("켭니다(이번 실행은 끝남)") : TEXT("켜지 않습니다"));
	}
	if (bNext || bOn == bFastForward)
	{
		return;
	}
	bFastForward = bOn;
	if (bOn)
	{
		FastSteps = 0;
		FastSeconds = 0.0;
		UE_LOG(LogCELLOFactory, Log, TEXT("빨리 감기 켬(한 프레임에 걸음 계산 %.0f ms)"), FastForwardFrameSeconds * 1000.0);
		return;
	}
	StepCarry = 0.0;
	if (FastSteps == 0)
	{
		UE_LOG(LogCELLOFactory, Log, TEXT("빨리 감기 끔"));
		return;
	}
	const double Time = FPlatformTime::Seconds();
	if (FastFrameStart > 0.0)
	{
		FastSeconds += Time - FastFrameStart;
	}
	const double Wall = FMath::Max(Time - FastWallStart, 0.001);
	UE_LOG(LogCELLOFactory, Log, TEXT("빨리 감기 끝: 공장 시간 %.0f초를 실제 %.2f초에 돌림(%.0f배속). 걸음 %lld번, 걸음 계산 %.2f초(걸음당 %.2f μs)"),
		Now - FastStartNow, Wall, (Now - FastStartNow) / Wall, FastSteps, FastSeconds, FastSeconds / FastSteps * 1e6);
	if (StepProfile.bOn)
	{
		for (int32 Index = 0; Index < FStepProfile::Count; ++Index)
		{
			UE_LOG(LogCELLOFactory, Log, TEXT("  걸음 안 %s: 걸음당 %.3f μs"), StepProfileNames[Index],
				FPlatformTime::ToSeconds64(StepProfile.Cycles[Index]) / FastSteps * 1e6);
		}
	}
}

void ACELLOFactoryRun::SetSpeed(float NewTimeScale)
{
	TimeScale = FMath::Clamp(NewTimeScale, MinTimeScale, MaxTimeScale);
	ApplyTimeScale();
	UE_LOG(LogCELLOFactory, Log, TEXT("배속 요청 %.0f배 → %.0f배"), NewTimeScale, TimeScale);
}

void ACELLOFactoryRun::SetPaused(bool bNewPaused)
{
	bPaused = bNewPaused;
	ApplyTimeScale();
}

double ACELLOFactoryRun::ArmRate() const
{
	return 1.0 + (TimeScale - 1.0) * FMath::Clamp(ArmSpeedRatio, 0.f, 1.f);
}

void ACELLOFactoryRun::ApplyTimeScale()
{
	UGameplayStatics::SetGlobalTimeDilation(this, bPaused ? PausedDilation : TimeScale);
}

void ACELLOFactoryRun::UpdateKeys()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player)
	{
		return;
	}
	// "방금 눌림"은 틱 순서에 따라 놓칠 수 있어서, 눌려 있는지를 보고 직접 가장자리를 잡는다.
	auto Pressed = [this, Player](const FKey& Key)
	{
		if (!Player->IsInputKeyDown(Key))
		{
			HeldKeys.Remove(Key);
			return false;
		}
		bool bHeld = false;
		HeldKeys.Add(Key, &bHeld);
		return !bHeld;
	};

	static const TTuple<FKey, FKey, float> SpeedKeys[] = {
		{ EKeys::One, EKeys::NumPadOne, 1.f }, { EKeys::Two, EKeys::NumPadTwo, 2.f },
		{ EKeys::Three, EKeys::NumPadThree, 5.f }, { EKeys::Four, EKeys::NumPadFour, 10.f },
		{ EKeys::Five, EKeys::NumPadFive, 30.f }, { EKeys::Six, EKeys::NumPadSix, 60.f } };
	for (const TTuple<FKey, FKey, float>& Key : SpeedKeys)
	{
		if (Pressed(Key.Get<0>()) || Pressed(Key.Get<1>()))
		{
			SetSpeed(Key.Get<2>());
		}
	}
	if (Pressed(EKeys::Hyphen))
	{
		SetSpeed(TimeScale / 2.f);
	}
	if (Pressed(EKeys::Equals))
	{
		SetSpeed(TimeScale * 2.f);
	}
	if (Pressed(EKeys::P))
	{
		SetPaused(!bPaused);
	}

	static const FKey CameraKeys[] = { EKeys::Seven, EKeys::Eight, EKeys::Nine, EKeys::Zero, EKeys::V };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(CameraKeys); ++Index)
	{
		if (Pressed(CameraKeys[Index]) && CameraPresets.IsValidIndex(Index))
		{
			SetCameraPreset(CameraPresets[Index].Name);
		}
	}
	if (Pressed(EKeys::C))
	{
		SetCameraPreset(NAME_None);
	}
}

// ---- 카메라 ----

bool ACELLOFactoryRun::SetCameraPreset(FName Name)
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player)
	{
		return false;
	}
	if (Name.IsNone())
	{
		EnterFreeCamera();
		return true;
	}
	const int32 Found = CameraPresets.IndexOfByPredicate([Name](const FCELLOCameraPreset& Preset) { return Preset.Name == Name; });
	if (Found == INDEX_NONE)
	{
		return false;
	}
	// 지금 보는 자리에서 출발해 부드럽게 옮겨 간다.
	EnterFreeCamera();
	CameraIndex = Found;
	return true;
}

void ACELLOFactoryRun::EnterFreeCamera()
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player)
	{
		return;
	}
	// 지금 보는 자리에서 시작한다.
	Player->GetPlayerViewPoint(FreeLoc, FreeRot);
	FreeRot.Roll = 0.0;
	if (!Camera)
	{
		Camera = GetWorld()->SpawnActor<ACELLOFactoryCamera>();
	}
	else if (FreeLoc.Z > FreeMax.Z)
	{
		// 위에서 보다가 나오면 지붕을 뚫고 내려오지 않고 바로 천장 아래에서 시작한다.
		FreeLoc = FreeLoc.BoundToBox(FreeMin, FreeMax);
		FreeRot.Pitch = -89.0;
	}
	Camera->SetActorLocationAndRotation(FreeLoc, FreeRot);
	Player->SetViewTarget(Camera);
	CameraIndex = INDEX_NONE;
	bFreeReady = true;
}

void ACELLOFactoryRun::MoveFreeCamera(const FVector& Move, double YawDeg, double PitchDeg)
{
	if (!bFreeReady || CameraIndex != INDEX_NONE)
	{
		EnterFreeCamera();
	}
	FreeRot.Yaw = FRotator::NormalizeAxis(FreeRot.Yaw + YawDeg);
	FreeRot.Pitch = FMath::Clamp(FreeRot.Pitch + PitchDeg, -89.0, 45.0);
	// 높이 있을수록 크게 움직인다(멀리서 볼 때도 같은 느낌으로 끌린다).
	const double Reach = FMath::Clamp(FreeLoc.Z, 300.0, 2000.0);
	const FRotationMatrix Axes(FreeRot);
	FreeLoc += (Axes.GetUnitAxis(EAxis::X) * Move.X + Axes.GetUnitAxis(EAxis::Y) * Move.Y + FVector::UpVector * Move.Z) * Reach;
	FreeLoc = FreeLoc.BoundToBox(FreeMin, FreeMax);
}

void ACELLOFactoryRun::SetFreeCamera(const FVector& Location, double YawDeg, double PitchDeg)
{
	MoveFreeCamera(FVector::ZeroVector, 0.0, 0.0);
	FreeLoc = Location.BoundToBox(FreeMin, FreeMax);
	FreeRot = FRotator(FMath::Clamp(PitchDeg, -89.0, 45.0), FRotator::NormalizeAxis(YawDeg), 0.0);
}

void ACELLOFactoryRun::OnWheelUp()
{
	if (CameraIndex == INDEX_NONE)
	{
		MoveFreeCamera(FVector(0.12, 0.0, 0.0), 0.0, 0.0);
	}
}

void ACELLOFactoryRun::OnWheelDown()
{
	if (CameraIndex == INDEX_NONE)
	{
		MoveFreeCamera(FVector(-0.12, 0.0, 0.0), 0.0, 0.0);
	}
}

void ACELLOFactoryRun::UpdateCamera(double RealSeconds)
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player)
	{
		return;
	}
	if (!bFreeReady)
	{
		// 처음에는 시작 자리에서 자유 시점으로 둔다. 레벨을 다시 열었으면 보던 시점을 잇는다.
		const int32 Restored = CameraIndex;
		const FVector Location = FreeLoc;
		const FRotator Rotation = FreeRot;
		EnterFreeCamera();
		if (bRestoreCamera)
		{
			FreeLoc = Location;
			FreeRot = Rotation;
			Camera->SetActorLocationAndRotation(FreeLoc, FreeRot);
			CameraIndex = CameraPresets.IsValidIndex(Restored) ? Restored : INDEX_NONE;
		}
	}
	// 배속·일시정지와 상관없이 같은 빠르기로 움직인다.
	if (CameraPresets.IsValidIndex(CameraIndex))
	{
		const FCELLOCameraPreset& Preset = CameraPresets[CameraIndex];
		const bool bAboveRoof = Preset.Location.Z > FreeMax.Z;
		Camera->SetFieldOfView(Preset.FieldOfView);
		Camera->NearClip = bAboveRoof ? Preset.Location.Z - RoofCutZ : 0.f;
		if (bAboveRoof)
		{
			// 지붕을 뚫고 올라가는 모습이 보이지 않게 바로 옮긴다.
			Camera->SetActorLocationAndRotation(Preset.Location, Preset.Rotation);
			return;
		}
		Camera->SetActorLocationAndRotation(
			FMath::VInterpTo(Camera->GetActorLocation(), Preset.Location, RealSeconds, 4.f),
			FMath::RInterpTo(Camera->GetActorRotation(), Preset.Rotation, RealSeconds, 4.f));
		return;
	}

	Camera->SetFieldOfView(90.f);
	Camera->NearClip = 0.f;
	// 자유 시점: 오른쪽 버튼 끌기 = 회전, 가운데 버튼 끌기 = 이동, WASD·QE = 이동(Shift는 빠르게). 휠은 OnWheelUp/Down.
	float MouseX = 0.f, MouseY = 0.f;
	Player->GetInputMouseDelta(MouseX, MouseY);
	if (Player->IsInputKeyDown(EKeys::RightMouseButton))
	{
		MoveFreeCamera(FVector::ZeroVector, MouseX * 0.25, MouseY * 0.25);
	}
	else if (Player->IsInputKeyDown(EKeys::MiddleMouseButton))
	{
		MoveFreeCamera(FVector(0.0, -MouseX * 0.004, -MouseY * 0.004), 0.0, 0.0);
	}
	auto Axis = [Player](const FKey& Plus, const FKey& Minus)
	{
		return (Player->IsInputKeyDown(Plus) ? 1.0 : 0.0) - (Player->IsInputKeyDown(Minus) ? 1.0 : 0.0);
	};
	const FVector Keys(Axis(EKeys::W, EKeys::S), Axis(EKeys::D, EKeys::A), Axis(EKeys::E, EKeys::Q));
	if (!Keys.IsZero())
	{
		MoveFreeCamera(Keys * RealSeconds * (Player->IsInputKeyDown(EKeys::LeftShift) ? 2.4 : 0.8), 0.0, 0.0);
	}
	Camera->SetActorLocationAndRotation(
		FMath::VInterpTo(Camera->GetActorLocation(), FreeLoc, RealSeconds, 12.f),
		FMath::RInterpTo(Camera->GetActorRotation(), FreeRot, RealSeconds, 12.f));
}

// ---- 셀 카드 ----

void ACELLOFactoryRun::SetupCards()
{
	// 화면 없이 돌릴 때(-nullrhi)는 그릴 곳이 없다.
	if (!bShowCards || !FApp::CanEverRender())
	{
		return;
	}
	for (int32 Index = 0; Index < CellWorks.Num(); ++Index)
	{
		UCELLOCellCard* Card = NewObject<UCELLOCellCard>(this);
		Card->Build();
		Card->SetupAttachment(RootComponent);
		Card->RegisterComponent();
		Card->SetVisibility(false);
		Cards.Add(Card);
	}
}

void ACELLOFactoryRun::MeasureRoofs()
{
	// 천장 높이 = 셀 자리에 있는 셀 크기 물체들의 맨 위. 셀 작업 액터(CellWorks)에는 지붕이 없어서 둘레의 액터를 본다.
	// 건물·레일·덕트처럼 셀보다 큰 것과 천장 가까이 달린 것은 뺀다.
	CardRoofZ.Init(CardRoofFallback, Cells.Num());
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		FVector Origin, Extent;
		It->GetActorBounds(false, Origin, Extent, true);
		const double Top = Origin.Z + Extent.Z;
		if (Extent.IsNearlyZero() || FMath::Max(Extent.X, Extent.Y) > CardRoofMaxExtent || Top > CardRoofMaxZ)
		{
			continue;
		}
		for (int32 Index = 0; Index < Cells.Num(); ++Index)
		{
			if (FVector2D::Distance(FVector2D(Origin), Cells[Index].Pos) < CardRoofReach)
			{
				if (Top > CardRoofZ[Index] && Index == 0)
				{
					UE_LOG(LogCELLOFactory, Verbose, TEXT("천장 후보 %s: 맨 위 %.0f, 중심 (%.0f, %.0f), 셀 (%.0f, %.0f)"), *It->GetName(), Top, Origin.X, Origin.Y, Cells[0].Pos.X, Cells[0].Pos.Y);
				}
				CardRoofZ[Index] = FMath::Max(CardRoofZ[Index], Top);
			}
		}
	}
	UE_LOG(LogCELLOFactory, Log, TEXT("셀 카드 %d장, 천장 높이 %.0f~%.0f cm"), Cards.Num(), FMath::Min(CardRoofZ), FMath::Max(CardRoofZ));
}

void ACELLOFactoryRun::UpdateCards(double RealSeconds)
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (Cards.IsEmpty() || !Player)
	{
		return;
	}
	if (bStarted && CardRoofZ.Num() != Cells.Num())
	{
		MeasureRoofs();
	}
	UpdateCarShot();
	FVector CameraLocation;
	FRotator CameraRotation;
	Player->GetPlayerViewPoint(CameraLocation, CameraRotation);
	static const FLinearColor Green(0.15f, 0.9f, 0.4f), Yellow(1.f, 0.78f, 0.1f), Red(1.f, 0.25f, 0.2f), Gray(0.75f, 0.8f, 0.86f), Orange(1.f, 0.5f, 0.1f);
	for (int32 Index = 0; Index < Cards.Num(); ++Index)
	{
		const bool bReady = bStarted && Cells.IsValidIndex(Index) && CardRoofZ.IsValidIndex(Index);
		const bool bHasCar = bReady && AgvStates.IsValidIndex(Cells[Index].Current);
		// 고장 난 셀은 비어 있어도 카드를 띄운다.
		const bool bShow = bHasCar || (bReady && Cells[Index].bDown);
		Cards[Index]->SetVisibility(bShow);
		if (!bShow)
		{
			continue;
		}
		const FCell& Cell = Cells[Index];
		if (!bHasCar)
		{
			Cards[Index]->SetContent(Cell.Id, FString(), FString(), TEXT("고장"), 0.f, Red, nullptr);
			Cards[Index]->Place(FVector(Cell.Pos, CardRoofZ[Index]), CardRingTop, CameraLocation, CameraRotation, RealSeconds);
			continue;
		}
		const FAgv& Agv = AgvStates[Cell.Current];
		const TCHAR* Phase = TEXT("진입");
		FLinearColor Color = Gray;
		double Progress = 0.0;
		switch (Cell.Phase)
		{
		case ECellPhase::Setup:
			Phase = Agv.SetupSeconds > 0.0 ? TEXT("셋업") : TEXT("진입");
			Color = Agv.SetupSeconds > 0.0 ? Yellow : Gray;
			break;
		case ECellPhase::Work:
			// 작업이 늘어났으면 주황색 "지연"으로 알린다. 진행률은 늘어난 시간 기준이다.
			Phase = Agv.WorkExtra > 0.0 ? TEXT("지연") : TEXT("작업");
			Color = Agv.WorkExtra > 0.0 ? Orange : Green;
			Progress = (Now - Cell.WorkStart) / FMath::Max(Agv.WorkSeconds + Agv.WorkExtra, 1.0);
			break;
		case ECellPhase::Done:
			Phase = TEXT("완료");
			Color = Green;
			Progress = 1.0;
			break;
		case ECellPhase::Blocked:
			Phase = TEXT("출발 대기");
			Color = Green;
			Progress = 1.0;
			break;
		default:
			break;
		}
		if (Cell.bDown)
		{
			Phase = TEXT("고장");
			Color = Red;
		}
		// 사진은 이 공정을 마쳤을 때의 차 모습이다.
		const int32 Stage = FMath::Min(CellStage[Index] + 1, FinishedStage);
		// 왼쪽 글자 세 줄: 어떤 공정, 어떤 차, 어떤 차종
		static const TCHAR* const ProcessNames[][2] = { { TEXT("TRIM"), TEXT("의장") }, { TEXT("MRG"), TEXT("결합") }, { TEXT("FLEX"), TEXT("옵션") },
			{ TEXT("FINAL"), TEXT("최종 조립") }, { TEXT("INSP"), TEXT("검사") } };
		FString Process = Cell.Id;
		for (const TCHAR* const* Name : ProcessNames)
		{
			if (Cell.Id.StartsWith(Name[0]))
			{
				Process = FString::Printf(TEXT("%s  %s"), Name[1], *Cell.Id);
				break;
			}
		}
		FString CarName = FString::Printf(TEXT("차종 %c"), TEXT('A') + FMath::Clamp(Agv.Car.Type, 0, 7));
		if (Agv.Car.bSunroof)
		{
			CarName += TEXT(" · 선루프");
		}
		if (Agv.Car.bADAS)
		{
			CarName += TEXT(" · ADAS");
		}
		Cards[Index]->SetContent(Process, Agv.Car.Id, CarName, Phase, static_cast<float>(Progress), Color, CarPicture(Agv.Car, Stage));
		Cards[Index]->Place(FVector(Cell.Pos, CardRoofZ[Index]), CardRingTop, CameraLocation, CameraRotation, RealSeconds);
	}
}

UTexture2D* ACELLOFactoryRun::CarPicture(const FPlanCar& Car, int32 Stage)
{
	const int32 Key = Car.Type | Stage << 4 | (Car.bSunroof ? 1 : 0) << 8 | (Car.bADAS ? 1 : 0) << 9;
	if (const TObjectPtr<UTexture2D>* Found = CarPictures.Find(Key))
	{
		return *Found;
	}
	// 찍힐 때까지는 사진 없이 보여 준다.
	CarPictures.Add(Key, nullptr);
	ShotQueue.Add({ Key, Car, Stage });
	return nullptr;
}

void ACELLOFactoryRun::UpdateCarShot()
{
	if (ShotQueue.IsEmpty())
	{
		return;
	}
	const FVector Eye = CarShotPos + FVector(0.0, 1500.0, 75.0);
	if (!ShotColor)
	{
		// 색과 투명도(차가 그려진 자리)를 따로 찍어 합친다. 한 번에 둘 다 주는 방식이 없다.
		// 색은 조명을 뺀 제 색(base color)으로 찍는다. 공중에 세운 차는 옆면에 빛이 거의 닿지 않아 화면색으로 찍으면 검게 나온다.
		auto Make = [this, Eye](ESceneCaptureSource Source, ETextureRenderTargetFormat Format)
		{
			USceneCaptureComponent2D* Capture = NewObject<USceneCaptureComponent2D>(this);
			Capture->SetupAttachment(RootComponent);
			Capture->RegisterComponent();
			Capture->SetWorldLocationAndRotation(Eye, FRotator(0.0, -90.0, 0.0));
			Capture->bCaptureEveryFrame = false;
			Capture->bCaptureOnMovement = false;
			Capture->bAlwaysPersistRenderingState = true;
			Capture->ProjectionType = ECameraProjectionMode::Orthographic;
			Capture->OrthoWidth = CarShotSize.X;
			Capture->CaptureSource = Source;
			Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
			Capture->ShowFlags.SetFog(false);
			Capture->ShowFlags.SetVolumetricFog(false);
			Capture->ShowFlags.SetAtmosphere(false);
			Capture->ShowFlags.SetMotionBlur(false);
			Capture->ShowFlags.SetEyeAdaptation(false);
			Capture->ShowFlags.SetBloom(false);
			UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(this);
			Target->RenderTargetFormat = Format;
			Target->ClearColor = FLinearColor::Black;
			Target->InitAutoFormat(CarShotSize.X, CarShotSize.Y);
			Target->UpdateResourceImmediate(true);
			Capture->TextureTarget = Target;
			return Capture;
		};
		ShotColor = Make(ESceneCaptureSource::SCS_BaseColor, ETextureRenderTargetFormat::RTF_RGBA8);
		ShotAlpha = Make(ESceneCaptureSource::SCS_SceneColorHDR, ETextureRenderTargetFormat::RTF_RGBA16f);
		// 면의 방향. 제 색만으로는 납작해 보여서 이걸로 명암을 넣는다.
		ShotNormal = Make(ESceneCaptureSource::SCS_Normal, ETextureRenderTargetFormat::RTF_RGBA16f);
	}
	if (!ShotCar)
	{
		// 차를 건물 안 공중에 잠깐 세운다. 화면에는 안 보이고 사진기에만 보인다.
		ShotCar = SpawnCar(ShotQueue[0].Car, ShotQueue[0].Stage, FTransform(CarShotPos));
		ShotFrames = 0;
		if (!ShotCar)
		{
			ShotQueue.RemoveAt(0);
			return;
		}
		TArray<UPrimitiveComponent*> Parts;
		ShotCar->GetComponents(Parts, true);
		for (UPrimitiveComponent* Part : Parts)
		{
			Part->SetVisibleInSceneCaptureOnly(true);
		}
		for (USceneCaptureComponent2D* Capture : { ShotColor.Get(), ShotAlpha.Get(), ShotNormal.Get() })
		{
			Capture->ClearShowOnlyComponents();
			Capture->ShowOnlyActors.Reset();
			Capture->ShowOnlyActorComponents(ShotCar, true);
		}
		return;
	}
	if (++ShotFrames < CarShotWait)
	{
		return;
	}
	ShotColor->CaptureScene();
	ShotAlpha->CaptureScene();
	ShotNormal->CaptureScene();
	if (ShotFrames < CarShotWait + CarShotTakes)
	{
		return;
	}

	TArray<FColor> Colors;
	TArray<FLinearColor> Alphas;
	FTextureRenderTargetResource* ColorResource = ShotColor->TextureTarget->GameThread_GetRenderTargetResource();
	FTextureRenderTargetResource* AlphaResource = ShotAlpha->TextureTarget->GameThread_GetRenderTargetResource();
	const int32 Count = CarShotSize.X * CarShotSize.Y;
	if (ColorResource && AlphaResource && ColorResource->ReadPixels(Colors) && AlphaResource->ReadLinearColorPixels(Alphas) && Colors.Num() == Count && Alphas.Num() == Count)
	{
		// 명암: 사진기 왼쪽 위에서 비추는 빛 하나로 계산한다. 면 방향을 못 읽으면 명암 없이 둔다.
		TArray<FLinearColor> Normals;
		FTextureRenderTargetResource* NormalResource = ShotNormal->TextureTarget->GameThread_GetRenderTargetResource();
		const bool bShade = NormalResource && NormalResource->ReadLinearColorPixels(Normals) && Normals.Num() == Count;
		// 방향이 -1~1 그대로 오는지, 0~1로 눌려 오는지는 음수가 있는지로 가린다.
		const bool bPacked = bShade && !Normals.ContainsByPredicate([](const FLinearColor& N) { return N.R < -0.05f || N.G < -0.05f || N.B < -0.05f; });
		const FVector3f ToLight = FVector3f(-0.35f, 0.6f, 0.72f).GetSafeNormal();
		// 투명도 쪽 사진의 A는 "비어 있는 정도"다(차가 있으면 0).
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (bShade)
			{
				FVector3f Normal(Normals[Index].R, Normals[Index].G, Normals[Index].B);
				Normal = (bPacked ? Normal * 2.f - FVector3f(1.f) : Normal).GetSafeNormal();
				const float Light = 0.4f + 0.65f * FMath::Max(0.f, FVector3f::DotProduct(Normal, ToLight));
				FColor& Color = Colors[Index];
				// 검은 차체도 모양이 읽히게, 빛을 받는 면에는 색과 상관없는 밝기를 조금 얹는다.
				const float Sheen = 40.f * Light * Light;
				Color.R = static_cast<uint8>(FMath::Min(Color.R * Light + Sheen, 255.f));
				Color.G = static_cast<uint8>(FMath::Min(Color.G * Light + Sheen, 255.f));
				Color.B = static_cast<uint8>(FMath::Min(Color.B * Light + Sheen, 255.f));
			}
			// 카드 그림은 감마 보정 없이 그려져 어둡게 나온다. 어두운 쪽을 미리 들어 올린다.
			Colors[Index].R = static_cast<uint8>(255.f * FMath::Pow(Colors[Index].R / 255.f, CarShotLift));
			Colors[Index].G = static_cast<uint8>(255.f * FMath::Pow(Colors[Index].G / 255.f, CarShotLift));
			Colors[Index].B = static_cast<uint8>(255.f * FMath::Pow(Colors[Index].B / 255.f, CarShotLift));
			Colors[Index].A = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32((1.f - Alphas[Index].A) * 255.f), 0, 255));
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("CELLODumpCarShots")))
		{
			// 사진을 눈으로 확인할 때: Saved/CarShots에 그림 파일로 남긴다.
			FFileHelper::CreateBitmap(*(FPaths::ProjectSavedDir() / TEXT("CarShots") / FString::Printf(TEXT("car_%d"), ShotQueue[0].Key)), CarShotSize.X, CarShotSize.Y, Colors.GetData());
		}
		UTexture2D* Picture = UTexture2D::CreateTransient(CarShotSize.X, CarShotSize.Y, PF_B8G8R8A8);
		Picture->SRGB = true;
		FTexture2DMipMap& Mip = Picture->GetPlatformData()->Mips[0];
		FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Colors.GetData(), Count * sizeof(FColor));
		Mip.BulkData.Unlock();
		Picture->UpdateResource();
		CarPictures.Add(ShotQueue[0].Key, Picture);
	}
	else
	{
		UE_LOG(LogCELLOFactory, Warning, TEXT("차 사진을 읽지 못했습니다(차종 %d, 공정 %d)"), ShotQueue[0].Car.Type, ShotQueue[0].Stage);
	}
	ShotCar->Destroy();
	ShotCar = nullptr;
	ShotQueue.RemoveAt(0);
}

// ---- 화면 글자 ----

void ACELLOFactoryRun::ShowStatus() const
{
	if (!GEngine)
	{
		return;
	}
	auto Show = [this](int32 Line, const FColor& Color, const FString& Text)
	{
		// 꺼 두면 빨간 줄(불러오기·서버 연결·보고 실패)만 남긴다. 시각·대수·배속·키 안내는 띄우지 않는다.
		if (!bShowStatusText && Color != FColor::Red)
		{
			return;
		}
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) * 8 + Line, 1.f, Color, Text);
	};

	if (!bStarted && !LoadError.IsEmpty())
	{
		Show(0, FColor::Red, LoadError + TEXT("   실행을 멈췄습니다"));
		return;
	}
	if (!bStarted && RunId.IsEmpty())
	{
		Show(0, bActiveFailed ? FColor::Red : FColor::Yellow, bActiveFailed
			? FString::Printf(TEXT("서버(%s)에 연결하지 못했습니다. 다시 묻는 중"), *MesBaseUrl)
			: FString(TEXT("서버에서 실행을 기다리는 중 (웹에서 안을 고르거나 운영을 시작하면 받아서 돌립니다)")));
		return;
	}
	if (!bStarted)
	{
		Show(0, FColor::Yellow, FString::Printf(TEXT("서버에서 %s 작업지시를 받는 중 (실패 %d/%d번)"), *RunId, LoadFailures, MesLoadAttempts));
		return;
	}

	int32 Loaded = 0;
	for (const FAgv& Agv : AgvStates)
	{
		Loaded += Agv.bLoaded ? 1 : 0;
	}
	int32 Phases[6] = {};
	for (const FCell& Cell : Cells)
	{
		++Phases[static_cast<int32>(Cell.Phase)];
	}
	auto Count = [&Phases](ECellPhase Phase) { return Phases[static_cast<int32>(Phase)]; };
	// 마지막 차가 나간 뒤에는 시계를 그 시각에 세운다(빈 AGV 복귀는 계속 움직인다).
	const int32 Seconds = FMath::FloorToInt32(LastShipTime >= 0.0 ? LastShipTime : Now);
	Show(0, FColor::White, FString::Printf(TEXT("%02d:%02d:%02d   출고 %d/%d대   공정 중 %d대   %.0f배속%s"),
		Seconds / 3600, Seconds / 60 % 60, Seconds % 60, Completed, Plan.Num(), Loaded, TimeScale, bPaused ? TEXT(" (일시정지)") : TEXT("")));
	Show(1, FColor::White, FString::Printf(TEXT("셀: 작업 %d(초록)   셋업 %d(노랑)   막힘 %d(초록)   대기 %d(파랑)"),
		Count(ECellPhase::Work), Count(ECellPhase::Setup), Count(ECellPhase::Blocked),
		Count(ECellPhase::Empty) + Count(ECellPhase::Settle) + Count(ECellPhase::Done)));
	FString DownText;
	for (const FCell& Cell : Cells)
	{
		if (Cell.bDown)
		{
			const double RecoverAt = Core->GetCellRecoverAt(Cell.Id);
			DownText += FString::Printf(TEXT("   %s 고장(%s)"), *Cell.Id, RecoverAt >= 0.0
				? *FString::Printf(TEXT("복구까지 %.0f분"), FMath::Max(0.0, RecoverAt - Core->GetTime()) / 60.0) : TEXT("복구 신호 기다림"));
		}
	}
	if (!DownText.IsEmpty())
	{
		Show(5, FColor::Red, DownText);
	}
	FString DelayText;
	for (const FCell& Cell : Cells)
	{
		if (Cell.Current != INDEX_NONE && Cell.Phase == ECellPhase::Work && AgvStates[Cell.Current].WorkExtra > 0.0)
		{
			DelayText += FString::Printf(TEXT("   %s 작업 지연(+%.0f분)"), *Cell.Id, AgvStates[Cell.Current].WorkExtra / 60.0);
		}
	}
	if (!DelayText.IsEmpty())
	{
		Show(6, FColor::Orange, DelayText);
	}
	if (Lag > 30.0)
	{
		Show(4, FColor::Orange, FString::Printf(TEXT("화면이 코어보다 %.0f초 늦습니다(하강·리프트 연출, 앞 AGV 기다림)"), Lag));
	}
	Show(2, FColor::Silver, TEXT("1~6 배속(1·2·5·10·30·60)  -/= 절반·두 배   P 일시정지   7 전체  8 입고  9 셀  0 출고  V 위에서  C 자유 시점(오른쪽 끌기·휠·WASD)"));

	if (Reporter)
	{
		const FCELLORunReporter::EState State = Reporter->GetState();
		const bool bBad = Reporter->GetFailures() > 0 || State == FCELLORunReporter::EState::Rejected;
		const FString Text = State == FCELLORunReporter::EState::Rejected ? FString(TEXT("서버에서 이미 끝난 실행이라 보고를 멈췄습니다"))
			: Reporter->GetFailures() > 0 ? FString::Printf(TEXT("서버 전송 실패 %d번째, 다시 보내는 중"), Reporter->GetFailures())
			: State == FCELLORunReporter::EState::Done ? FString(TEXT("완료 보고 끝")) : FString(TEXT("서버 연결됨"));
		Show(3, bBad ? FColor::Red : FColor::Green, FString::Printf(TEXT("%s   %s"), *RunId, *Text));
	}
}

// ---- 수동 고장·복구 (docs/21) ----

namespace
{
	void SetCellByCommand(const TArray<FString>& Args, UWorld* World, bool bAvailable)
	{
		if (Args.IsEmpty() || !World)
		{
			UE_LOG(LogCELLOFactory, Warning, TEXT("셀 id가 필요합니다. 예: CELLO.Cell.Down TRIM-01 3600"));
			return;
		}
		for (TActorIterator<ACELLOFactoryRun> It(World); It; ++It)
		{
			const bool bDone = It->SetCellAvailable(Args[0], bAvailable, Args.IsValidIndex(1) ? FCString::Atod(*Args[1]) : 0.0);
			UE_LOG(LogCELLOFactory, Log, TEXT("수동 셀 상태: %s %s %s"), *Args[0], bAvailable ? TEXT("복구") : TEXT("고장"), bDone ? TEXT("적용") : TEXT("바뀐 것 없음(셀 id와 지금 상태를 확인하세요)"));
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CellDownCommand(TEXT("CELLO.Cell.Down"), TEXT("셀을 고장 낸다: CELLO.Cell.Down <셀 id> [지속시간(가상 초)]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) { SetCellByCommand(Args, World, false); }));
	FAutoConsoleCommandWithWorldAndArgs CellDelayCommand(TEXT("CELLO.Cell.Delay"), TEXT("셀 작업을 늘린다: CELLO.Cell.Delay <셀 id> <늘릴 시간(가상 초)>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 2 || !World)
			{
				UE_LOG(LogCELLOFactory, Warning, TEXT("셀 id와 시간이 필요합니다. 예: CELLO.Cell.Delay TRIM-01 600"));
				return;
			}
			for (TActorIterator<ACELLOFactoryRun> It(World); It; ++It)
			{
				const bool bDone = It->DelayCellWork(Args[0], FCString::Atod(*Args[1]));
				UE_LOG(LogCELLOFactory, Log, TEXT("수동 작업 지연: %s +%s초 %s"), *Args[0], *Args[1], bDone ? TEXT("적용") : TEXT("적용 안 됨(셀 id와 시간을 확인하세요)"));
			}
		}));
	FAutoConsoleCommandWithWorldAndArgs CellUpCommand(TEXT("CELLO.Cell.Up"), TEXT("고장 난 셀을 복구한다: CELLO.Cell.Up <셀 id>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) { SetCellByCommand(Args, World, true); }));
}
