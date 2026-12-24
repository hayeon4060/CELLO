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
 * rosbridge(웹소켓)로 ROS 2에 붙어서 AGV와 셀 로봇팔의 구동을 ROS 2에 맡긴다.
 *
 * 공장 재생기와 셀 블루프린트는 "어디에 있어야 하는가"(목표)만 낸다. 이 액터가 목표를
 * /cello/agv/setpoint, /cello/arm/setpoint 로 보내고, ROS 2의 제어 노드가 돌려준
 * /cello/agv/cmd, /cello/arm/cmd 를 받았을 때만 액터를 움직인다.
 *
 * 순서, 시간, KPI는 공장 재생기가 계속 계산한다. ROS 2가 맡는 것은 화면의 로봇을 움직이는 일뿐이라
 * ROS 2를 거쳐도 완료 시각은 같다.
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

	void Start(const FString& InUrl, ACELLOFactoryRun* InFactory, const TArray<TObjectPtr<AActor>>& InCellWorks, const TArray<TObjectPtr<AActor>>& InAgvs);

	/** 지금 ROS 2가 로봇을 움직이고 있는가. 거짓이면 공장 재생기가 AGV를 직접 놓는다. */
	bool IsDriving() const { return bDriving; }

	/** 공장 재생기가 계산한 AGV 자리(cm, 도). 매 프레임 준다. */
	void SetAgvSetpoint(int32 Index, const FVector2D& Pos, double Yaw);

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
	void ApplyAgvCmd();
	void ApplyArmCmd();
	void LogStats(const TCHAR* When);

	UPROPERTY()
	TObjectPtr<ACELLOFactoryRun> Factory;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> CellWorks;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> Agvs;

	FString Url;
	TSharedPtr<IWebSocket> Socket;
	bool bConnected = false;
	bool bDriving = false;
	double NextConnect = 0.0;
	double LastStatus = -1.0e9;
	double LastPublish = 0.0;
	double StartSeconds = 0.0;
	double NextStatLog = 0.0;

	TArray<FPose> AgvSetpoints;
	TArray<FPose> AgvCmd;
	bool bAgvCmdNew = false;

	TArray<FArm> Arms;
	TArray<FPose> ArmCmd;
	bool bArmCmd = false;
	bool bArmCmdNew = false;

	int32 Sent = 0;
	int32 Received = 0;
	FStat Latency;
	FStat AgvError;
	FStat ArmError;
};
