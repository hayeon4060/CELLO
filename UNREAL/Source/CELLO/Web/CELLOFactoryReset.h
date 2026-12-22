// 웹이 켜 둔 Unreal(-CELLORunId=WAIT)에서 F10을 누르면 맵을 새로 연다. 프로그램을 끄지 않고 다음 안을 받기 위해서다.
// 웹에서는 MES/frontend/src/stream.js의 resetFactory가 이 키를 보낸다. 그 밖의 실행에서는 만들어지지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CELLOFactoryReset.generated.h"

UCLASS()
class UCELLOFactoryReset : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
};
