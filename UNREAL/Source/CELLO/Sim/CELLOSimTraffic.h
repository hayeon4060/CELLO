#pragma once

#include "CoreMinimal.h"

/** Reserves an uninterrupted trip before departure, so an AGV never stops in a junction. */
class FCELLOSimTraffic
{
public:
	double Reserve(const TArray<FString>& Path, const TArray<double>& Offsets,
		double Now, double Duration, double StepSec, double ClearanceSec);

private:
	struct FInterval
	{
		double Start;
		double End;
	};
	TMap<FString, TArray<FInterval>> Occupied;
};
