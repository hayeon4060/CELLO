// AGV와 셀 로봇팔을 ROS 2를 거쳐 움직이게 하는 연결
// 근거: .private/notes/2026-12-23_ROS2-연동-계획.md

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CELLORosBridge.generated.h"

class ACELLOFactoryRun;
class IWebSocket;
class USceneComponent;

/**
 * rosbridge(웹소켓)로 ROS 2에 붙어서 AGV 통행 관리와 셀 로봇팔의 구동을 ROS 2에 맡긴다.
 *
 * AGV: 공장 재생기는 AGV마다 갈 길(통로 지점 목록)만 정한다. 걸음마다 어떻게 움직일지(회전, 앞차 대기,
 * 가속·감속, 서로 막힘 풀기)는 ROS 2의 제어 노드가 계산한다. 이 액터는 재생기가 만든 통행 요청을
 * /cello/agv/traffic/request 로 보내고, 노드가 돌려준 /cello/agv/traffic/result 를 재생기에 넘긴다.
 *
 * 로봇팔: 셀 블루프린트가 낸 끝점 목표를 /cello/arm/setpoint 로 보내고, 노드가 돌려준 /cello/arm/cmd 를
 * 받았을 때만 팔을 움직인다.
 *
 * 순서와 시간(어느 차가 어느 셀로 언제 가는가)은 공장 재생기가 계속 정한다.
 *
 * 실행 인자 -CELLORos=ws://localhost:9090 을 줄 때만 공장 재생기가 만든다. 연결이 없거나 제어 노드가
 * 살아 있다는 신호(/cello/controller/status)가 끊기면 전처럼 Unreal이 직접 움직인다.
 */
UCLASS(NotPlaceable, Transient)
class ACELLORosBridge : public AActor
{
	GENERATED_BODY()

public:
	ACELLORosBridge();

	void Start(const FString& InUrl, ACELLOFactoryRun* InFactory, const TArray<TObjectPtr<AActor>>& InCellWorks);

	/** 지금 ROS 2가 로봇을 움직이고 있는가. 거짓이면 공장 재생기가 AGV 이동을 직접 계산한다. */
	bool IsDriving() const { return bDriving; }

	/** AGV 통행 요청(JSON)을 제어 노드에 보낸다. 앞서 받아 둔 결과는 버린다. */
	void RequestTraffic(const FString& Json);

	/** 제어 노드가 돌려준 가장 새 통행 결과(JSON)를 꺼낸다. 없으면 거짓. */
	bool TakeTrafficResult(FString& OutJson);

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FPose
	{
		FVector Loc = FVector::ZeroVector;
		FQuat Rot = FQuat::Identity;
	};

	/** 셀 한쪽 팔. 목표는 셀 블루프린트가 공구 메시에 써 둔 끝점 자세에서 읽는다. */
	struct FArm
	{
		TWeakObjectPtr<AActor> Work;
		TWeakObjectPtr<AActor> Arm;
		TWeakObjectPtr<USceneComponent> Tool;
		FName ArmName;
		FName ToolName;
		FPose Setpoint;
		FPose Applied;
		bool bApplied = false;
	};

	/** 왕복 지연과 목표 대비 오차를 모은다(로그용). */
	struct FStat
	{
		int32 Count = 0;
		double Sum = 0.0;
		double Max = 0.0;
		void Add(double Value) { ++Count; Sum += Value; Max = FMath::Max(Max, Value); }
		double Mean() const { return Count > 0 ? Sum / Count : 0.0; }
	};

	void Connect();
	void DropSocket();
	void OnMessage(const FString& Message);
	void Send(const FString& Text);
	void PublishPoses(const TCHAR* Topic, const TArray<FPose>& Poses, double Stamp);
	bool ResolveArm(FArm& Arm) const;
	void ReadArmSetpoints();
	void ApplyArmCmd();
	void LogStats(const TCHAR* When);

	UPROPERTY()
	TObjectPtr<ACELLOFactoryRun> Factory;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> CellWorks;

	FString Url;
	TSharedPtr<IWebSocket> Socket;
	bool bConnected = false;
	bool bDriving = false;
	double NextConnect = 0.0;
	double LastStatus = -1.0e9;
	double LastPublish = 0.0;
	double StartSeconds = 0.0;
	double NextStatLog = 0.0;

	FString TrafficResult;
	bool bTrafficResult = false;
	double TrafficSentAt = 0.0;

	TArray<FArm> Arms;
	TArray<FPose> ArmCmd;
	bool bArmCmd = false;
	bool bArmCmdNew = false;

	int32 Sent = 0;
	int32 Received = 0;
	FStat Latency;
	FStat TrafficLatency;
	FStat ArmError;
};
