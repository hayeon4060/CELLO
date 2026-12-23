#include "CELLORunFeed.h"

#include "HAL/PlatformTime.h"
#include "IWebSocket.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "UObject/UObjectGlobals.h"
#include "WebSocketsModule.h"

DEFINE_LOG_CATEGORY_STATIC(LogCELLORunFeed, Log, All);

namespace CELLORunFeed
{
	constexpr double BeatSeconds = 3.0;       // 연결 확인 신호를 보내는 간격. 웹은 10초 넘게 없으면 연결이 안 된 것으로 본다
	constexpr double ServerBeatSeconds = 5.0; // 서버가 신호를 보내는 간격(RealtimeConfig)
	constexpr double SilentSeconds = 12.0;    // 이만큼 아무것도 못 받으면 끊긴 것으로 본다
	constexpr double RetrySeconds = 1.0;
	constexpr double RecheckSeconds = 1.0;
}

bool UCELLORunFeed::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Mode, MesUrl, RunId;
	FParse::Value(FCommandLine::Get(), TEXT("CELLORunFeed="), Mode);
	return Mode != TEXT("poll") && FParse::Value(FCommandLine::Get(), TEXT("CELLOMesUrl="), MesUrl)
		&& !FParse::Value(FCommandLine::Get(), TEXT("CELLORunId="), RunId);
}

void UCELLORunFeed::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FParse::Value(FCommandLine::Get(), TEXT("CELLOMesUrl="), Url);
	Url.RemoveFromEnd(TEXT("/"));
	Url.RemoveFromEnd(TEXT("/api"));
	Url = Url.Replace(TEXT("http"), TEXT("ws")) + TEXT("/ws");
	FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));
	// 레벨을 여는 동안은 틱이 멈춘다. 그 시간을 무응답으로 세지 않는다.
	LoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddWeakLambda(this, [this](UWorld*) { LastReceived = FPlatformTime::Seconds(); });
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UCELLORunFeed::Tick));
	Connect();
}

void UCELLORunFeed::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(LoadHandle);
	DropSocket();
	Super::Deinitialize();
}

void UCELLORunFeed::DropSocket()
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

void UCELLORunFeed::Connect()
{
	DropSocket(); // 앞 연결이 늦게 보내는 닫힘 알림이 새 연결을 끊지 않게 한다
	NextConnect = 0.0;
	NextRecheck = 0.0;
	LastReceived = FPlatformTime::Seconds();
	Socket = FWebSocketsModule::Get().CreateWebSocket(Url, TEXT("v12.stomp"));
	Socket->OnConnected().AddWeakLambda(this, [this]()
	{
		// x-cello-client로 웹과 구분한다. 서버는 이 연결의 신호만 Unreal 연결로 센다.
		SendFrame(FString::Printf(TEXT("CONNECT\naccept-version:1.2\nhost:cello\nx-cello-client:unreal\nheart-beat:%d,%d\n\n"),
			static_cast<int32>(CELLORunFeed::BeatSeconds * 1000.0), static_cast<int32>(CELLORunFeed::ServerBeatSeconds * 1000.0)));
	});
	Socket->OnConnectionError().AddWeakLambda(this, [this](const FString& Error) { OnLost(TEXT("연결 실패: ") + Error); });
	Socket->OnClosed().AddWeakLambda(this, [this](int32 Code, const FString& Reason, bool bClean)
	{
		OnLost(FString::Printf(TEXT("닫힘 %d %s"), Code, *Reason));
	});
	Socket->OnMessage().AddWeakLambda(this, [this](const FString& Message) { OnFrame(Message); });
	Socket->Connect();
}

void UCELLORunFeed::OnLost(const FString& Reason)
{
	if (NextConnect > 0.0)
	{
		return; // 이미 다시 연결하기로 했다
	}
	bConnected = false;
	NextConnect = FPlatformTime::Seconds() + CELLORunFeed::RetrySeconds;
	UE_LOG(LogCELLORunFeed, Warning, TEXT("실행 변경 알림이 끊겼습니다(%s). 다시 연결할 때까지 2초마다 확인합니다"), *Reason);
	OnActiveChanged.Broadcast(); // 끊기며 놓쳤을 수 있다. 확인 간격도 이때부터 2초로 돌아간다
}

void UCELLORunFeed::OnFrame(const FString& Frame)
{
	LastReceived = FPlatformTime::Seconds();
	if (Frame.StartsWith(TEXT("CONNECTED")))
	{
		SendFrame(TEXT("SUBSCRIBE\nid:0\ndestination:/topic/runs/active\n\n"));
		bConnected = true;
		NextBeat = LastReceived;
		NextRecheck = LastReceived + CELLORunFeed::RecheckSeconds;
		UE_LOG(LogCELLORunFeed, Log, TEXT("실행 변경 알림을 받습니다(%s)"), *Url);
		OnActiveChanged.Broadcast();
	}
	else if (Frame.StartsWith(TEXT("MESSAGE")))
	{
		UE_LOG(LogCELLORunFeed, Log, TEXT("실행 변경 알림 받음"));
		OnActiveChanged.Broadcast();
	}
	else if (Frame.StartsWith(TEXT("ERROR")))
	{
		OnLost(TEXT("서버 오류: ") + Frame);
	}
}

void UCELLORunFeed::SendFrame(const FString& Frame)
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

bool UCELLORunFeed::Tick(float DeltaSeconds)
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
	if (Time - LastReceived > CELLORunFeed::SilentSeconds)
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
		NextBeat = Time + CELLORunFeed::BeatSeconds;
		const uint8 Beat = '\n';
		Socket->Send(&Beat, 1, false);
	}
	if (NextRecheck > 0.0 && Time >= NextRecheck)
	{
		NextRecheck = 0.0;
		OnActiveChanged.Broadcast();
	}
	return true;
}
