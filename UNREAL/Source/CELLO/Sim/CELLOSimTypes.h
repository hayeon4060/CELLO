// 시뮬레이션 코어의 입력과 출력. 액터·맵과 무관하다.
#pragma once

#include "CoreMinimal.h"

struct FCELLOSimVehicleOrder
{
	FString VehicleId;
	/** 생산 주문 ID. 필수 주문 지정에 쓴다. 없으면 빈 문자열. */
	FString OrderId;
	FString Model;
	int32 ReleaseSeq = 0;
	double ReleaseAt = 0.0;
	/** 납기. 시작 시각부터 지난 초. 없으면 -1. MES 작업지시의 dueAt에서 온다. */
	double DueSec = -1.0;
	/**
	 * MES 작업지시의 셀 유형별 표준 작업시간(초). 비어 있으면 차종과 옵션으로 계산한다.
	 * 셋업 시간은 포함하지 않는다. 필드 모양은 하연 님 확정 후 로더에서 바꾼다.
	 */
	TMap<FString, double> StdSec;
	/** 옵션 이름 (예: ADAS, SUNROOF, SEAT). 작업 시간에 더해진다. */
	TArray<FString> Options;
};

struct FCELLOSimCellDef
{
	FString CellId;
	FString Type;
};

/** 지점 표(points.csv)의 한 줄. 종류는 대문자로 맞춘다(INBOUND, OUTBOUND, CELL, WAIT, JUNCTION, LANE, CHARGER). */
struct FCELLOSimPoint
{
	FString Id;
	FString Type;
	FString CellId;
	double X = 0.0;
	double Y = 0.0;
};

/** 길 표(edges.csv)의 한 줄. 한 방향 길이고 거리는 cm. */
struct FCELLOSimEdge
{
	FString From;
	FString To;
	double Distance = 0.0;
};

/** 차종. 파워트레인(HEV/EV)과 공정별 작업 시간(초). */
struct FCELLOSimModelDef
{
	FString Powertrain;
	TMap<FString, double> WorkSec;
};

/** 셀 종류별 셋업 규칙(초). 쓰지 않는 값은 -1. */
struct FCELLOSimSetupRule
{
	/** 파워트레인이 같고 차종만 바뀔 때 */
	double SamePowertrain = -1.0;
	/** 파워트레인이 다를 때 */
	double OtherPowertrain = -1.0;
	/** 파워트레인과 상관없이 차종이 바뀔 때 */
	double ModelChange = -1.0;
};

/**
 * 전략 지시서(백엔드 -> Unreal, docs/11 §2). 투입 순서·시각 없이 전략과 파라미터만 담는다.
 * 규칙 설명은 docs/09, 파라미터 표는 docs/11 §3.
 */
struct FCELLOSimStrategySpec
{
	/** FIFO, MAKESPAN, SLACK, SETUP, BALANCE */
	FString StrategyId;
	/** 백엔드(Java)와 같아야 한다. 다르면 실행을 거부한다. */
	FString RuleSetVersion;
	TMap<FString, double> Params;
	TArray<FString> RequiredOrderIds;

	double Param(const TCHAR* Name, double Fallback) const
	{
		const double* Value = Params.Find(Name);
		return Value ? *Value : Fallback;
	}
};

/**
 * 셀 가용 상태 변화 하나(docs/21). 가상 시나리오 파일이든 수동 조작이든(나중에는 실제 설비 데이터든) 코어는 이 형식만 받는다.
 * 셀이 하던 작업(셋업·작업)과 별개인 속성이다. 고장 중에는 하던 작업이 멈추고 남은 시간이 보존된다.
 */
struct FCELLOSimCellStatusChange
{
	FString ScenarioId;
	FString CellId;
	/** false면 사용 불가(고장), true면 복구 */
	bool bAvailable = false;
	/** 일어나는 시각(시작부터 초). 시나리오에서만 쓴다. */
	double Time = 0.0;
	/** 사용 불가 지속시간(초). 지나면 스스로 복구한다. 0 이하면 복구 신호가 올 때까지 계속된다. */
	double DurationSec = 0.0;
	/** SIMULATION(시나리오), MANUAL(수동) 등 신호의 출처. 처리는 같고 기록에만 남는다. */
	FString Source;
};

struct FCELLOSimInput
{
	/** 전략이 있으면 확정된 투입 순서·시각(ReleaseSeq, ReleaseAt) 대신 전략이 지금 상태로 투입·셀 배정을 정한다. */
	bool bHasStrategy = false;
	FCELLOSimStrategySpec Strategy;

	int32 Seed = 0;
	double StepSec = 1.0;
	TArray<FCELLOSimVehicleOrder> Vehicles;
	TArray<FString> CellRules;
	int32 AgvCount = 0;
	TMap<FString, int32> BufferSize;
	double WorkTimePct = 0.0;

	TArray<FCELLOSimCellDef> Cells;
	TMap<FString, TArray<FString>> ProcessFlow;
	TMap<FString, double> WorkTimeSec;
	TMap<FString, double> SetupTimeSec;

	/** 차종·옵션·셋업 규칙이 있으면 WorkTimeSec, SetupTimeSec 대신 이것을 쓴다. */
	TMap<FString, FCELLOSimModelDef> Models;
	/** 옵션 → 공정 → 추가 시간(초) */
	TMap<FString, TMap<FString, double>> OptionAddSec;
	TMap<FString, FCELLOSimSetupRule> SetupRules;
	/** 길 표가 없을 때 쓰는 고정 이동 시간 */
	double TravelTimeSec = 0.0;

	/** 길 표가 있으면 이동 시간을 거리 ÷ 속도로 계산한다. */
	TArray<FCELLOSimPoint> Points;
	TArray<FCELLOSimEdge> Edges;
	double AgvSpeedCmPerSec = 0.0;
	/** 실제 실행에서는 AGV 길이만큼 간선·지점 점유 여유를 둔다. 계산기 비교 시에는 끈다. */
	bool bEnableTraffic = false;

	/**
	 * true면 이동 도착과 빈 AGV 복귀를 바깥(화면·AGV)이 확인해 줄 때까지 코어가 그 시각에서 멈춘다.
	 * 확인(ConfirmArrival / ConfirmReturn)에 실제 시각이 담기며, 늦었으면 그 시각까지 늦춰 후속 결정을 낸다.
	 * false면 지금까지처럼 계산한 시각에 도착한 것으로 본다(기본, 기존 결과와 같다).
	 */
	bool bExternalCompletion = false;
	double AgvClearanceCm = 486.0;

	/** 정해진 시각에 일어날 셀 고장·복구(docs/21). 비어 있으면 정상 실행이고 기존 결과와 같다. */
	TArray<FCELLOSimCellStatusChange> CellStatusChanges;
	/**
	 * 고장 난 셀을 배정 후보에서 뺄지(규칙 기반 대응). false면 대응 제한 기준안: 배정 규칙이 고장을 모른 채
	 * 평소처럼 고르고, 그 셀로 간 차는 복구를 기다린다. 어느 쪽이든 고장 난 셀은 작업하지 않는다.
	 */
	bool bAvoidDownCells = true;
};

struct FCELLOSimEvent
{
	double Time = 0.0;
	FString Kind;
	FString VehicleId;
	FString CellId;
	FString AgvId;
	FString Rule;
	/** agv.depart, agv.returnStart의 경로(지점 id를 ">"로 이은 것)와 거리(cm) */
	FString Route;
	double Distance = 0.0;
	/** docs/06 §5의 from/to, 셋업 정보. 입고는 "IN". */
	FString From;
	FString To;
	FString FromModel;
	FString ToModel;
	double DurationSec = 0.0;
	/** vehicle.completed의 납기(초)와 여유(납기 - 완료 시각, 초). 납기가 없으면 DueSec는 -1. */
	double DueSec = -1.0;
	double MarginSec = 0.0;
};
