// 시뮬레이션 코어의 사건 기록을 읽어 상자 모양으로 보여준다. 계산은 하지 않는다.
// 배치는 공정별 5열 격자(최유성 님 제안)를 글 설명으로 옮긴 임시값이다. 좌표표를 받으면 교체한다.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "../Sim/CELLOSimCore.h"
#include "../Sim/CELLOMesClient.h"
#include "CELLOSimViewActor.generated.h"

class UCameraComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

UCLASS()
class ACELLOSimViewActor : public AActor
{
	GENERATED_BODY()

public:
	ACELLOSimViewActor();
	virtual ~ACELLOSimViewActor() override;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** TestData 아래의 시나리오 폴더 이름 */
	UPROPERTY(EditAnywhere, Category = "CELLO")
	FString Scenario = TEXT("mixmap");

	/** 실제 1초에 흐르는 시뮬레이션 초 */
	UPROPERTY(EditAnywhere, Category = "CELLO", meta = (ClampMin = "1"))
	float Speed = 240.f;

	/**
	 * 길 표(CSV) 좌표를 레벨 좌표로 옮기는 값(cm). CSV는 입고 지점이 0,0이고,
	 * map_grid5와 좌표가 일치하는 L_Dev_hong_Grid5의 입고 구역 중심은 (700, 3140)이다.
	 */
	UPROPERTY(EditAnywhere, Category = "CELLO")
	FVector2D MapOffset = FVector2D(700.0, 3140.0);

	/** 길·대기 칸·교차로를 직접 그린다. 실제 맵 레벨 위에서는 끈다(-CELLONoMapGeometry). */
	UPROPERTY(EditAnywhere, Category = "CELLO")
	bool bDrawMapGeometry = true;

	/** 실제 실행에서 AGV 간선·교차로 점유를 반영한다. */
	UPROPERTY(EditAnywhere, Category = "CELLO")
	bool bEnableTraffic = true;

	/** 높이 6m 이상의 지붕·천장 구조물을 숨겨 위에서 보이게 한다. */
	UPROPERTY(EditAnywhere, Category = "CELLO")
	bool bHideRoof = true;

	/** 시작할 때 전체가 보이는 카메라로 전환 */
	UPROPERTY(EditAnywhere, Category = "CELLO")
	bool bUseOverviewCamera = true;

	/** MES 백엔드 주소 */
	UPROPERTY(EditAnywhere, Category = "CELLO|MES")
	FString MesBaseUrl = TEXT("http://localhost:8080/api");

	/** 연동 중인 실행 ID (비어 있으면 실적을 전송하지 않음) */
	UPROPERTY(EditAnywhere, Category = "CELLO|MES")
	FString RunId;

private:
	struct FAgvView
	{
		TObjectPtr<AActor> Actor;
		TObjectPtr<UStaticMeshComponent> Body;
		TObjectPtr<UStaticMeshComponent> Car;
		TObjectPtr<UTextRenderComponent> Label;
		TArray<FVector> Path;
		TArray<double> PathOffsets;
		double PathStart = 0.0;
		double PathDuration = 0.0;
	};

	bool Restart();
	void AddCell(const FString& Id, const FString& Type, const FVector& Position);
	TMap<FString, int32> CellStages;
	TMap<FString, TArray<FString>> CarOptions;
	/** points.csv·edges.csv가 있으면 그 좌표대로, 없으면 임시 5열 격자로 그린다. */
	void BuildMapLayout(const FCELLOSimInput& Input);
	void BuildGridLayout(const FCELLOSimInput& Input);
	void MovePath(FAgvView& Agv, const TArray<FVector>& Path, double Start, double Duration, const TArray<double>& Offsets = {});
	void ApplyEvents();
	TArray<FVector> RouteTo(const FVector& From, const FVector& Target) const;
	FVector TakeBay(const FString& CellId, const FString& AgvId);
	void FreeBay(const FString& AgvId);
	void MoveAgv(FAgvView& Agv, const FVector& Target, double Start, double Duration);
	void UpdateAgvs(double Time);
	FAgvView& FindOrAddAgv(const FString& AgvId);
	UStaticMeshComponent* AddBox(const FVector& Location, const FVector& SizeCm, const FLinearColor& Color, const FRotator& Rotation = FRotator::ZeroRotator);
	UTextRenderComponent* AddLabel(const FVector& Location, const FString& Text, float Size);
	void SetColor(UStaticMeshComponent* Box, const FLinearColor& Color);

	void TogglePause() { bPaused = !bPaused; }
	void Faster() { Speed = FMath::Min(Speed * 2.f, 3840.f); }
	void Slower() { Speed = FMath::Max(Speed / 2.f, 1.f); }
	void RestartSim() { if (RunId.IsEmpty()) { Restart(); } }
	bool StartInput(const FCELLOSimInput& Input);
	void LoadRun();
	void Report(float DeltaSeconds);
	int32 Seq = 1;
	int32 BatchSize = -1;
	double BatchTime = 0;
	float BatchSpeed = 0;
	bool bBatchPaused = false;
	bool bSending = false;
	bool bRunStarted = false;
	bool bReported = false;
	float RetryDelay = 0;

	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;

	/** 다시 시작할 때 지울 생성물 */
	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> Spawned;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> SpawnedActors;

	UPROPERTY()
	TObjectPtr<UClass> AgvBlueprintClass;

	TUniquePtr<FCELLOSimCore> Sim;
	TMap<FString, FVector> CellCenters;
	/** 셀 입구 통로의 Y */
	TMap<FString, double> CellAisle;
	/** 셀마다 대기 칸 3개를 쓰고 있는 AGV */
	TMap<FString, TArray<FString>> Bays;
	TMap<FString, TObjectPtr<UStaticMeshComponent>> CellBoxes;
	TMap<FString, FAgvView> Agvs;
	TMap<FString, FString> CarModels;
	/** 차 위에 보여줄 글자 (차번호, 차종, 옵션) */
	TMap<FString, FString> CarLabels;
	TMap<FString, FString> VehicleAgv;
	double TravelTime = 0.0;
	bool bMapMode = false;
	TMap<FString, FVector> PointPos;
	FVector EntryPos;
	double AgvSpeed = 0.0;
	double StepSec = 1.0;
	double ViewTime = 0.0;
	int32 NextEvent = 0;
	int32 CompletedCount = 0;
	int32 VehicleCount = 0;
	int32 DueCompletedCount = 0;
	int32 LateCount = 0;
	int32 SetupCount = 0;
	double AgvWaitSec = 0.0;
	TMap<FString, double> ActiveAgvWaits;
	bool bCompletionLogged = false;
	TUniquePtr<FCELLOMesClient> MesClient;
	TArray<FCELLOSimEvent> PendingActuals;
	double ActualsFlushTimer = 0.0;
	bool bPaused = false;
};
