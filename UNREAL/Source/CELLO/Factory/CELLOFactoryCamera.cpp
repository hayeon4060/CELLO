#include "CELLOFactoryCamera.h"

#include "Camera/CameraComponent.h"

ACELLOFactoryCamera::ACELLOFactoryCamera()
{
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetConstraintAspectRatio(false);
	RootComponent = Camera;
}

void ACELLOFactoryCamera::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime, OutResult);
	if (NearClip > 0.f)
	{
		OutResult.PerspectiveNearClipPlane = NearClip;
	}
}

void ACELLOFactoryCamera::SetFieldOfView(float Degrees)
{
	Camera->SetFieldOfView(Degrees);
}
