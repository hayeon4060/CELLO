#include "CELLOSimTraffic.h"

double FCELLOSimTraffic::Reserve(const TArray<FString>& Path, const TArray<double>& Offsets,
	double Now, double Duration, double StepSec, double ClearanceSec)
{
	if (Path.Num() < 2 || Duration <= 0.0)
	{
		return Now;
	}
	check(Path.Num() == Offsets.Num() && Offsets.Last() > 0.0);
	const double HalfClearance = ClearanceSec * 0.5;
	TMap<FString, FInterval> Required;
	const double SecondsPerCm = Duration / Offsets.Last();
	for (int32 I = 0; I < Path.Num(); ++I)
	{
		const double At = Offsets[I] * SecondsPerCm;
		Required.Add(TEXT("node:") + Path[I], {At - HalfClearance, At + HalfClearance});
		if (I > 0)
		{
			// Opposite directions of the same physical segment share a reservation.
			const FString& A = Path[I - 1];
			const FString& B = Path[I];
			const FString Key = TEXT("edge:") + (A < B ? A + TEXT("|") + B : B + TEXT("|") + A);
			Required.Add(Key, {Offsets[I - 1] * SecondsPerCm - HalfClearance, At + HalfClearance});
		}
	}
	for (auto& Resource : Occupied)
	{
		Resource.Value.RemoveAll([Now, HalfClearance](const FInterval& Interval)
		{
			return Interval.End <= Now - HalfClearance;
		});
	}

	// Find a start time when every required interval is free. Commit all windows together.
	double Departure = Now;
	while (true)
	{
		double NextDeparture = Departure;
		for (const auto& Resource : Required)
		{
			if (const auto* Existing = Occupied.Find(Resource.Key))
			{
				for (const FInterval& Busy : *Existing)
				{
					if (Departure + Resource.Value.Start < Busy.End && Departure + Resource.Value.End > Busy.Start)
					{
						NextDeparture = FMath::Max(NextDeparture, Busy.End - Resource.Value.Start);
					}
				}
			}
		}
		if (NextDeparture == Departure)
		{
			break;
		}
		Departure += FMath::Max(1.0, FMath::CeilToDouble((NextDeparture - Departure) / StepSec)) * StepSec;
	}
	for (const auto& Resource : Required)
	{
		Occupied.FindOrAdd(Resource.Key).Add({Departure + Resource.Value.Start, Departure + Resource.Value.End});
	}
	return Departure;
}
