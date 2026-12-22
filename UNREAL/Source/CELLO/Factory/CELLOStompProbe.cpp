#include "CELLOStompProbe.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "IWebSocket.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "WebSocketsModule.h"

DEFINE_LOG_CATEGORY_STATIC(LogCELLOStompProbe, Log, All);

namespace
{
	constexpr double BeatSeconds = 3.0;   // 연결 확인 신호를 보내는 간격
	constexpr double SilentSeconds = 9.0; // 이만큼 아무것도 못 받으면 끊긴 것으로 본다
	constexpr double RetrySeconds = 1.0;
	constexpr double ReloadSeconds = 15.0;
}

bool UCELLOStompProbe::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Value;
	return FParse::Value(FCommandLine::Get(), TEXT("CELLOStompProbe="), Value);
}

void UCELLOStompProbe::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FParse::Value(FCommandLine::Get(), TEXT("CELLOStompProbe="), Url);
	FParse::Value(FCommandLine::Get(), TEXT("CELLOStompProbeReloads="), ReloadsLeft);
	FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));
	FCoreUObjectDelegates::PreLoadMap.AddUObject(this, &UCELLOStompProbe::OnPreLoadMap);
	FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UCELLOStompProbe::OnPostLoadMap);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UCELLOStompProbe::Tick));
	Connect();
}

void UCELLOStompProbe::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	FCoreUObjectDelegates::PreLoadMap.RemoveAll(this);
	FCoreUObjectDelegates::PostLoadMapWithWorld.RemoveAll(this);
	UE_LOG(LogCELLOStompProbe, Log, TEXT("끝: 연결 %d번, 끊김 %d번, 레벨 다시 열기 %d번"), ConnectCount, LostCount, ReloadCount);
	DropSocket();
	Super::Deinitialize();
}

void UCELLOStompProbe::DropSocket()
{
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

void UCELLOStompProbe::Connect()
{
	DropSocket(); // 앞 연결이 늦게 보내는 닫힘 알림이 새 연결을 끊지 않게 한다
	NextConnect = 0.0;
	LastReceived = FPlatformTime::Seconds();
	UE_LOG(LogCELLOStompProbe, Log, TEXT("%s 에 연결합니다"), *Url);
	Socket = FWebSocketsModule::Get().CreateWebSocket(Url, TEXT("v12.stomp"));
	Socket->OnConnected().AddWeakLambda(this, [this]()
	{
		SendFrame(FString::Printf(TEXT("CONNECT\naccept-version:1.2\nhost:cello\nheart-beat:%d,%d\n\n"),
			static_cast<int32>(BeatSeconds * 1000.0), static_cast<int32>(BeatSeconds * 1000.0)));
	});
	Socket->OnConnectionError().AddWeakLambda(this, [this](const FString& Error) { OnLost(TEXT("연결 실패: ") + Error); });
	Socket->OnClosed().AddWeakLambda(this, [this](int32 Code, const FString& Reason, bool bClean)
	{
		OnLost(FString::Printf(TEXT("닫힘 %d %s"), Code, *Reason));
	});
	Socket->OnMessage().AddWeakLambda(this, [this](const FString& Message) { OnFrame(Message); });
	Socket->Connect();
}

void UCELLOStompProbe::OnLost(const FString& Reason)
{
	if (NextConnect > 0.0)
	{
		return; // 이미 다시 연결하기로 했다
	}
	LostCount += bConnected ? 1 : 0;
	bConnected = false;
	NextConnect = FPlatformTime::Seconds() + RetrySeconds;
	UE_LOG(LogCELLOStompProbe, Warning, TEXT("연결이 없습니다(%s). %.0f초 뒤 다시 연결합니다"), *Reason, RetrySeconds);
}

void UCELLOStompProbe::OnFrame(const FString& Frame)
{
	LastReceived = FPlatformTime::Seconds();
	if (Frame.StartsWith(TEXT("CONNECTED")))
	{
		bConnected = true;
		++ConnectCount;
		NextBeat = LastReceived + BeatSeconds;
		if (ConnectCount == 1)
		{
			NextReload = LastReceived + ReloadSeconds;
		}
		SendFrame(TEXT("SUBSCRIBE\nid:0\ndestination:/topic/runs/active\n\n"));
		Report(FString::Printf(TEXT("STOMP 연결됨(%d번째)"), ConnectCount));
	}
	else if (Frame.StartsWith(TEXT("MESSAGE")))
	{
		int32 Body = Frame.Find(TEXT("\n\n"));
		Report(FString::Printf(TEXT("알림 받음 %s"), Body == INDEX_NONE ? TEXT("(본문 없음)") : *Frame.Mid(Body + 2)));
	}
	else if (Frame.StartsWith(TEXT("ERROR")))
	{
		UE_LOG(LogCELLOStompProbe, Error, TEXT("서버 오류: %s"), *Frame);
	}
}

void UCELLOStompProbe::SendFrame(const FString& Frame)
{
	if (!Socket || !Socket->IsConnected())
	{
		return;
	}
	const FTCHARToUTF8 Utf8(*Frame);
	TArray<uint8> Bytes(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	Bytes.Add(0);
	Socket->Send(Bytes.GetData(), Bytes.Num(), false);
}

void UCELLOStompProbe::Report(const FString& Text)
{
	UE_LOG(LogCELLOStompProbe, Log, TEXT("%s"), *Text);
	if (bConnected)
	{
		SendFrame(TEXT("SEND\ndestination:/app/probe\n\n") + Text);
	}
}

void UCELLOStompProbe::OnPreLoadMap(const FString& MapName)
{
	LoadStart = FPlatformTime::Seconds();
	Report(TEXT("레벨 열기 시작"));
}

void UCELLOStompProbe::OnPostLoadMap(UWorld* World)
{
	// 여는 동안 틱이 멈췄으므로 그 시간을 무응답으로 세지 않는다. 밀린 메시지는 다음 틱부터 들어온다.
	LastReceived = FPlatformTime::Seconds();
	Report(FString::Printf(TEXT("레벨 열기 끝 %.2f초, 소켓 %s"), LoadStart > 0.0 ? FPlatformTime::Seconds() - LoadStart : 0.0,
		Socket && Socket->IsConnected() ? TEXT("연결 유지") : TEXT("끊김")));
}

bool UCELLOStompProbe::Tick(float DeltaSeconds)
{
	const double Time = FPlatformTime::Seconds();
	if (NextConnect > 0.0)
	{
		if (Time >= NextConnect)
		{
			Connect();
		}
		return true;
	}
	if (Time - LastReceived > SilentSeconds)
	{
		OnLost(TEXT("신호 없음"));
		return true;
	}
	if (!bConnected)
	{
		return true;
	}
	if (Time >= NextBeat)
	{
		NextBeat = Time + BeatSeconds;
		const uint8 Beat = '\n';
		Socket->Send(&Beat, 1, false);
	}
	if (ReloadsLeft > 0 && Time >= NextReload)
	{
		--ReloadsLeft;
		++ReloadCount;
		NextReload = Time + ReloadSeconds;
		if (UWorld* World = GetGameInstance()->GetWorld())
		{
			UGameplayStatics::OpenLevel(World, FName(*UWorld::RemovePIEPrefix(World->GetOutermost()->GetName())));
		}
	}
	return true;
}
