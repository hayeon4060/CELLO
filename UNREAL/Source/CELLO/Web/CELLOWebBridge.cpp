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
	UE_LOG(LogCELLOWeb, Log, TEXT("웹 명령 수신 준비 완료"));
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
		UE_LOG(LogCELLOWeb, Log, TEXT("웹 명령 %s 처리"), *Type);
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
		if (!Factory->SetCameraPreset(Name == TEXT("free") ? FName() : FName(*Name)))
		{
			return Fail(TEXT("BAD_MESSAGE"), FString::Printf(TEXT("모르는 시점 이름 %s"), *Name));
		}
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
			Speed = ACELLOFactoryRun::MaxTimeScale;
		}
		else if (!Payload.TryGetNumberField(TEXT("x"), Speed) || Speed < 1.0)
		{
			return Fail(TEXT("BAD_MESSAGE"), FString::Printf(TEXT("x는 1~%.0f 또는 \"max\""), ACELLOFactoryRun::MaxTimeScale));
		}
		Factory->SetSpeed(static_cast<float>(Speed));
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
	UFunction* Send = Input ? Input->FindFunction(TEXT("SendPixelStreaming2Response")) : nullptr;
	if (!Send)
	{
		return;
	}

	const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("reqId"), ReqId);
	if (!Code.IsEmpty())
	{
		Payload->SetStringField(TEXT("code"), Code);
		Payload->SetStringField(TEXT("message"), Message);
	}
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("type"), Code.IsEmpty() ? TEXT("ack") : TEXT("error"));
	Root->SetObjectField(TEXT("payload"), Payload);

	struct { FString Descriptor; } Params;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Params.Descriptor));
	Input->ProcessEvent(Send, &Params);
}
