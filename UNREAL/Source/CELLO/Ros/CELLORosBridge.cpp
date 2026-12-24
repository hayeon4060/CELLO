#include "CELLORosBridge.h"

#include "../Factory/CELLOFactoryRun.h"
#include "Components/SceneComponent.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformTime.h"
#include "IWebSocket.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "UnrealClient.h"
#include "WebSocketsModule.h"

DEFINE_LOG_CATEGORY_STATIC(LogCELLORos, Log, All);

namespace CELLORos
{
	constexpr double RetrySeconds = 2.0;
	/** 제어 노드는 1초마다 상태를 낸다. 이만큼 없으면 죽은 것으로 보고 직접 움직인다. */
	constexpr double StatusSeconds = 3.0;
	/** 목표를 보내는 간격의 하한(초당 100번). rosbridge가 JSON이라 그 이상은 밀린다. */
	constexpr double PublishSeconds = 0.01;
	constexpr double StatLogSeconds = 10.0;

	const TCHAR* const AgvSetpointTopic = TEXT("/cello/agv/setpoint");
	const TCHAR* const ArmSetpointTopic = TEXT("/cello/arm/setpoint");
	const TCHAR* const AgvCmdTopic = TEXT("/cello/agv/cmd");
	const TCHAR* const ArmCmdTopic = TEXT("/cello/arm/cmd");
	const TCHAR* const StatusTopic = TEXT("/cello/controller/status");
	const TCHAR* const SimCommandTopic = TEXT("/cello/sim/command");
	const TCHAR* const PoseArrayType = TEXT("geometry_msgs/msg/PoseArray");
	const TCHAR* const StringType = TEXT("std_msgs/msg/String");

	// Unreal은 cm, 왼손 좌표(Y가 오른쪽). ROS 2는 m, 오른손 좌표(Y가 왼쪽).
	// 위치는 100으로 나누고 Y 부호를 뒤집는다. 회전은 Y축을 뒤집은 거울상이라 사원수의 x, z 부호가 바뀐다.
	FVector ToRos(const FVector& Cm) { return FVector(Cm.X * 0.01, -Cm.Y * 0.01, Cm.Z * 0.01); }
	FVector FromRos(const FVector& M) { return FVector(M.X * 100.0, -M.Y * 100.0, M.Z * 100.0); }
	FQuat Mirror(const FQuat& Q) { return FQuat(-Q.X, Q.Y, -Q.Z, Q.W); }

	UObject* GetObject(const UObject* Owner, FName Name)
	{
		const FObjectPropertyBase* Property = Owner ? CastField<FObjectPropertyBase>(Owner->GetClass()->FindPropertyByName(Name)) : nullptr;
		return Property ? Property->GetObjectPropertyValue_InContainer(Owner) : nullptr;
	}

	bool GetBool(const UObject* Owner, FName Name)
	{
		const FBoolProperty* Property = Owner ? CastField<FBoolProperty>(Owner->GetClass()->FindPropertyByName(Name)) : nullptr;
		return Property && Property->GetPropertyValue_InContainer(Owner);
	}

	/** 벡터 하나를 받는 블루프린트 함수를 부른다. */
	void CallVector(UObject* Object, FName Name, const FVector& Value)
	{
		UFunction* Function = Object ? Object->FindFunction(Name) : nullptr;
		if (!Function)
		{
			return;
		}
		FStructOnScope Params(Function);
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			const FStructProperty* Struct = CastField<FStructProperty>(*It);
			if (Struct && Struct->Struct == TBaseStructure<FVector>::Get())
			{
				*Struct->ContainerPtrToValuePtr<FVector>(Params.GetStructMemory()) = Value;
				break;
			}
		}
		Object->ProcessEvent(Function, Params.GetStructMemory());
	}

	bool ReadPoses(const TSharedPtr<FJsonObject>& Msg, TArray<FVector>& OutLoc, TArray<FQuat>& OutRot, double& OutStamp)
	{
		const TArray<TSharedPtr<FJsonValue>>* Poses = nullptr;
		if (!Msg || !Msg->TryGetArrayField(TEXT("poses"), Poses))
		{
			return false;
		}
		OutStamp = -1.0;
		const TSharedPtr<FJsonObject>* Header = nullptr;
		const TSharedPtr<FJsonObject>* Stamp = nullptr;
		if (Msg->TryGetObjectField(TEXT("header"), Header) && (*Header)->TryGetObjectField(TEXT("stamp"), Stamp))
		{
			OutStamp = (*Stamp)->GetNumberField(TEXT("sec")) + (*Stamp)->GetNumberField(TEXT("nanosec")) * 1.0e-9;
		}
		OutLoc.Reset(Poses->Num());
		OutRot.Reset(Poses->Num());
		for (const TSharedPtr<FJsonValue>& Value : *Poses)
		{
			const TSharedPtr<FJsonObject>* Pose = nullptr;
			const TSharedPtr<FJsonObject>* Position = nullptr;
			const TSharedPtr<FJsonObject>* Orientation = nullptr;
			if (!Value->TryGetObject(Pose) || !(*Pose)->TryGetObjectField(TEXT("position"), Position) || !(*Pose)->TryGetObjectField(TEXT("orientation"), Orientation))
			{
				return false;
			}
			OutLoc.Add(FromRos(FVector((*Position)->GetNumberField(TEXT("x")), (*Position)->GetNumberField(TEXT("y")), (*Position)->GetNumberField(TEXT("z")))));
			OutRot.Add(Mirror(FQuat((*Orientation)->GetNumberField(TEXT("x")), (*Orientation)->GetNumberField(TEXT("y")),
				(*Orientation)->GetNumberField(TEXT("z")), (*Orientation)->GetNumberField(TEXT("w")))).GetNormalized());
		}
		return true;
	}
}

ACELLORosBridge::ACELLORosBridge()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	// 일시정지(시간 배율 0.0001)에도 연결과 명령은 계속 돌아야 한다. 틱은 실제 시간으로 잰다.
	PrimaryActorTick.bTickEvenWhenPaused = true;
}

void ACELLORosBridge::Start(const FString& InUrl, ACELLOFactoryRun* InFactory, const TArray<TObjectPtr<AActor>>& InCellWorks, const TArray<TObjectPtr<AActor>>& InAgvs)
{
	Url = InUrl;
	// 엔진 웹소켓은 localhost를 IPv6(::1)로 먼저 붙는데 WSL의 rosbridge는 IPv4로만 넘어온다.
	Url.ReplaceInline(TEXT("//localhost"), TEXT("//127.0.0.1"));
	// 엔진 웹소켓(libwebsockets)은 경로가 비면 "GET //"로 요청하고 rosbridge는 "/"만 받아서 404를 낸다.
	// 질의 문자열을 붙이면 "GET /?client=unreal"이 되어 "/"로 받아들여진다.
	Url.RemoveFromEnd(TEXT("/"));
	if (Url.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Url.Find(TEXT("//")) + 2) == INDEX_NONE)
	{
		Url += TEXT("/?client=unreal");
	}
	Factory = InFactory;
	CellWorks = InCellWorks;
	Agvs = InAgvs;
	AgvSetpoints.SetNum(Agvs.Num());
	StartSeconds = FPlatformTime::Seconds();
	NextStatLog = StartSeconds + CELLORos::StatLogSeconds;

	// 이 액터는 공장 재생기(AGV 목표)와 셀 블루프린트(팔 목표)가 틱을 돈 다음에 돈다.
	AddTickPrerequisiteActor(Factory);
	for (AActor* Work : CellWorks)
	{
		AddTickPrerequisiteActor(Work);
		for (const TCHAR* Side : { TEXT("L"), TEXT("R") })
		{
			FArm& Arm = Arms.AddDefaulted_GetRef();
			Arm.Work = Work;
			Arm.ArmName = FName(*FString::Printf(TEXT("Arm%s"), Side));
			Arm.ToolName = FName(*FString::Printf(TEXT("ToolMesh_%s"), Side));
		}
	}
	FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));
	Connect();
	SetActorTickEnabled(true);
	UE_LOG(LogCELLORos, Log, TEXT("ROS 2 연결 시작: %s (AGV %d대, 팔 %d대)"), *Url, Agvs.Num(), Arms.Num());
}

void ACELLORosBridge::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	LogStats(TEXT("끝"));
	DropSocket();
	Super::EndPlay(EndPlayReason);
}

void ACELLORosBridge::DropSocket()
{
	bConnected = false;
	if (Socket)
	{
		Socket->OnConnected().RemoveAll(this);
		Socket->OnConnectionError().RemoveAll(this);
		Socket->OnClosed().RemoveAll(this);
		Socket->OnMessage().RemoveAll(this);
		Socket->Close();
		Socket.Reset();
	}
}

void ACELLORosBridge::Connect()
{
	DropSocket();
	NextConnect = 0.0;
	Socket = FWebSocketsModule::Get().CreateWebSocket(Url, FString());
	Socket->OnConnected().AddWeakLambda(this, [this]()
	{
		bConnected = true;
		UE_LOG(LogCELLORos, Log, TEXT("rosbridge에 연결됨: %s"), *Url);
		for (const TCHAR* Topic : { CELLORos::AgvSetpointTopic, CELLORos::ArmSetpointTopic })
		{
			Send(FString::Printf(TEXT("{\"op\":\"advertise\",\"topic\":\"%s\",\"type\":\"%s\"}"), Topic, CELLORos::PoseArrayType));
		}
		for (const TCHAR* Topic : { CELLORos::AgvCmdTopic, CELLORos::ArmCmdTopic })
		{
			Send(FString::Printf(TEXT("{\"op\":\"subscribe\",\"topic\":\"%s\",\"type\":\"%s\"}"), Topic, CELLORos::PoseArrayType));
		}
		for (const TCHAR* Topic : { CELLORos::StatusTopic, CELLORos::SimCommandTopic })
		{
			Send(FString::Printf(TEXT("{\"op\":\"subscribe\",\"topic\":\"%s\",\"type\":\"%s\"}"), Topic, CELLORos::StringType));
		}
	});
	const auto OnLost = [this](const FString& Why)
	{
		if (bConnected || NextConnect == 0.0)
		{
			UE_LOG(LogCELLORos, Warning, TEXT("rosbridge 연결 없음(%s). %.0f초마다 다시 시도하고 그동안은 직접 움직입니다"), *Why, CELLORos::RetrySeconds);
		}
		bConnected = false;
		NextConnect = FPlatformTime::Seconds() + CELLORos::RetrySeconds;
	};
	Socket->OnConnectionError().AddWeakLambda(this, [OnLost](const FString& Error) { OnLost(Error); });
	Socket->OnClosed().AddWeakLambda(this, [OnLost](int32 Code, const FString& Reason, bool bClean) { OnLost(FString::Printf(TEXT("닫힘 %d"), Code)); });
	Socket->OnMessage().AddUObject(this, &ACELLORosBridge::OnMessage);
	Socket->Connect();
}

void ACELLORosBridge::Send(const FString& Text)
{
	if (Socket && Socket->IsConnected())
	{
		Socket->Send(Text);
	}
}

void ACELLORosBridge::SetAgvSetpoint(int32 Index, const FVector2D& Pos, double Yaw)
{
	if (AgvSetpoints.IsValidIndex(Index) && Agvs[Index])
	{
		AgvSetpoints[Index].Loc = FVector(Pos, Agvs[Index]->GetActorLocation().Z);
		AgvSetpoints[Index].Rot = FRotator(0.0, Yaw, 0.0).Quaternion();
	}
}

void ACELLORosBridge::PublishPoses(const TCHAR* Topic, const TArray<FPose>& Poses, double Stamp)
{
	// 초당 100번까지 보내므로 JSON 객체를 만들지 않고 글자로 바로 쓴다.
	const int64 Sec = FMath::FloorToInt64(Stamp);
	FString Text = FString::Printf(TEXT("{\"op\":\"publish\",\"topic\":\"%s\",\"msg\":{\"header\":{\"stamp\":{\"sec\":%lld,\"nanosec\":%d},\"frame_id\":\"factory\"},\"poses\":["),
		Topic, Sec, static_cast<int32>((Stamp - Sec) * 1.0e9));
	for (int32 Index = 0; Index < Poses.Num(); ++Index)
	{
		const FVector Loc = CELLORos::ToRos(Poses[Index].Loc);
		const FQuat Rot = CELLORos::Mirror(Poses[Index].Rot);
		Text += FString::Printf(TEXT("%s{\"position\":{\"x\":%.6f,\"y\":%.6f,\"z\":%.6f},\"orientation\":{\"x\":%.9f,\"y\":%.9f,\"z\":%.9f,\"w\":%.9f}}"),
			Index > 0 ? TEXT(",") : TEXT(""), Loc.X, Loc.Y, Loc.Z, Rot.X, Rot.Y, Rot.Z, Rot.W);
	}
	Text += TEXT("]}}");
	Send(Text);
	++Sent;
}

void ACELLORosBridge::OnMessage(const FString& Message)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Message);
	FString Topic;
	const TSharedPtr<FJsonObject>* Msg = nullptr;
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root || !Root->TryGetStringField(TEXT("topic"), Topic) || !Root->TryGetObjectField(TEXT("msg"), Msg))
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (Topic == CELLORos::StatusTopic)
	{
		LastStatus = Now;
		return;
	}
	if (Topic == CELLORos::SimCommandTopic)
	{
		// pause, resume, speed 30, camera cells 등. 웹 명령(sim.pause 등)과 같은 함수를 부른다.
		FString Data;
		(*Msg)->TryGetStringField(TEXT("data"), Data);
		TArray<FString> Words;
		Data.TrimStartAndEnd().ParseIntoArrayWS(Words);
		if (!Factory || Words.IsEmpty())
		{
			return;
		}
		if (Words[0] == TEXT("pause") || Words[0] == TEXT("resume"))
		{
			Factory->SetPaused(Words[0] == TEXT("pause"));
		}
		else if (Words[0] == TEXT("speed") && Words.Num() > 1)
		{
			Factory->SetSpeed(FCString::Atof(*Words[1]));
		}
		else if (Words[0] == TEXT("camera") && Words.Num() > 1)
		{
			// camera overview | inbound | cells | outbound | top | free
			Factory->SetCameraPreset(Words[1] == TEXT("free") ? NAME_None : FName(*Words[1]));
		}
		else if (Words[0] == TEXT("view") && Words.Num() > 5)
		{
			// view x y z yaw pitch (cm, 도. Unreal 좌표)
			Factory->SetFreeCamera(FVector(FCString::Atod(*Words[1]), FCString::Atod(*Words[2]), FCString::Atod(*Words[3])), FCString::Atod(*Words[4]), FCString::Atod(*Words[5]));
		}
		else if (Words[0] == TEXT("shot") && Words.Num() > 1)
		{
			// shot 이름 → Saved/Screenshots/이름.png
			FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Screenshots"), FPaths::GetBaseFilename(Words[1]) + TEXT(".png")), false, false);
		}
		UE_LOG(LogCELLORos, Log, TEXT("ROS 2 명령: %s"), *Data);
		return;
	}
	TArray<FVector> Loc;
	TArray<FQuat> Rot;
	double Stamp = -1.0;
	if (!CELLORos::ReadPoses(*Msg, Loc, Rot, Stamp))
	{
		return;
	}
	const bool bAgv = Topic == CELLORos::AgvCmdTopic;
	TArray<FPose>& Cmd = bAgv ? AgvCmd : ArmCmd;
	Cmd.SetNum(Loc.Num());
	for (int32 Index = 0; Index < Loc.Num(); ++Index)
	{
		Cmd[Index].Loc = Loc[Index];
		Cmd[Index].Rot = Rot[Index];
	}
	(bAgv ? bAgvCmdNew : bArmCmdNew) = true;
	bArmCmd |= !bAgv;
	++Received;
	if (Stamp >= 0.0)
	{
		Latency.Add((Now - StartSeconds - Stamp) * 1000.0);
	}
}

bool ACELLORosBridge::ResolveArm(FArm& Arm) const
{
	if (Arm.Arm.IsValid() && Arm.Tool.IsValid())
	{
		return true;
	}
	// 셀 블루프린트가 BeginPlay에서 팔을 찾아 변수에 넣는다. 그 전에는 비어 있다.
	AActor* Work = Arm.Work.Get();
	AActor* ArmActor = Cast<AActor>(CELLORos::GetObject(Work, Arm.ArmName));
	USceneComponent* Tool = Cast<USceneComponent>(CELLORos::GetObject(Work, Arm.ToolName));
	if (!ArmActor || !Tool)
	{
		return false;
	}
	Arm.Arm = ArmActor;
	Arm.Tool = Tool;
	// 팔(과 그 애니메이션)은 이 액터가 명령을 적용한 다음에 돌아야 그 프레임에 반영된다.
	ArmActor->AddTickPrerequisiteActor(const_cast<ACELLORosBridge*>(this));
	for (UActorComponent* Component : ArmActor->GetComponents())
	{
		Component->AddTickPrerequisiteActor(const_cast<ACELLORosBridge*>(this));
	}
	return true;
}

void ACELLORosBridge::ReadArmSetpoints()
{
	for (FArm& Arm : Arms)
	{
		if (!ResolveArm(Arm))
		{
			continue;
		}
		const USceneComponent* Tool = Arm.Tool.Get();
		const FVector Loc = Tool->GetComponentLocation();
		const FQuat Rot = Tool->GetComponentQuat();
		// 셀 블루프린트는 작업 중일 때만 자세를 쓴다. 쓰지 않은 프레임에는 공구가 지난 프레임에 적용한 명령 자리에
		// 그대로 있으므로, 그 값을 새 목표로 읽지 않는다.
		const bool bWritten = !Arm.bApplied || CELLORos::GetBool(Arm.Work.Get(), TEXT("bRunning"))
			|| !Loc.Equals(Arm.Applied.Loc, 0.0) || !Rot.Equals(Arm.Applied.Rot, 0.0);
		if (bWritten)
		{
			Arm.Setpoint.Loc = Loc;
			Arm.Setpoint.Rot = Rot;
		}
	}
}

void ACELLORosBridge::ApplyAgvCmd()
{
	if (!bAgvCmdNew)
	{
		return;
	}
	bAgvCmdNew = false;
	for (int32 Index = 0; Index < FMath::Min(AgvCmd.Num(), Agvs.Num()); ++Index)
	{
		AActor* Agv = Agvs[Index];
		if (!Agv)
		{
			continue;
		}
		const FPose& Cmd = AgvCmd[Index];
		Agv->SetActorLocationAndRotation(FVector(Cmd.Loc.X, Cmd.Loc.Y, Agv->GetActorLocation().Z), FRotator(0.0, Cmd.Rot.Rotator().Yaw, 0.0));
		AgvError.Add(FVector::Dist2D(Cmd.Loc, AgvSetpoints[Index].Loc));
	}
}

void ACELLORosBridge::ApplyArmCmd()
{
	if (!bArmCmd)
	{
		return;
	}
	// 새 명령이 없는 프레임에도 마지막 명령을 다시 적용한다. 셀 블루프린트가 이번 틱에 목표를 팔에 직접 써 두었기 때문이다.
	for (int32 Index = 0; Index < FMath::Min(ArmCmd.Num(), Arms.Num()); ++Index)
	{
		FArm& Arm = Arms[Index];
		if (!Arm.Arm.IsValid() || !Arm.Tool.IsValid())
		{
			continue;
		}
		const FPose& Cmd = ArmCmd[Index];
		CELLORos::CallVector(Arm.Arm.Get(), TEXT("SetTargetLocation"), Cmd.Loc);
		Arm.Tool->SetWorldLocationAndRotation(Cmd.Loc, Cmd.Rot);
		// 다음 프레임에 "블루프린트가 새로 썼는가"를 비교할 값은 실제로 들어간 값이어야 한다.
		Arm.Applied.Loc = Arm.Tool->GetComponentLocation();
		Arm.Applied.Rot = Arm.Tool->GetComponentQuat();
		Arm.bApplied = true;
		if (bArmCmdNew)
		{
			ArmError.Add(FVector::Dist(Cmd.Loc, Arm.Setpoint.Loc));
		}
	}
	bArmCmdNew = false;
}

void ACELLORosBridge::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const double Now = FPlatformTime::Seconds();
	if (!bConnected && NextConnect > 0.0 && Now >= NextConnect)
	{
		Connect();
	}
	const bool bWasDriving = bDriving;
	bDriving = bConnected && Now - LastStatus < CELLORos::StatusSeconds;
	if (bDriving != bWasDriving)
	{
		UE_LOG(LogCELLORos, Log, TEXT("%s"), bDriving ? TEXT("ROS 2 제어 노드가 AGV와 로봇팔을 움직입니다") : TEXT("ROS 2 제어 노드 신호가 없어 직접 움직입니다"));
		// 예전 명령이 남아 있으면 다시 붙었을 때 로봇이 옛 자리로 튄다.
		bAgvCmdNew = false;
		bArmCmd = false;
		bArmCmdNew = false;
		for (FArm& Arm : Arms)
		{
			Arm.bApplied = false;
		}
	}

	ReadArmSetpoints();
	if (bConnected && Now - LastPublish >= CELLORos::PublishSeconds)
	{
		LastPublish = Now;
		TArray<FPose> ArmSetpoints;
		ArmSetpoints.Reserve(Arms.Num());
		for (const FArm& Arm : Arms)
		{
			ArmSetpoints.Add(Arm.Setpoint);
		}
		PublishPoses(CELLORos::AgvSetpointTopic, AgvSetpoints, Now - StartSeconds);
		PublishPoses(CELLORos::ArmSetpointTopic, ArmSetpoints, Now - StartSeconds);
	}
	if (bDriving)
	{
		ApplyAgvCmd();
		ApplyArmCmd();
	}
	if (Now >= NextStatLog)
	{
		NextStatLog = Now + CELLORos::StatLogSeconds;
		LogStats(TEXT("진행"));
	}
}

void ACELLORosBridge::LogStats(const TCHAR* When)
{
	int32 Found = 0;
	for (const FArm& Arm : Arms)
	{
		Found += Arm.Arm.IsValid() && Arm.Tool.IsValid();
		if (!Arm.Arm.IsValid() || !Arm.Tool.IsValid())
		{
			UE_LOG(LogCELLORos, Verbose, TEXT("%s: %s %s, %s %s"), *GetNameSafe(Arm.Work.Get()), *Arm.ArmName.ToString(), Arm.Arm.IsValid() ? TEXT("있음") : TEXT("없음"),
				*Arm.ToolName.ToString(), Arm.Tool.IsValid() ? TEXT("있음") : TEXT("없음"));
		}
	}
	UE_LOG(LogCELLORos, Log, TEXT("ROS 2 제어(%s): 보냄 %d, 받음 %d, 왕복 지연 평균 %.1f ms 최대 %.1f ms, AGV 오차 평균 %.2f cm 최대 %.2f cm, 팔 %d/%d대 끝 오차 평균 %.2f cm 최대 %.2f cm(%d번)"),
		When, Sent, Received, Latency.Mean(), Latency.Max, AgvError.Mean(), AgvError.Max, Found, Arms.Num(), ArmError.Mean(), ArmError.Max, ArmError.Count);
}
