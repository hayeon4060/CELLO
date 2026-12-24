#include "CELLOSimKpi.h"

namespace
{
	FString Num(double Value)
	{
		return FString::Printf(TEXT("%.17g"), Value);
	}
}

FCELLOSimKpi CELLOSimKpi::Compute(const FCELLOSimInput& Input, const TArray<FCELLOSimEvent>& Events)
{
	constexpr double Horizon16h = 16 * 3600.0;
	FCELLOSimKpi K;
	K.Vehicles = Input.Vehicles.Num();
	TMap<FString, double> Busy, WorkBusy, CellInAt;
	// 셀이 고장으로 멈춰 있던 시간. 작업 중에 멈춘 시간은 가동 시간에서 뺀다(docs/21).
	TMap<FString, double> DownAt, DownTotal, DownAtCellIn;
	auto DownUntil = [&DownAt, &DownTotal](const FString& CellId, double Time)
	{
		const double* Since = DownAt.Find(CellId);
		return DownTotal.FindRef(CellId) + (Since ? Time - *Since : 0.0);
	};
	double SlackSum = 0.0, MinSlack = TNumericLimits<double>::Max();
	int32 WithDue = 0;
	for (const FCELLOSimEvent& E : Events)
	{
		if (E.Kind == TEXT("vehicle.setup"))
		{
			K.SetupTotalSec += E.DurationSec;
			++K.SetupCount;
			Busy.FindOrAdd(E.CellId) += E.DurationSec;
		}
		else if (E.Kind == TEXT("vehicle.cellIn"))
		{
			CellInAt.Add(E.VehicleId + TEXT("@") + E.CellId, E.Time);
			DownAtCellIn.Add(E.CellId, DownUntil(E.CellId, E.Time));
		}
		else if (E.Kind == TEXT("vehicle.cellOut"))
		{
			double Start = 0.0;
			if (CellInAt.RemoveAndCopyValue(E.VehicleId + TEXT("@") + E.CellId, Start))
			{
				const double Stopped = DownUntil(E.CellId, E.Time) - DownAtCellIn.FindRef(E.CellId);
				Busy.FindOrAdd(E.CellId) += E.Time - Start - Stopped;
				WorkBusy.FindOrAdd(E.CellId) += E.Time - Start - Stopped;
			}
		}
		else if (E.Kind == TEXT("cell.down"))
		{
			DownAt.Add(E.CellId, E.Time);
		}
		else if (E.Kind == TEXT("cell.up"))
		{
			DownTotal.FindOrAdd(E.CellId) += E.Time - DownAt.FindRef(E.CellId);
			DownAt.Remove(E.CellId);
		}
		else if (E.Kind == TEXT("vehicle.completed"))
		{
			++K.Completed;
			K.MakespanSec = FMath::Max(K.MakespanSec, E.Time);
			K.CompletedWithin16h += E.Time <= Horizon16h ? 1 : 0;
			if (E.DueSec >= 0.0)
			{
				++WithDue;
				SlackSum += E.MarginSec;
				MinSlack = FMath::Min(MinSlack, E.MarginSec);
				if (E.MarginSec < 0.0)
				{
					++K.LateCount;
					K.TotalTardinessSec += -E.MarginSec;
				}
			}
		}
	}
	K.bFinished = K.Completed == K.Vehicles;
	if (WithDue > 0)
	{
		K.bHasDue = true;
		K.MinSlackSec = MinSlack;
		K.MeanSlackSec = SlackSum / WithDue;
		K.OnTimeRate = (WithDue - K.LateCount) / static_cast<double>(WithDue);
	}

	const double Span = FMath::Max(K.MakespanSec, 1.0);
	double Sum = 0.0;
	TMap<FString, TPair<double, double>> ByType;
	TMap<FString, double> TypeWork;
	TMap<FString, int32> TypeCells;
	TArray<FString> TypeOrder;
	for (const FCELLOSimCellDef& Cell : Input.Cells)
	{
		const double U = Busy.FindRef(Cell.CellId) / Span;
		K.CellUtil.Add({ Cell.CellId, U });
		Sum += U;
		TPair<double, double>* MinMax = ByType.Find(Cell.Type);
		if (!MinMax)
		{
			ByType.Add(Cell.Type, { U, U });
			TypeOrder.Add(Cell.Type);
		}
		else
		{
			MinMax->Key = FMath::Min(MinMax->Key, U);
			MinMax->Value = FMath::Max(MinMax->Value, U);
		}
		TypeWork.FindOrAdd(Cell.Type) += WorkBusy.FindRef(Cell.CellId);
		++TypeCells.FindOrAdd(Cell.Type);
	}
	// 병목: 셀당 작업시간(셋업 제외)이 가장 큰 종류. 같으면 먼저 나온 종류.
	for (const FString& Type : TypeOrder)
	{
		const double PerCell = TypeWork[Type] / TypeCells[Type];
		if (PerCell > K.BottleneckWorkPerCellSec)
		{
			K.BottleneckWorkPerCellSec = PerCell;
			K.BottleneckType = Type;
		}
	}
	const int32 N = FMath::Max(1, Input.Cells.Num());
	const double Mean = Sum / N;
	double Var = 0.0;
	for (const TPair<FString, double>& U : K.CellUtil)
	{
		Var += (U.Value - Mean) * (U.Value - Mean);
	}
	K.CellUtilStdevPct = 100.0 * FMath::Sqrt(Var / N);
	for (const TPair<FString, TPair<double, double>>& Pair : ByType)
	{
		K.CellUtilSpreadPct = FMath::Max(K.CellUtilSpreadPct, 100.0 * (Pair.Value.Value - Pair.Value.Key));
	}
	return K;
}

FString FCELLOSimKpi::ToJson() const
{
	auto Opt = [this](double Value) { return bHasDue ? Num(Value) : FString(TEXT("null")); };
	FString Out = FString::Printf(TEXT("{\"vehicles\": %d, \"completed\": %d, \"finished\": %s, \"makespanSec\": %s, \"minSlackSec\": %s, \"meanSlackSec\": %s, \"onTimeRate\": %s, \"lateCount\": %d, \"totalTardinessSec\": %s, \"setupTotalSec\": %s, \"setupCount\": %d, \"completedWithin16h\": %d, \"cellUtilStdevPct\": %s, \"cellUtilSpreadPct\": %s, \"bottleneckType\": \"%s\", \"bottleneckWorkPerCellSec\": %s, \"cellUtil\": {"),
		Vehicles, Completed, bFinished ? TEXT("true") : TEXT("false"), *Num(MakespanSec), *Opt(MinSlackSec), *Opt(MeanSlackSec), *Opt(OnTimeRate), LateCount,
		*Num(TotalTardinessSec), *Num(SetupTotalSec), SetupCount, CompletedWithin16h, *Num(CellUtilStdevPct), *Num(CellUtilSpreadPct), *BottleneckType, *Num(BottleneckWorkPerCellSec));
	for (int32 I = 0; I < CellUtil.Num(); ++I)
	{
		Out += FString::Printf(TEXT("%s\"%s\": %s"), I == 0 ? TEXT("") : TEXT(", "), *CellUtil[I].Key, *Num(CellUtil[I].Value));
	}
	return Out + TEXT("}}");
}
