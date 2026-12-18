// 시뮬레이션 사건을 docs/06 §5 형식 JSON 파일로 쓰고 읽고, 두 결과를 비교한다.
// 백엔드 계산 결과도 같은 형식으로 내면 CELLOSimExport::Compare로 맞춰 볼 수 있다.
#pragma once

#include "CoreMinimal.h"
#include "CELLOSimTypes.h"

class FJsonValue;

namespace CELLOSimExport
{
	TArray<TSharedPtr<FJsonValue>> EventValues(TConstArrayView<FCELLOSimEvent> Events);
	/** { "runId": ..., "events": [ { "t", "kind", ... } ] } */
	bool Write(const FString& Path, const FString& RunId, const TArray<FCELLOSimEvent>& Events, FString& OutError);
	bool Read(const FString& Path, TArray<FCELLOSimEvent>& OutEvents, FString& OutError);

	/**
	 * 두 결과를 비교한다. 차(없으면 AGV)마다 사건을 (시각, 종류) 순으로 늘어놓고 처음 다른 곳을 찾는다.
	 * 같은 시각의 사건 순서는 구현마다 다를 수 있어 비교하지 않는다. 경로(route)·거리는 비교하지 않는다.
	 * 반환: 다른 곳의 설명 목록. 비어 있으면 같다.
	 */
	TArray<FString> Compare(const TArray<FCELLOSimEvent>& Expected, const TArray<FCELLOSimEvent>& Actual);

	/** 결과 요약. 납기가 있는 차는 Late(납기 초과 대수)와 MinMarginSec(가장 작은 여유, 초)에 들어간다. */
	struct FSummary
	{
		int32 Completed = 0;
		int32 WithDue = 0;
		int32 Late = 0;
		double MinMarginSec = 0.0;
		double EndTime = 0.0;
	};
	FSummary Summarize(const TArray<FCELLOSimEvent>& Events);
}
