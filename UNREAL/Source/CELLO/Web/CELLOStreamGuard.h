#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "CELLOStreamGuard.generated.h"

/**
 * 영상 중계(시그널링) 서버와 끊겼을 때의 재연결을 엔진 대신 맡는다.
 *
 * 엔진의 Pixel Streaming 2는 끊기면 2초마다 횟수 제한 없이 다시 붙으려 하고, 시도할 때마다 프레임 캡처기를
 * 잠금 없이 비웠다가 새로 만든다(FVideoCapturer::CreateFrameCapturer). 그 사이에 렌더 쪽에서 프레임이 들어오면
 * 빈 포인터를 써서 꺼진다(SharedPointer.h의 IsValid 단언). 오래 끊겨 있을수록 그 틈이 쌓인다.
 *
 * 그래서 엔진의 자동 재연결을 끄고(PixelStreaming2.SignalingReconnectInterval=0), 서버가 닿는지 먼저 물어본 뒤
 * 닿을 때만 다시 연결한다. 끊긴 동안에는 캡처기를 건드리지 않는다.
 *
 * -game으로 켰을 때만 만들어진다. -CELLOStreamRetry=초 로 확인 간격을 바꾸고, 0이면 끄고 엔진 방식 그대로 둔다.
 */
UCLASS()
class UCELLOStreamGuard : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	bool Tick(float DeltaSeconds);
	/** 서버에 닿는지 묻는다. 닿으면 다시 연결한다. */
	void Probe(const FString& StreamUrl);
	void OnProbed(bool bReachable, const FString& StreamUrl);

	FTSTicker::FDelegateHandle TickHandle;
	/** 엔진의 자동 재연결을 끄는 데 성공했다. 못 껐으면 아무것도 하지 않는다. */
	bool bOwnsReconnect = false;
	bool bProbing = false;
	/** 서버에 닿지 않는다고 이미 기록했다(같은 글을 되풀이하지 않으려고). */
	bool bDownLogged = false;
	/** 다시 연결한다고 이미 기록했다. */
	bool bRetryLogged = false;
	int32 ProbeCount = 0;
};
