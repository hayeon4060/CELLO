// 공장 화면 재생기. 생산계획(투입 순서·셀 배정)은 FCELLOSimCore가 정하고,
// 이 액터는 레벨의 AGV·셀·차를 그 계획대로 움직인다.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "CELLOFactoryRun.generated.h"

class ACameraActor;
class FCELLOMesClient;
class FCELLORunReporter;
class UStaticMesh;
class UStaticMeshComponent;
struct FCELLOSimInput;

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
};

UCLASS(Config = Game)
class ACELLOFactoryRun : public AActor
{
	GENERATED_BODY()

public:
	ACELLOFactoryRun();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 배속(1~60). 일시정지 중에 부르면 다시 움직일 때 적용된다. */
	void SetSpeed(float NewTimeScale);
	void SetPaused(bool bNewPaused);
	/** 이름이 없으면(NAME_None) 자유 시점으로 돌아간다. 모르는 이름이면 false. */
	bool SetCameraPreset(FName Name);

	/** 서버 주소. DefaultGame.ini에서 정하고, 실행 인자 -CELLOMesUrl=로 바꿀 수 있다. */
	UPROPERTY(Config, EditAnywhere, Category = "Factory|MES")
	FString MesBaseUrl = TEXT("http://localhost:8080/api");

	/** 서버에서 받을 실행 id. 비어 있으면 PlanDirectory의 연습용 계획을 쓴다. 실행 인자 -CELLORunId=가 먼저다. */
	UPROPERTY(EditAnywhere, Category = "Factory|MES")
	FString RunId;

	/** 작업지시를 받지 못하면 2초 간격으로 이 횟수만큼 시도한 뒤 연습용 계획으로 넘어간다. */
	UPROPERTY(Config, EditAnywhere, Category = "Factory|MES", meta = (ClampMin = 1))
	int32 MesLoadAttempts = 5;

	/** 프로젝트 폴더 기준 경로. workorder.json과 layout.json이 있어야 한다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	FString PlanDirectory = TEXT("TestData/factory_run");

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

	/** cm/s */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float AgvSpeed = 100.f;

	/** cm/s² */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float AgvAccel = 50.f;

	/** 도/s */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float AgvTurnSpeed = 45.f;

	/** 시작 배속(1~60). 실행 인자 -CELLOTimeScale=이 먼저다. 실행 중에는 숫자 키 1~6으로 1·2·5·10·30·60배. */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float TimeScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float ChargeSeconds = 15.f;

	/** 키 7·8·9·0 순서. C는 자유 시점. */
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

	enum class EPlace : uint8 { Lane, Bay, Drop, Buffer, Cell, LiftWait, Lift };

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
		TArray<FPlanStep> Route;
		/** 이 시각 전에는 투입하지 않는다(서버 계획). */
		double ReleaseAt = 0.0;
	};

	struct FAgv
	{
		/** 지금 있거나 가고 있는 자리 */
		EPlace Place = EPlace::Lane;
		int32 Index = INDEX_NONE;
		int32 Slot = INDEX_NONE;
		FPose Pose;
		TArray<FPose> Path;
		double Speed = 0.0;
		double TurnSpeed = 0.0;
		double ThinkAt = 0.0;
		double ArrivedAt = 0.0;
		double WaitingSince = 0.0;
		bool bWarned = false;
		bool bLoaded = false;
		FPlanCar Car;
		int32 Step = 0;
		int32 Light = INDEX_NONE;
	};

	/** Done은 작업을 마치고 막 떠나려는 때, Blocked는 다음 자리나 통로가 차서 못 떠나는 때다. */
	enum class ECellPhase : uint8 { Empty, Settle, Setup, Work, Done, Blocked };

	struct FCell
	{
		FVector2D Pos = FVector2D::ZeroVector;
		int32 Slots[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
		int32 Current = INDEX_NONE;
		ECellPhase Phase = ECellPhase::Empty;
		double PhaseStart = 0.0;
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
	};

	void RequestRun();
	void OnLoadFailed(const FString& Reason);
	bool LoadPracticePlan();
	bool BuildPlan(FCELLOSimInput& Input, bool bFromServer, FString& OutError);
	void StartFactory();
	void SetupHangers();
	void PlaceAgvs();

	void MoveAgv(FAgv& Agv, double Dt);
	void ThinkAgv(int32 AgvIndex);
	void OnArrive(int32 AgvIndex);
	bool TryGo(int32 AgvIndex, const TArray<FPose>& Leg, EPlace Place, int32 Index, int32 Slot = INDEX_NONE);
	bool IsFree(int32 AgvIndex, const FPose& Start, const TArray<FPose>& Leg) const;
	double RemainingToStop(const FAgv& Agv) const;
	static void Sample(const FPose& Start, const TArray<FPose>& Path, TArray<FPose>& Out);

	bool TryEnterBuffer(int32 AgvIndex, int32 CellIndex);
	FPose SlotPose(int32 CellIndex, int32 Slot) const;
	void AddRoute(const FPose& From, const FPose& Slot, TArray<FPose>& Out) const;

	void UpdateCells();
	void UpdateHangers(double Dt);
	void UpdateDrop(double Dt);
	void UpdateLift(double Dt);
	void UpdateLeavingCars(double Dt);
	void UpdateKeys();
	void UpdateCamera(double RealSeconds);
	void ApplyTimeScale();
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

	bool bPaused = false;
	TSet<FKey> HeldKeys;
	int32 CameraIndex = INDEX_NONE;

	TArray<FPlanCar> Plan;
	TArray<FCell> Cells;
	TArray<FAgv> AgvStates;
	TArray<FHanger> Hangers;
	TArray<FLeavingCar> LeavingCars;
	TArray<FVector> Rail;
	double RailLength = 0.0;
	double RailDropDist = 0.0;

	int32 NextCar = 0;
	int32 Completed = 0;
	double Now = 0.0;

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
	TObjectPtr<ACameraActor> Camera;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> HangerCars;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> HangerParts;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LiftPads;

	UPROPERTY(Transient)
	TObjectPtr<AActor> LiftCar;
};
