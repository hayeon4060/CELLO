#include "CELLOSimMulti.h"

int32 FCELLOSimMulti::AddFactory(const FString& Name, const FCELLOSimInput& Input, FString& OutError)
{
	if (Factories.IsEmpty())
	{
		StepSec = Input.StepSec;
	}
	else if (!FMath::IsNearlyEqual(StepSec, Input.StepSec))
	{
		OutError = FString::Printf(TEXT("%s: stepSec이 다릅니다 (%.3f, 기준 %.3f)"), *Name, Input.StepSec, StepSec);
		return INDEX_NONE;
	}
	Factories.Add(MakeUnique<FCELLOSimCore>(Input));
	Names.Add(Name);
	return Factories.Num() - 1;
}

void FCELLOSimMulti::Step()
{
	for (const TUniquePtr<FCELLOSimCore>& Factory : Factories)
	{
		if (!Factory->IsSettled())
		{
			Factory->Step();
		}
	}
	Now += StepSec;
}

bool FCELLOSimMulti::IsFinished() const
{
	for (const TUniquePtr<FCELLOSimCore>& Factory : Factories)
	{
		if (!Factory->IsSettled())
		{
			return false;
		}
	}
	return true;
}

bool FCELLOSimMulti::RunToEnd(double MaxTime)
{
	while (!IsFinished() && Now <= MaxTime)
	{
		Step();
	}
	return IsFinished();
}
