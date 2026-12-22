#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "CELLOStompProbe.generated.h"

class IWebSocket;

/**
 * 시험용: 서버 알림을 받을 STOMP 연결이 이 엔진에서 되는지 확인한다. 공장 실행에는 관여하지 않는다.
 * -CELLOStompProbe=ws://<시험 PC>:8099/ws 를 줄 때만 만들어진다. 결과는 로그(LogCELLOStompProbe)와 시험 서버 화면에 나온다.
 * 게임 인스턴스에 두어 레벨을 다시 열어도 연결이 남는지 본다. -CELLOStompProbeReloads=5 면 15초마다 레벨을 5번 다시 연다.
 */
UCLASS()
class UCELLOStompProbe : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	bool Tick(float DeltaSeconds);
	void Connect();
	void DropSocket();
	void OnLost(const FString& Reason);
	void OnFrame(const FString& Frame);
	/** STOMP 프레임은 0 바이트로 끝나야 해서 글자 수를 직접 세어 보낸다. */
	void SendFrame(const FString& Frame);
	/** 로그에 남기고, 연결돼 있으면 시험 서버에도 보낸다. */
	void Report(const FString& Text);
	void OnPreLoadMap(const FString& MapName);
	void OnPostLoadMap(UWorld* World);

	FString Url;
	TSharedPtr<IWebSocket> Socket;
	FTSTicker::FDelegateHandle TickHandle;
	bool bConnected = false;
	int32 ConnectCount = 0;
	int32 LostCount = 0;
	int32 ReloadsLeft = 0;
	int32 ReloadCount = 0;
	double NextBeat = 0.0;
	double NextConnect = 0.0;
	double NextReload = 0.0;
	double LastReceived = 0.0;
	double LoadStart = 0.0;
};
