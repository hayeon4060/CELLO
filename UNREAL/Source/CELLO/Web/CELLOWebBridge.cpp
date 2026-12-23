#include "CELLOWebBridge.h"

#include "Async/Async.h"
#include "Components/ActorComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UnrealType.h"
#include "../Factory/CELLOFactoryRun.h"

DEFINE_LOG_CATEGORY_STATIC(LogCELLOWeb, Log, All);

bool UCELLOWebBridge::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UCELLOWebBridge::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	TActorIterator<ACELLOFactoryRun> It(&InWorld);
	if (!It)
	{
		return;
	}
	Factory = *It;

	UClass* InputClass = FindObject<UClass>(nullptr, TEXT("/Script/PixelStreaming2.PixelStreaming2Input"));
	const FMulticastDelegateProperty* Event = InputClass ? FindFProperty<FMulticastDelegateProperty>(InputClass, TEXT("OnInputEvent")) : nullptr;
	if (!Event)
	{
		UE_LOG(LogCELLOWeb, Warning, TEXT("Pixel Streaming 2 입력 컴포넌트를 찾지 못해 웹 명령을 받지 않는다(플러그인이 꺼져 있는지 확인)"));
		return;
	}

	// 엔진은 데이터 채널로 온 UI 입력을 월드에 있는 모든 입력 컴포넌트의 OnInputEvent로 보낸다.
	Input = NewObject<UActorComponent>(Factory, InputClass, TEXT("WebInput"));
	Input->RegisterComponent();
	FScriptDelegate Delegate;
	Delegate.BindUFunction(this, GET_FUNCTION_NAME_CHECKED(UCELLOWebBridge, OnWebMessage));
	Event->AddDelegate(MoveTemp(Delegate), Input);
	// 게임 시간은 배속·일시정지를 따라가므로 실제 시간으로 도는 타이머를 쓴다.
	StateTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UCELLOWebBridge::TickState), 0.25f);
	UE_LOG(LogCELLOWeb, Log, TEXT("웹 명령 수신 준비 완료"));
}

void UCELLOWebBridge::Deinitialize()
{
	FTSTicker::RemoveTicker(StateTicker);
	Super::Deinitialize();
}

bool UCELLOWebBridge::TickState(float DeltaSeconds)
{
	// 바뀌면 바로, 그대로여도 1초마다 보낸다. 나중에 붙은 화면이나 레벨을 다시 연 뒤에도 1초 안에 맞는다.
	if (IsValid(Factory) && (Factory->IsFastForward() != bSentFast || FPlatformTime::Seconds() - StateSentAt >= 1.0))
	{
		SendState();
	}
	return true;
}

void UCELLOWebBridge::SendState()
{
	bSentFast = Factory->IsFastForward();
	StateSentAt = FPlatformTime::Seconds();
	const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("fastForward"), bSentFast);
	Send(TEXT("sim.state"), Payload);
}

void UCELLOWebBridge::OnWebMessage(const FString& Descriptor)
{
	if (!IsInGameThread())
	{
		AsyncTask(ENamedThreads::GameThread, [Weak = TWeakObjectPtr<UCELLOWebBridge>(this), Descriptor]()
		{
			if (UCELLOWebBridge* Self = Weak.Get())
			{
				Self->OnWebMessage(Descriptor);
			}
		});
		return;
	}

	FString Type;
	FString ReqId;
	FString Code;
	FString Message;
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Descriptor), Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("type"), Type))
	{
		Code = TEXT("BAD_MESSAGE");
		Message = TEXT("JSON이 아니거나 type이 없음");
	}
	else
	{
		Root->TryGetStringField(TEXT("reqId"), ReqId);
		const TSharedPtr<FJsonObject>* Payload = nullptr;
		Root->TryGetObjectField(TEXT("payload"), Payload);
		HandleCommand(Type, Payload ? **Payload : FJsonObject(), Code, Message);
	}

	if (Code.IsEmpty())
	{
		// 시점 끌기는 한 번 끌 때 수십 개가 온다. 로그는 다른 명령만 남긴다.
		if (Type != TEXT("camera.move") && Type != TEXT("camera.pan"))
		{
			UE_LOG(LogCELLOWeb, Log, TEXT("웹 명령 %s 처리"), *Type);
		}
	}
	else
	{
		UE_LOG(LogCELLOWeb, Warning, TEXT("웹 명령 실패 %s: %s (%s)"), *Code, *Message, *Descriptor.Left(200));
	}
	if (!ReqId.IsEmpty())
	{
		Reply(ReqId, Code, Message);
	}
}

bool UCELLOWebBridge::HandleCommand(const FString& Type, const FJsonObject& Payload, FString& OutCode, FString& OutMessage)
{
	auto Fail = [&OutCode, &OutMessage](const TCHAR* Code, const FString& Message)
	{
		OutCode = Code;
		OutMessage = Message;
		return false;
	};

	if (!IsValid(Factory))
	{
		return Fail(TEXT("NOT_ALLOWED"), TEXT("공장 화면이 없음"));
	}
	if (Type == TEXT("camera.preset"))
	{
		FString Name;
		if (!Payload.TryGetStringField(TEXT("name"), Name) || Name.IsEmpty())
		{
			return Fail(TEXT("BAD_MESSAGE"), TEXT("name이 없음"));
		}
		if (!Factory->SetCameraPreset(FName(*Name)))
		{
			return Fail(TEXT("BAD_MESSAGE"), FString::Printf(TEXT("모르는 시점 이름 %s"), *Name));
		}
		return true;
	}
	if (Type == TEXT("camera.free"))
	{
		// 지금 보는 자리에서 자유 시점으로 바꾼다.
		Factory->SetCameraPreset(NAME_None);
		return true;
	}
	if (Type == TEXT("camera.move"))
	{
		// 자유 시점 옮기기. forward·right·up은 카메라 높이의 배수, yaw·pitch는 도. 없는 값은 0이다.
		auto Number = [&Payload](const TCHAR* Name)
		{
			double Value = 0.0;
			Payload.TryGetNumberField(Name, Value);
			return FMath::IsFinite(Value) ? Value : 0.0;
		};
		const FVector Move = FVector(Number(TEXT("forward")), Number(TEXT("right")), Number(TEXT("up"))).GetClampedToMaxSize(2.0);
		Factory->MoveFreeCamera(Move, FMath::Clamp(Number(TEXT("yaw")), -90.0, 90.0), FMath::Clamp(Number(TEXT("pitch")), -90.0, 90.0));
		return true;
	}
	if (Type == TEXT("camera.pan"))
	{
		// 위에서 보기를 그대로 둔 채 옮기기. x·y는 화면 폭·높이의 배수, zoom은 0보다 크면 확대. 없는 값은 0이다.
		auto Number = [&Payload](const TCHAR* Name)
		{
			double Value = 0.0;
			Payload.TryGetNumberField(Name, Value);
			return FMath::IsFinite(Value) ? FMath::Clamp(Value, -2.0, 2.0) : 0.0;
		};
		Factory->MoveTopCamera(FVector2D(Number(TEXT("x")), Number(TEXT("y"))), Number(TEXT("zoom")));
		return true;
	}
	if (Type == TEXT("camera.set"))
	{
		// 자유 시점을 정한 자리로. x·y·z는 cm, yaw·pitch는 도(pitch -90이 바로 아래).
		double X = 0.0, Y = 0.0, Z = 0.0, Yaw = 0.0, Pitch = 0.0;
		if (!Payload.TryGetNumberField(TEXT("x"), X) || !Payload.TryGetNumberField(TEXT("y"), Y) || !Payload.TryGetNumberField(TEXT("z"), Z))
		{
			return Fail(TEXT("BAD_MESSAGE"), TEXT("x, y, z(cm)가 필요합니다"));
		}
		Payload.TryGetNumberField(TEXT("yaw"), Yaw);
		Payload.TryGetNumberField(TEXT("pitch"), Pitch);
		Factory->SetFreeCamera(FVector(X, Y, Z), Yaw, Pitch);
		return true;
	}
	if (Type == TEXT("sim.pause") || Type == TEXT("sim.resume"))
	{
		Factory->SetPaused(Type == TEXT("sim.pause"));
		return true;
	}
	if (Type == TEXT("sim.speed"))
	{
		double Speed = 0.0;
		FString Text;
		if (Payload.TryGetStringField(TEXT("x"), Text) && Text == TEXT("max"))
		{
			Speed = 1200.0;
		}
		else if (!Payload.TryGetNumberField(TEXT("x"), Speed) || Speed < 1.0)
		{
			return Fail(TEXT("BAD_MESSAGE"), TEXT("x는 1~1200 또는 \"max\""));
		}
		Factory->SetSpeed(static_cast<float>(Speed));
		return true;
	}
	if (Type == TEXT("sim.fastForward"))
	{
		bool bOn = false;
		if (!Payload.TryGetBoolField(TEXT("on"), bOn))
		{
			return Fail(TEXT("BAD_MESSAGE"), TEXT("on(true 또는 false)이 필요합니다"));
		}
		Factory->SetFastForward(bOn);
		SendState();
		if (Factory->IsFastForward() != bOn)
		{
			return Fail(TEXT("NOT_ALLOWED"), TEXT("이 실행에서는 빨리 감기를 켤 수 없습니다"));
		}
		return true;
	}
	if (Type == TEXT("operation.start"))
	{
		return Fail(TEXT("NOT_ALLOWED"), TEXT("operation.start는 아직 받지 않음"));
	}
	return Fail(TEXT("UNKNOWN_TYPE"), Type);
}

void UCELLOWebBridge::Reply(const FString& ReqId, const FString& Code, const FString& Message)
{
	const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("reqId"), ReqId);
	if (!Code.IsEmpty())
	{
		Payload->SetStringField(TEXT("code"), Code);
		Payload->SetStringField(TEXT("message"), Message);
	}
	Send(Code.IsEmpty() ? TEXT("ack") : TEXT("error"), Payload);
}

void UCELLOWebBridge::Send(const FString& Type, const TSharedRef<FJsonObject>& Payload)
{
	UFunction* Function = IsValid(Input) ? Input->FindFunction(TEXT("SendPixelStreaming2Response")) : nullptr;
	if (!Function)
	{
		return;
	}

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("type"), Type);
	Root->SetObjectField(TEXT("payload"), Payload);

	struct { FString Descriptor; } Params;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Params.Descriptor));
	Input->ProcessEvent(Function, &Params);
}
