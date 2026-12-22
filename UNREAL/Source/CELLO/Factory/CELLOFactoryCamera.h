// 공장 화면 카메라. 지붕 위에서 볼 때 정한 높이보다 위에 있는 것(지붕, 천장 구조물)을 그리지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CELLOFactoryCamera.generated.h"

class UCameraComponent;

/** ACameraActor를 물려받으면 엔진이 CalcCamera를 부르지 않아 NearClip을 넣을 수 없다. */
UCLASS(NotPlaceable)
class ACELLOFactoryCamera : public AActor
{
	GENERATED_BODY()

public:
	ACELLOFactoryCamera();

	virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;

	void SetFieldOfView(float Degrees);

	/** 카메라에서 이 거리(cm)보다 가까운 것은 그리지 않는다. 0이면 엔진 기본값. 액터를 숨기지 않으므로 되돌릴 것이 없다. */
	float NearClip = 0.f;

private:
	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;
};
