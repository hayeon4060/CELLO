#include "CELLOStreamGuard.h"

#include "HAL/IConsoleManager.h"
#include "HttpModule.h"
#include "IPixelStreaming2Module.h"
#include "IPixelStreaming2Streamer.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogCELLOStream, Log, All);

namespace CELLOStreamGuard
{
	constexpr float DefaultRetrySeconds = 5.f;
	constexpr float ProbeTimeoutSeconds = 3.f;
	const TCHAR* ReconnectCVar = TEXT("PixelStreaming2.SignalingReconnectInterval");

	float RetrySeconds()
	{
		float Seconds = DefaultRetrySeconds;
		FParse::Value(FCommandLine::Get(), TEXT("CELLOStreamRetry="), Seconds);
		return Seconds;
	}

	/** ws://서버:8888/길 을 http://서버:8888/ 로 바꾼다. 중계 서버는 웹소켓이 아닌 요청에 426으로 답하므로, 답이 오면 닿는 것이다. */
	FString ProbeUrl(const FString& StreamUrl)
	{
		FString Rest;
		FString Scheme = TEXT("http://");
		if (StreamUrl.StartsWith(TEXT("wss://")))
		{
			Scheme = TEXT("https://");
			Rest = StreamUrl.RightChop(6);
		}
		else if (StreamUrl.StartsWith(TEXT("ws://")))
		{
			Rest = StreamUrl.RightChop(5);
		}
		else
		{
			return FString();
		}

		int32 Slash = INDEX_NONE;
		if (Rest.FindChar(TEXT('/'), Slash))
		{
			Rest.LeftInline(Slash);
		}
		return Rest.IsEmpty() ? FString() : Scheme + Rest + TEXT("/");
	}

	TSharedPtr<IPixelStreaming2Streamer> DefaultStreamer()
	{
		if (!IPixelStreaming2Module::IsAvailable())
		{
			return nullptr;
		}
		IPixelStreaming2Module& Module = IPixelStreaming2Module::Get();
		return Module.IsReady() ? Module.FindStreamer(Module.GetDefaultStreamerID()) : nullptr;
	}
}

bool UCELLOStreamGuard::ShouldCreateSubsystem(UObject* Outer) const
{
	return !GIsEditor && !IsRunningCommandlet() && !IsRunningDedicatedServer() && CELLOStreamGuard::RetrySeconds() > 0.f;
}

void UCELLOStreamGuard::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 엔진의 자동 재연결을 끈다. 실행 인자로 준 값보다 앞서야 해서 콘솔 우선순위로 넣는다.
	IConsoleVariable* Interval = IConsoleManager::Get().FindConsoleVariable(CELLOStreamGuard::ReconnectCVar);
	if (!Interval)
	{
		UE_LOG(LogCELLOStream, Log, TEXT("Pixel Streaming 2가 없어 재연결을 맡지 않습니다"));
		return;
	}
	Interval->Set(0.f, ECVF_SetByConsole);
	bOwnsReconnect = Interval->GetFloat() <= 0.f;
	if (!bOwnsReconnect)
	{
		UE_LOG(LogCELLOStream, Warning, TEXT("엔진의 자동 재연결을 끄지 못했습니다(%s=%.1f). 재연결을 맡지 않습니다"),
			CELLOStreamGuard::ReconnectCVar, Interval->GetFloat());
		return;
	}

	const float Seconds = CELLOStreamGuard::RetrySeconds();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UCELLOStreamGuard::Tick), Seconds);
	UE_LOG(LogCELLOStream, Log, TEXT("영상 중계 재연결을 맡습니다. 끊기면 %.0f초마다 서버가 닿는지 확인하고, 닿을 때만 다시 연결합니다"), Seconds);
}

void UCELLOStreamGuard::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	Super::Deinitialize();
}

bool UCELLOStreamGuard::Tick(float DeltaSeconds)
{
	if (bProbing || IsEngineExitRequested())
	{
		return true;
	}

	const TSharedPtr<IPixelStreaming2Streamer> Streamer = CELLOStreamGuard::DefaultStreamer();
	if (!Streamer)
	{
		return true;
	}

	if (Streamer->IsStreaming())
	{
		if (bDownLogged || bRetryLogged)
		{
			UE_LOG(LogCELLOStream, Log, TEXT("영상 중계 서버에 다시 연결했습니다(확인 %d번)"), ProbeCount);
			bDownLogged = false;
			bRetryLogged = false;
			ProbeCount = 0;
		}
		return true;
	}

	const FString StreamUrl = Streamer->GetConnectionURL();
	if (!StreamUrl.IsEmpty())
	{
		Probe(StreamUrl);
	}
	return true;
}

void UCELLOStreamGuard::Probe(const FString& StreamUrl)
{
	const FString Url = CELLOStreamGuard::ProbeUrl(StreamUrl);
	if (Url.IsEmpty())
	{
		// 주소를 읽지 못하면 물어볼 수 없으니 바로 연결을 시도한다(엔진 방식과 같다)
		OnProbed(true, StreamUrl);
		return;
	}

	bProbing = true;
	++ProbeCount;
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Url);
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(CELLOStreamGuard::ProbeTimeoutSeconds);
	Request->OnProcessRequestComplete().BindWeakLambda(this,
		[this, StreamUrl](FHttpRequestPtr, FHttpResponsePtr Response, bool)
		{
			bProbing = false;
			// 어떤 답이든(426 포함) 오면 서버가 떠 있는 것이다
			OnProbed(Response.IsValid() && Response->GetResponseCode() > 0, StreamUrl);
		});
	Request->ProcessRequest();
}

void UCELLOStreamGuard::OnProbed(bool bReachable, const FString& StreamUrl)
{
	if (!bReachable)
	{
		if (!bDownLogged)
		{
			UE_LOG(LogCELLOStream, Warning, TEXT("영상 중계 서버(%s)에 닿지 않습니다. 닿을 때까지 연결을 시도하지 않고 기다립니다"), *StreamUrl);
			bDownLogged = true;
		}
		bRetryLogged = false;
		return;
	}

	const TSharedPtr<IPixelStreaming2Streamer> Streamer = CELLOStreamGuard::DefaultStreamer();
	if (!Streamer || Streamer->IsStreaming())
	{
		return;
	}
	if (!bRetryLogged)
	{
		UE_LOG(LogCELLOStream, Log, TEXT("영상 중계 연결이 끊겨 있고 서버(%s)는 닿습니다. 다시 연결합니다"), *StreamUrl);
		bRetryLogged = true;
	}
	Streamer->StartStreaming();
}
