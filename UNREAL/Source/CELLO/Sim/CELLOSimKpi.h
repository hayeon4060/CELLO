// 실행 KPI. 사건 목록에서 계산하며 정의는 백엔드 Java(KpiCalculator, docs/11 §5, docs/09 §7)와 같다.
// 실행 KPI는 확정된 사건(FCELLOSimCore::GetEvents)으로만 계산한다. 연출용 예정(GetInFlight)은 쓰지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "CELLOSimTypes.h"

struct FCELLOSimKpi
{
	int32 Vehicles = 0;
	int32 Completed = 0;
	bool bFinished = false;
	double MakespanSec = 0.0;
	/** 납기가 없는 입력이면 bHasDue가 false이고 아래 세 값은 쓰지 않는다. */
	bool bHasDue = false;
	double MinSlackSec = 0.0;
	double MeanSlackSec = 0.0;
	double OnTimeRate = 0.0;
	int32 LateCount = 0;
	double TotalTardinessSec = 0.0;
	double SetupTotalSec = 0.0;
	int32 SetupCount = 0;
	int32 CompletedWithin16h = 0;
	double CellUtilStdevPct = 0.0;
	double CellUtilSpreadPct = 0.0;
	FString BottleneckType;
	double BottleneckWorkPerCellSec = 0.0;
	/** 셀 id 순서(입력 셀 순서)대로 */
	TArray<TPair<FString, double>> CellUtil;

	/** 백엔드 Kpi.toJson과 같은 필드 이름. 납기가 없으면 null. computeMillis는 넣지 않는다. */
	FString ToJson() const;
};

namespace CELLOSimKpi
{
	FCELLOSimKpi Compute(const FCELLOSimInput& Input, const TArray<FCELLOSimEvent>& Events);
}
