#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "CELLORunFeed.generated.h"

class IWebSocket;

/**
 * 서버의 실행 변경 알림(STOMP /topic/runs/active)을 받는다. 무엇을 돌릴지는 받은 쪽이 /runs/active로 확인한다.
 * 서버의 실행을 따라갈 때(-CELLOMesUrl만 주고 -CELLORunId는 안 줄 때) 만들어진다. -CELLORunFeed=poll이면 끄고 2초마다 확인한다.
 * 이 연결의 신호가 서버의 "Unreal 연결됨" 표시(unrealSilentSec)도 된다.
 * 게임 인스턴스에 두어 레벨을 다시 열어도 연결이 남는다.
 */
UCLASS()
class UCELLORunFeed : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 구독까지 마친 연결이 있다. */
	bool IsConnected() const { return bConnected; }

	/** 실행이 바뀌었거나, 다시 연결돼 그동안 바뀌었을 수 있다. */
	FSimpleMulticastDelegate OnActiveChanged;

private:
	bool Tick(float DeltaSeconds);
	void Connect();
	void DropSocket();
	void OnLost(const FString& Reason);
	void OnFrame(const FString& Frame);
	/** STOMP 프레임은 0 바이트로 끝나야 해서 글자 수를 직접 세어 보낸다. */
	void SendFrame(const FString& Frame);

	/** http://서버:8080/api 를 ws://서버:8080/ws 로 바꾼 주소 */
	FString Url;
	TSharedPtr<IWebSocket> Socket;
	FTSTicker::FDelegateHandle TickHandle;
	FDelegateHandle LoadHandle;
	bool bConnected = false;
	/** 구독이 서버에 등록되는 사이에 바뀐 실행까지 잡으려고 연결 뒤 한 번 더 알리는 시각 */
	double NextRecheck = 0.0;
	double NextBeat = 0.0;
	double NextConnect = 0.0;
	double LastReceived = 0.0;
};
