// 공장 화면 재생기. 생산계획(투입 순서·셀 배정)은 FCELLOSimCore가 정하고,
// 이 액터는 레벨의 AGV·셀·차를 그 계획대로 움직인다.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CELLOFactoryRun.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class ACELLOFactoryRun : public AActor
{
	GENERATED_BODY()

public:
	ACELLOFactoryRun();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 프로젝트 폴더 기준 경로. workorder.json과 layout.json이 있어야 한다. */
	UPROPERTY(EditAnywhere, Category = "Factory")
	FString PlanDirectory = TEXT("TestData/factory_run");

	/** layout.json의 cells와 같은 순서의 BP_CellWork 액터 */
	UPROPERTY(EditAnywhere, Category = "Factory")
	TArray<TObjectPtr<AActor>> CellWorks;

	UPROPERTY(EditAnywhere, Category = "Factory")
	TArray<TObjectPtr<AActor>> Agvs;

	/** 차종 A~H 블루프린트 */
	UPROPERTY(EditAnywhere, Category = "Factory")
	TArray<TSubclassOf<AActor>> VehicleClasses;

	/** 계획이 끝나면 처음부터 되풀이한다. */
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

	/** 시작 배속. 실행 중에는 숫자 키 1·2·3·4로 1·2·5·10배. */
	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float TimeScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "Factory|Speed")
	float ChargeSeconds = 15.f;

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

	struct FPlanCar
	{
		FString Id;
		int32 Type = 0;
		bool bSunroof = false;
		bool bADAS = false;
		TArray<int32> Route;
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

	enum class ECellPhase : uint8 { Empty, Settle, Setup, Work, Done };

	struct FCell
	{
		FVector2D Pos = FVector2D::ZeroVector;
		int32 Slots[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
		int32 Current = INDEX_NONE;
		ECellPhase Phase = ECellPhase::Empty;
		double PhaseStart = 0.0;
		double SetupSeconds = 0.0;
		int32 LastType = INDEX_NONE;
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

	bool LoadPlan();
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
	void UpdateSpeedKeys();
	void ShowStatus() const;

	void StartHangerCar(int32 HangerIndex);
	void PreparePosts(int32 AgvIndex, const FPlanCar& Car);
	bool MovePosts(int32 AgvIndex, double Step);
	FTransform RailTransform(double Dist) const;
	void LoadCar(int32 AgvIndex, const FPlanCar& Car);
	void SetLight(int32 AgvIndex, int32 State);
	AActor* SpawnCar(const FPlanCar& Car, int32 Stage, const FTransform& At);
	UStaticMeshComponent* AddMesh(UStaticMesh* Mesh);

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
	TArray<TObjectPtr<AActor>> HangerCars;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> HangerParts;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LiftPads;

	UPROPERTY(Transient)
	TObjectPtr<AActor> LiftCar;
};
