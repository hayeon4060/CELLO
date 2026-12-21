// 웹(Pixel Streaming 데이터 채널)에서 온 명령을 받아 공장 화면(ACELLOFactoryRun)에 넘긴다.
// 형식은 docs/06 6.1절: { "type": "camera.preset", "payload": { "name": "overview" }, "reqId": "a1" }
// 받는 명령: camera.preset, sim.pause, sim.resume, sim.speed. reqId가 있으면 ack 또는 error로 답한다.
// 레벨에 ACELLOFactoryRun이 없으면 아무것도 하지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CELLOWebBridge.generated.h"

class ACELLOFactoryRun;
class FJsonObject;
class UActorComponent;

UCLASS()
class UCELLOWebBridge : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	UFUNCTION()
	void OnWebMessage(const FString& Descriptor);

	/** 실패하면 false. OutCode는 docs/06 6.4절의 오류 코드다. */
	bool HandleCommand(const FString& Type, const FJsonObject& Payload, FString& OutCode, FString& OutMessage);
	void Reply(const FString& ReqId, const FString& Code, const FString& Message);

	UPROPERTY()
	TObjectPtr<ACELLOFactoryRun> Factory;

	/** 엔진의 UPixelStreaming2Input. 엔진이 이 클래스를 모듈 밖으로 내보내지 않아서 이름으로 찾아 쓴다. */
	UPROPERTY()
	TObjectPtr<UActorComponent> Input;
};
