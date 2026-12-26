// workorder.json + layout.json 읽기 (docs/06 §4, layout은 테스트용 임시 형식)
#pragma once

#include "CoreMinimal.h"
#include "CELLOSimTypes.h"

namespace CELLOSimLoader
{
	bool LoadJson(const FString& Orders, const FString& LayoutText, const FString& RunId, FCELLOSimInput& OutInput, FString& OutError);
	bool LoadFromDirectory(const FString& Directory, FCELLOSimInput& OutInput, FString& OutError);

	/**
	 * 전략 지시서(docs/11 §2)를 읽고 전략 ID, 규칙 버전, 파라미터 이름을 검증한다.
	 * {"strategyId":"SETUP","ruleSetVersion":"0.3.0-draft","params":{"campaignMax":4},"requiredOrderIds":["O-0007"]}
	 */
	bool ParseStrategy(const FString& Json, FCELLOSimStrategySpec& OutSpec, FString& OutError);
	/** 전략 지시서를 입력에 붙인다. 이때부터 확정된 투입 순서·시각 대신 전략이 지금 상태로 투입·셀 배정을 정한다. */
	bool SetStrategy(FCELLOSimInput& Input, const FString& Json, FString& OutError);
	/**
	 * 돌발상황 시나리오(docs/21)를 읽어 입력에 붙인다. 지금은 셀 고장·복구만 받고, 모르는 셀·종류·상태면 거부한다.
	 * {"scenarioId":"…","response":"RULE","events":[{"eventType":"CELL_STATUS_CHANGED","resourceType":"CELL","resourceId":"TRIM-02",
	 *  "status":"UNAVAILABLE","simulationTime":14400,"duration":3600,"source":"SIMULATION"}]}
	 */
	bool SetDisruption(FCELLOSimInput& Input, const FString& Json, FString& OutError);
	/** 대응 방식: RULE(고장 셀을 후보에서 뺌) 또는 LIMITED(대응 제한 기준안) */
	bool SetDisruptionResponse(FCELLOSimInput& Input, const FString& Response, FString& OutError);
	/** 가상 초 하나를 읽는다. 글자 전체가 0 이상의 유한한 수일 때만 true (Atod는 "oops"도 0으로 읽는다). */
	bool ParseSeconds(const FString& Text, double& OutSeconds);
	/** 작업 지연 하나("셀@시각+늘릴 초", 예: TRIM-01@12600+600)를 읽는다. 늘릴 시간은 0보다 커야 한다. */
	bool ParseWorkDelay(const FString& Text, FString& OutCellId, double& OutAt, double& OutExtraSec);
	/** 비교용 표준 조건(AGV 수, 버퍼, 지도 폴더, AGV 속도 cm/s)으로 바꾼다. 백엔드 Scenario.override와 같다. */
	bool ApplyOverrides(FCELLOSimInput& Input, int32 AgvCount, int32 BufferSize, const FString& MapDirectory, double AgvSpeedCmPerSec, FString& OutError);
}
