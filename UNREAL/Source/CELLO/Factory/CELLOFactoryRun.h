// 공장 화면 재생기. FCELLOSimCore를 화면 시계에 맞춰 함께 돌리고, 코어가 낸 사건(투입·출발·셀 진입·작업 끝·복귀)을
// AGV마다 순서대로 받아 레벨의 AGV·셀·차를 움직인다. 길은 코어가 사건에 담아 준 경로를 따른다.
// 코어에 없는 화면 규칙: 셀 앞 대기 칸(W1~W3), 빈 AGV 줄, 입고 하강·출고 리프트 연출, 앞 AGV와 닿지 않게 멈추기.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "../Sim/CELLOSimBottleneckPlan.h"
#include "../Sim/CELLOSimTypes.h"
#include "CELLOFactoryRun.generated.h"

class ACELLOFactoryCamera;
class UCELLOCellCard;
class USceneCaptureComponent2D;
class UTexture2D;
class UTextureRenderTarget2D;
class FCELLOMesClient;
class FCELLORunReporter;
class UCELLORunFeed;
class FCELLOSimCore;
class FCELLOSimRoutes;
class UStaticMesh;
class UStaticMeshComponent;

/** 카메라 시점. 이름은 웹 명령 camera.preset의 name으로 쓴다. */
USTRUCT()
struct FCELLOCameraPreset
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Camera")
	FName Name;

	UPROPERTY(EditAnywhere, Category = "Camera")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Camera")
	FRotator Rotation = FRotator::ZeroRotator;

	/** 가로 시야각(도) */
	UPROPERTY(EditAnywhere, Category = "Camera")
	float FieldOfView = 90.f;
};

UCLASS(Config = Game)
class ACELLOFactoryRun : public AActor
{
	GENERATED_BODY()

public:
	ACELLOFactoryRun();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 배속(1~2400). 일시정지 중에 부르면 다시 움직일 때 적용된다. */
	void SetSpeed(float NewTimeScale);
	void SetPaused(bool bNewPaused);
	/**
	 * 빨리 감기를 켜고 끈다. 계획이 끝나면 스스로 꺼진다.
	 * 실행이 시작되기 전이나 끝난 뒤에 켜면 다음에 시작하는 실행을 빨리 감는다.
	 */
	void SetFastForward(bool bOn);
	/** 빨리 감기가 켜져 있다. 다음 실행에 켜기로 해 둔 것도 켜진 것으로 본다. */
	bool IsFastForward() const { return bFastForward || bFastNext; }
	/**
	 * 실행 중에 셀을 고장 내거나 복구한다(콘솔 명령 CELLO.Cell.Down / CELLO.Cell.Up). 코어의 셀 상태를 바꾸고 화면은 그것을 따른다.
	 * @param DurationSec 스스로 복구할 때까지의 시간(가상 초). 0 이하면 Up을 부를 때까지 고장이다
	 * @return 모르는 셀이거나 이미 그 상태면 false
	 */
	bool SetCellAvailable(const FString& CellId, bool bAvailable, double DurationSec = 0.0);
	/**
	 * 실행 중에 셀의 작업을 늘린다(콘솔 명령 CELLO.Cell.Delay). 작업 중이면 지금 차, 아니면 그 셀의 다음 작업이 늘어난다.
	 * @param ExtraSec 늘릴 시간(가상 초)
	 * @return 모르는 셀이거나 0 이하면 false
	 */
	bool DelayCellWork(const FString& CellId, double ExtraSec);
	/** 이름이 없으면(NAME_None) 자유 시점으로 돌아간다. 모르는 이름이면 false. */
	bool SetCameraPreset(FName Name);
	/**
	 * 자유 시점을 옮긴다(웹 명령 camera.move). 정해진 시점을 보고 있었으면 그 자리에서 자유 시점으로 바뀐다.
	 * @param Move 앞·오른쪽·위. 1이면 카메라 높이만큼 간다(높이 볼수록 크게 움직인다).
	 * @param YawDeg, PitchDeg 돌리는 각도(도)
	 */
	void MoveFreeCamera(const FVector& Move, double YawDeg, double PitchDeg);

	/** 자유 시점을 정한 자리와 방향으로 옮긴다(공장 안으로 제한). */
	void SetFreeCamera(const FVector& Location, double YawDeg, double PitchDeg);

	/** 서버 주소. DefaultGame.ini에서 정하고, 실행 인자 -CELLOMesUrl=로 바꿀 수 있다. */
	UPROPERTY(Config, EditAnywhere, Category = "Factory|MES")
	FString MesBaseUrl = TEXT("http://localhost:8080/api");

	/** 서버에서 받을 실행 id. 비어 있으면 PlanDirectory의 연습용 계획을 쓴다. 실행 인자 -CELLORunId=가 먼저다.
	 *  실행 인자로 -CELLOMesUrl=만 주면 서버의 /runs/active를 따라가며 실행이 바뀔 때마다 레벨을 다시 연다. */
	UPROPERTY(EditAnywhere, Category = "Factory|MES")
	FString RunId;

	/** 작업지시를 받지 못하면 2초 간격으로 이 횟수만큼 시도한 뒤 연습용 계획으로 넘어간다. */
	UPROPERTY(Config, EditAnywhere, Category = "Factory|MES", meta = (ClampMin = 1))
	int32 MesLoadAttempts = 5;

	/** 프로젝트 폴더 기준 경로. workorder.json과 layout.json이 있어야 한다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	FString PlanDirectory = TEXT("TestData/common_60");

	/** 돌발상황 시나리오 파일(docs/21, 프로젝트 폴더 기준). 비어 있으면 정상 실행이다. 실행 인자 -CELLODisruption=이 먼저다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	FString DisruptionFile;

	/** 이 레벨의 길 표(points.csv, edges.csv). 계획에 다른 맵이 있어도 이것으로 바꿔 코어를 돌린다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	FString MapDirectory = TEXT("TestData/map_hong_factoryrun");

	/** 길 표 좌표 + 이 값 = 레벨 좌표(cm) */
	UPROPERTY(EditAnywhere, Category = "Factory")
	FVector2D MapOffset = FVector2D(975.0, 4150.0);

	/** BP_CellWork 액터. TRIM 3, MRG 2, FLEX 3, FINAL 2, INSP 2 순서이고 같은 종류는 셀 id 순이다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	TArray<TObjectPtr<AActor>> CellWorks;

	UPROPERTY(EditAnywhere, Category = "Factory")
	TArray<TObjectPtr<AActor>> Agvs;

	/** 차종 A~H 블루프린트 */
	UPROPERTY(EditAnywhere, Category = "Factory")
	TArray<TSubclassOf<AActor>> VehicleClasses;

	/** 연습용 계획이 끝나면 처음부터 되풀이한다. 서버에서 받은 실행은 한 번만 돈다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	bool bLoopPlan = true;

	/** cm/s. 계획에 AGV 속도(agvSpeedCmPerSec)가 있으면 그 값으로 바뀐다. */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float AgvSpeed = 40.f;

	/** cm/s² */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float AgvAccel = 50.f;

	/** 도/s */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float AgvTurnSpeed = 45.f;

	/** 스팟(강아지 로봇)을 움직일지. 끄면 제자리에 서 있기만 한다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	bool bAnimateSpots = false;

	/** 셀의 작업자와 스팟(강아지 로봇)을 보일지. 끄면 재생할 때 숨긴다(레벨에는 그대로 있다). */
	UPROPERTY(EditAnywhere, Category = "Factory")
	bool bShowPeople = false;

	/** 시작 배속(1~2400). 실행 인자 -CELLOTimeScale=이 먼저다. 실행 중에는 숫자 키 1~6으로 1·2·5·10·30·60배, -와 =로 절반·두 배. */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float TimeScale = 1.f;

	/**
	 * 빨리 감기. 화면이 그려지기를 기다리지 않고 걸음(1/60초)을 몰아서 돌려 계획을 끝까지 보낸다.
	 * 걸음 수와 순서는 보통 재생과 같아서 순서·시각·KPI가 같다. 그동안 화면은 띄엄띄엄 바뀐다. 실행 인자 -CELLOFastForward로도 켠다.
	 */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	bool bFastForward = false;

	/** 화면에서 실제로 끝난 시각(셀 도착, 빈 AGV 복귀)을 코어에 알린다. 켜면 화면 지연이 뒤 결정과 실적에 들어간다. 끄면 코어가 앞서 계산하고 화면이 따라잡는다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	bool bConfirmToCore = true;

	/** 배속을 올릴 때 팔 동작이 따라 빨라지는 비율. 팔 배속 = 1 + (배속 - 1) × 이 값. 1이면 배속 그대로, 0.33이면 60배속에서 약 20배. */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ArmSpeedRatio = 0.33f;

	/** 화면 왼쪽 위에 시각·출고 대수·배속·셀 상태·키 안내를 글자로 띄운다. 꺼도 문제(빨간 글자)는 나온다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	bool bShowStatusText = false;

	/** 셀 위에 차 id·진행도·차 사진을 띄운다. */
	UPROPERTY(EditAnywhere, Category = "Factory|Card")
	bool bShowCards = true;

	/** 키 7·8·9·0·V 순서. C는 자유 시점(오른쪽 버튼 끌기 회전, 가운데 버튼 끌기 이동, 휠 확대, WASD·QE 이동). */
	UPROPERTY(EditAnywhere, Category = "Factory|Camera")
	TArray<FCELLOCameraPreset> CameraPresets;

	UPROPERTY(EditAnywhere, Category = "Factory|Mesh")
	TObjectPtr<UStaticMesh> HangerTrolleyMesh;

	UPROPERTY(EditAnywhere, Category = "Factory|Mesh")
	TObjectPtr<UStaticMesh> HangerFrameMesh;

	/** 원점 +Y 쪽 팔. 반대쪽은 180도 돌려 쓴다. */
	UPROPERTY(EditAnywhere, Category = "Factory|Mesh")
	TObjectPtr<UStaticMesh> HangerArmMesh;

	/** 길이 100 cm, 위 끝이 원점인 끈 */
	UPROPERTY(EditAnywhere, Category = "Factory|Mesh")
	TObjectPtr<UStaticMesh> HangerStrapMesh;

	/** 출고 리프트의 바퀴 받침 4개(한 메시). 원점 = 리프트 중심 바닥 */
	UPROPERTY(EditAnywhere, Category = "Factory|Mesh")
	TObjectPtr<UStaticMesh> LiftPadMesh;

private:
	struct FPose
	{
		FVector2D Pos = FVector2D::ZeroVector;
		double Yaw = 0.0;
	};

	/** Queue: 빈 AGV 줄, Load: 입고 하강, Drive: 셀 앞 갈림 지점까지, Slot: 대기 칸, Cell: 셀 안, LiftGate: 리프트 앞, Lift, Exit: 리프트에서 줄 끝까지 */
	enum class EJob : uint8 { Queue, Load, Drive, Slot, Cell, LiftGate, Lift, Exit };

	/** Auto: 긴 직선은 그 방향을 보고 짧으면 옆걸음, Face: 늘 가는 방향, Hold: 정한 방향 그대로 */
	enum class EYaw : uint8 { Auto, Face, Hold };

	struct FPlanStep
	{
		int32 Cell = INDEX_NONE;
		double SetupSeconds = 0.0;
		double WorkSeconds = 1.0;
	};

	struct FPlanCar
	{
		FString Id;
		int32 Type = 0;
		bool bSunroof = false;
		bool bADAS = false;
		/** 작업 시간을 찾는 표. 셀 순서와 배정은 실행 중인 코어가 정한다. */
		TArray<FPlanStep> Route;
	};

	struct FAgv
	{
		EJob Job = EJob::Queue;
		FPose Pose;
		TArray<FPose> Path;
		double Speed = 0.0;
		double TurnSpeed = 0.0;
		double MaxSpeed = 0.0;
		FVector2D MoveDir = FVector2D::ZeroVector;
		bool bMoving = false;
		/** 이 이동을 마쳐야 하는 화면 시각(코어 도착 시각). 늦으면 빨리 간다. 0보다 작으면 없음. */
		double Deadline = -1.0;
		/** 맡은 코어 AGV 이름. 비어 있으면 빈 AGV */
		FString Core;
		int32 Cell = INDEX_NONE;
		/** 0~2 = W1~W3 */
		int32 Slot = INDEX_NONE;
		/** Drive가 끝나는 길 표 지점. 여기서 대기 칸을 고른다. */
		FString Decision;
		/** 빈 AGV 줄에서 입고 지점까지 거리 */
		double QueueDist = 0.0;
		bool bWarned = false;
		/** 이번 이동의 도착을 코어에 알렸다 / 복귀 줄에 섰는데 아직 코어에 알리지 못했다 */
		bool bArrivalSent = false;
		bool bArrivalDue = false;
		bool bWorkDue = false;
		int32 BlockedBy = INDEX_NONE;
		int32 PassThrough = INDEX_NONE;
		double MutualSince = -1.0;
		bool bBackedOff = false;
		bool bReturnDue = false;
		/** 마지막으로 움직이고 있던 시각 */
		double StoppedAt = 0.0;
		/** 통로에 서기 시작한 시각과 기록 여부(로그용). 실행마다 새로 시작하도록 AGV 상태에 둔다. */
		double AisleSince = 0.0;
		bool bAisleLogged = false;
		bool bLoaded = false;
		FPlanCar Car;
		double SetupSeconds = 0.0;
		double WorkSeconds = 1.0;
		/** 이번 작업에 더해진 시간(vehicle.workDelayed). 셀로 떠날 때 0으로 돌린다. */
		double WorkExtra = 0.0;
		int32 Light = INDEX_NONE;
	};

	/** Done은 작업을 마치고 막 떠나려는 때, Blocked는 다음 자리나 통로가 차서 못 떠나는 때다. */
	enum class ECellPhase : uint8 { Empty, Settle, Setup, Work, Done, Blocked };

	/** 코어가 이 셀로 보낸 차. 코어는 도착 시각이 이른 차, 같으면 투입 순서가 빠른 차부터 셀에 넣는다. */
	struct FIncoming
	{
		FString VehicleId;
		double ArriveAt = 0.0;
	};

	struct FCell
	{
		FString Id;
		FVector2D Pos = FVector2D::ZeroVector;
		FVector2D Wait[3];
		int32 Slots[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
		int32 Current = INDEX_NONE;
		ECellPhase Phase = ECellPhase::Empty;
		double PhaseStart = 0.0;
		/** 팔 작업을 시작한 시각과, 지금 동작을 짤 때 쓴 배속 */
		double WorkStart = 0.0;
		float WorkScale = 0.f;
		/** 고장으로 멈춰 있다. 하던 단계(Phase)의 시각을 그만큼 미룬다. */
		bool bDown = false;
		TArray<FIncoming> Incoming;
	};

	struct FHanger
	{
		/** 레일 시작점에서 잰 거리 */
		double Dist = 0.0;
		double Drop = 0.0;
		double Open = 0.0;
		int32 Order = INDEX_NONE;
		FPlanCar Car;
	};

	struct FLeavingCar
	{
		TWeakObjectPtr<AActor> Actor;
		double Dist = 0.0;
		double Speed = 0.0;
		double Steer = 0.0;
		double Pitch = 0.0;
	};

	void RequestRun();
	void PollActive();
	void OnActiveRun(const FString& ActiveId);
	void ReopenLevel(const FString& NextRunId);
	/** 실행이 끝나고 잠시 지나면 레벨을 미리 다시 열어 둔다. 다음 실행은 레벨을 여는 시간 없이 시작한다. */
	void PrepareNextRun(double RealSeconds);
	void OnLoadFailed(const FString& Reason);
	bool SetServerStrategy(const FString& Orders, FCELLOSimInput& Input, FString& OutError);
	bool LoadPracticePlan();
	bool BuildPlan(FCELLOSimInput& Input, bool bFromServer, FString& OutError);
	/** 돌발상황 시나리오를 실행 코어의 입력에 붙인다. 화면용 계산(정상 조건의 예상)에는 넣지 않는다. */
	bool LoadDisruption(FCELLOSimInput& Input, FString& OutError) const;
	/** 실행 인자 -CELLOWorkDelay=로 받은, 정한 시각에 넣을 작업 지연. 시각 순서다. */
	struct FWorkDelay
	{
		FString CellId;
		double At = 0.0;
		double ExtraSec = 0.0;
	};
	TArray<FWorkDelay> WorkDelays;
	int32 NextWorkDelay = 0;
	void LoadWorkDelays();
	bool LoadLevelMap(FCELLOSimInput& Input, FString& OutError);
	void StartFactory();
	void SetupHangers();
	void PlaceAgvs();

	// 코어
	void RestartCore();
	void PumpCore();
	void BindReleases();
	void CheckLoop();
	/** 화면 규칙을 한 걸음(FixedStep) 돌린다. 보통 재생과 빨리 감기가 같은 걸음을 쓴다. */
	void StepFixed();
	/** 마지막 차가 나가고 빈 AGV가 모두 줄로 돌아왔다. */
	bool IsRunDone() const;
	double TravelSeconds(double Distance) const;

	// AGV
	void UpdateAgv(int32 AgvIndex);
	bool HandleEvent(int32 AgvIndex, const FCELLOSimEvent& Event);
	void ChooseSlot(int32 AgvIndex);
	void EnterCell(int32 AgvIndex);
	void LeaveCell(int32 AgvIndex);
	bool StartDrop(int32 AgvIndex, const FString& VehicleId);
	void UpdateQueue();
	void UpdateSlots();
	void PlaceAgv(int32 AgvIndex);
	void OnArrive(int32 AgvIndex);
	void MoveAgv(int32 AgvIndex, double Dt);
	bool IsBlocked(int32 AgvIndex, const FVector2D& Dir, double Ahead, int32* Blocker = nullptr) const;
	double RemainingToStop(const FAgv& Agv) const;
	static double PathLength(const FAgv& Agv);
	static void AddPath(FPose& Cur, const TArray<FVector2D>& Points, EYaw Mode, double HoldYaw, TArray<FPose>& Out);
	static void AddTurn(FPose& Cur, double Yaw, TArray<FPose>& Out);
	void RoutePoints(const TArray<FString>& Nodes, int32 First, int32 Last, TArray<FVector2D>& Out) const;
	FPose QueuePose(double Dist) const;
	void QueuePath(int32 AgvIndex, double To);
	int32 FindAgvWithCar(const FString& VehicleId) const;
	bool IsFirstIn(int32 CellIndex, const FString& VehicleId) const;
	double WorkSecondsFor(const FPlanCar& Car, int32 CellIndex) const;

	void UpdateCells();
	/** 셀 상태 색을 한 프레임에 한 번 맞춘다. 고장 빨강, 기본 파랑, 셋업 노랑, 작업부터 떠날 때까지 초록 */
	void UpdateCellLights();
	void UpdateHangers(double Dt);
	void PlaceHangers();
	void UpdateDrop(double Dt);
	void UpdateLift(double Dt);
	void UpdateLeavingCars(double Dt);
	/** 리프트 받침과 들린 차, 나가는 차를 화면에 놓는다. 걸음마다가 아니라 프레임에 한 번만 부른다. */
	void PlaceLift();
	void PlaceLeavingCars();
	void UpdateKeys();
	void UpdateCamera(double RealSeconds);
	void EnterFreeCamera();
	void OnWheelUp();
	void OnWheelDown();

	// 셀 카드
	void SetupCards();
	void MeasureRoofs();
	void UpdateCards(double RealSeconds);
	UTexture2D* CarPicture(const FPlanCar& Car, int32 Stage);
	void UpdateCarShot();
	void ApplyTimeScale();
	double ArmRate() const;
	bool bSpotsStopped = false;
	bool bPeopleHidden = false;
	void ShowStatus() const;

	void StartHangerCar(int32 HangerIndex);
	void PreparePosts(int32 AgvIndex, const FPlanCar& Car);
	bool MovePosts(int32 AgvIndex, double Step);
	FTransform RailTransform(double Dist) const;
	void LoadCar(int32 AgvIndex, const FPlanCar& Car);
	void SetLight(int32 AgvIndex, int32 State);
	AActor* SpawnCar(const FPlanCar& Car, int32 Stage, const FTransform& At);
	UStaticMeshComponent* AddMesh(UStaticMesh* Mesh);

	TSharedPtr<FCELLOMesClient> MesClient;
	TSharedPtr<FCELLORunReporter> Reporter;
	/** 서버 계획을 받기 전 단계 */
	bool bStarted = false;
	bool bRequesting = false;
	int32 LoadFailures = 0;
	double LoadRetryDelay = 0.0;
	/** 화면에 계속 보여 줄 오류 */
	FString LoadError;

	/** 서버의 /runs/active를 따라간다 */
	bool bFollowActive = false;
	bool bActiveRequesting = false;
	bool bActiveFailed = false;
	double ActivePollDelay = 0.0;
	/** 실행 변경 알림. 서버의 실행을 따라갈 때만 있다 */
	UPROPERTY(Transient)
	TObjectPtr<UCELLORunFeed> Feed;
	/** 화면과 보고가 모두 끝난 뒤 지난 시간(실제 초) */
	double FinishedSeconds = 0.0;

	bool bPaused = false;
	TSet<FKey> HeldKeys;
	int32 CameraIndex = INDEX_NONE;
	/** 자유 시점이 가려는 자리. Camera가 부드럽게 따라간다. */
	FVector FreeLoc = FVector::ZeroVector;
	FRotator FreeRot = FRotator::ZeroRotator;
	bool bFreeReady = false;
	/** 레벨을 다시 열기 전에 보던 시점으로 시작한다 */
	bool bRestoreCamera = false;

	/** 찍으려고 기다리는 차 사진. 한 번에 하나씩 찍는다. */
	struct FCarShot
	{
		int32 Key = 0;
		FPlanCar Car;
		int32 Stage = 0;
	};
	TArray<FCarShot> ShotQueue;
	int32 ShotFrames = 0;
	TArray<double> CardRoofZ;

	TArray<FPlanCar> Plan;
	TMap<FString, int32> CarIndexById;
	TMap<FString, int32> CellIndexById;
	TArray<FCell> Cells;
	TArray<FAgv> AgvStates;
	/** 빈 AGV 줄. 0번이 입고 지점에 선다. */
	TArray<int32> IdleOrder;

	// 코어와 길 표
	FCELLOSimInput CoreInput;
	/** 계획을 읽을 때 만든 병목 계획. 실행 코어가 같은 조건이면 이어 쓴다. */
	FCELLOSimBottleneckPlan::FMemo PlanMemo;
	TSharedPtr<FCELLOSimCore> Core;
	TSharedPtr<FCELLOSimRoutes> Routes;
	/** 코어 시각 + CoreOffset = 화면 시각. 연습용 계획을 되풀이할 때 커진다. */
	double CoreOffset = 0.0;
	int32 NextEvent = 0;
	/** 코어 AGV 이름별로 아직 화면에서 처리하지 못한 사건 */
	TMap<FString, TArray<FCELLOSimEvent>> CoreQueues;
	TMap<FString, int32> CoreToScreen;
	/** 투입 사건이 난 순서. 이 순서대로 줄 앞의 빈 AGV에 맡긴다. */
	TArray<FString> PendingRelease;
	/** 레벨 좌표 */
	TMap<FString, FVector2D> Points;
	/** 대기 칸으로 들어가는 길이 있는 지점 → 그 셀 id */
	TMap<FString, FString> NodeCell;
	FString InboundId;
	FString OutboundId;
	TArray<FVector2D> QueueLine;
	double QueueLength = 0.0;
	/** 화면이 코어보다 늦은 시간(초). 화면 글자로 보여 준다. */
	double Lag = 0.0;
	/** 코어가 화면 완료를 기다리기 시작한 시각, 그 일을 로그에 남겼는지 */
	double HoldSince = 0.0;
	bool bHoldLogged = false;
	double HoldLogAt = 300.0;
	TArray<FHanger> Hangers;
	TArray<FLeavingCar> LeavingCars;
	TArray<FVector> Rail;
	double RailLength = 0.0;
	double RailDropDist = 0.0;

	int32 NextCar = 0;
	int32 Completed = 0;

	/** 계획의 마지막 차가 출고된 시각(초). 반복하지 않는 실행에서 화면 시계를 여기에 세운다. 아직이면 음수. */
	double LastShipTime = -1.0;
	double Now = 0.0;
	/** 고정 간격에 못 미쳐 다음 프레임으로 넘긴 시간(가상 초) */
	double StepCarry = 0.0;
	/** 빨리 감기로 돌린 걸음 수, 걸음 계산에 쓴 실제 시간(초), 시작한 실제 시각과 공장 시각, 지금 프레임의 걸음 계산을 시작한 실제 시각 */
	int64 FastSteps = 0;
	double FastSeconds = 0.0;
	double FastWallStart = 0.0;
	double FastStartNow = 0.0;
	double FastFrameStart = 0.0;
	/** 끝난 실행에서 빨리 감기를 켰다. 다음 실행을 받으려고 레벨을 다시 열 때 넘긴다. */
	bool bFastNext = false;
	bool bDoneLogged = false;

	int32 DropOwner = INDEX_NONE;
	int32 DropHanger = INDEX_NONE;
	FVector PostTargets[4];
	double DropTime = 0.0;
	bool bDropLanded = false;

	int32 LiftWaitOwner = INDEX_NONE;
	int32 LiftOwner = INDEX_NONE;
	int32 LiftStep = 0;
	double LiftTime = 0.0;
	double LiftHeight = 0.0;

	UPROPERTY(Transient)
	TObjectPtr<ACELLOFactoryCamera> Camera;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCELLOCellCard>> Cards;

	/** 차종·공정·옵션별 옆모습 사진. 처음 필요할 때 찍어 둔다. */
	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<UTexture2D>> CarPictures;

	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> ShotColor;

	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> ShotAlpha;

	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> ShotNormal;

	UPROPERTY(Transient)
	TObjectPtr<AActor> ShotCar;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> HangerCars;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> HangerParts;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LiftPads;

	UPROPERTY(Transient)
	TObjectPtr<AActor> LiftCar;
};
