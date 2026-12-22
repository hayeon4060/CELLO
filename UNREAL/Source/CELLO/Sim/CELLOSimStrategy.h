// 목적별 스케줄링 전략. 규칙은 docs/09, 계약은 docs/11. 백엔드 Java(MES/backend/plan)와 같은 식·같은 동점 처리를 따른다.
// 공통 운영 규칙(물리 제약, 셀 용량, AGV, 셋업)은 코어가 지키고, 전략은 네 결정만 바꾼다:
//   1 투입 시점(MayRelease)  2 차량 선택(ReleasePool, VehiclePrimary)  3 셀 선택(CellPrimary)  4 셀 수락(PickQueued)
#pragma once

#include "CoreMinimal.h"
#include "CELLOSimTypes.h"
#include "CELLOSimBottleneckPlan.h"

namespace CELLOSimStrategy
{
	/** 백엔드 계산기(StrategySpec.SUPPORTED_VERSIONS)가 받는 규칙 버전. 정확히 같은 문자열만 받는다. */
	extern const TCHAR* const RuleSetVersion03;
	extern const TCHAR* const RuleSetVersion04;
	extern const TCHAR* const RuleSetVersion05;
	inline bool IsV03(const FCELLOSimStrategySpec& Spec) { return Spec.RuleSetVersion == RuleSetVersion03; }
	constexpr double NoDue = 1e12;
	constexpr double Eps = 1e-4;

	/** 전략 ID, 규칙 버전, 파라미터 이름을 검사한다(docs/11 §1, §3). */
	bool Validate(const FCELLOSimStrategySpec& Spec, FString& OutError);
}

/** 차량 하나를 셀 하나로 보낸다고 가정한 예상값(docs/09 §3). 이름은 Java Candidate와 같다. */
struct FCELLOSimCandidate
{
	int32 Vehicle = 0;
	int32 Cell = 0;
	int32 Seq = 0;
	bool bRequired = false;
	FString Model;
	double WaitBefore = 0.0;
	double Setup = 0.0;
	double Work = 0.0;
	double Arrival = 0.0;
	double Start = 0.0;
	double F = 0.0;
	double W = 0.0;
	double Remaining = 0.0;
	double VehicleSlack = CELLOSimStrategy::NoDue;
	double PairSlack = CELLOSimStrategy::NoDue;
	double Distance = 0.0;
	double TotalWork = 0.0;
	double CriticalRatio = CELLOSimStrategy::NoDue;
	double CellAssigned = 0.0;
	double TypeMeanAssigned = 0.0;
	/** v0.4 납기 보호 대상(투입 때 DueRisk가 정한다) */
	bool bAtRisk = false;
	double DueSec = CELLOSimStrategy::NoDue;
	int32 CellAssignedCount = 0;
	double CellAssignedSetup = 0.0;
	/** v0.5: 지금 공정부터 병목 앞까지 / 병목 / 병목 뒤에 남은 표준 작업(초). 병목을 지났으면 앞 둘은 0이고 남은 작업은 모두 뒤에 넣는다. */
	double BnHead = 0.0;
	double BnWork = 0.0;
	double BnTail = 0.0;
};

/** 셀 앞에서 작업 시작을 기다리는 차량. */
struct FCELLOSimQueued
{
	int32 Vehicle = 0;
	double ArrivedAt = 0.0;
	int32 Seq = 0;
	FString Model;
	double Work = 0.0;
	double Slack = 0.0;
	bool bRequired = false;
};

/** 전략이 읽는 공장 상태(읽기 전용). */
class ICELLOSimStrategyView
{
public:
	virtual ~ICELLOSimStrategyView() = default;
	virtual double NowSec() const = 0;
	virtual FString BottleneckType() const = 0;
	virtual int32 InFlowAt(const FString& Type) const = 0;
	virtual int32 CapacityAt(const FString& Type) const = 0;
	virtual double SlackNow(int32 Vehicle) const = 0;
	virtual FString ModelOf(int32 Vehicle) const = 0;
	/** 병목 종류 셀 수 */
	virtual int32 BottleneckCells() const = 0;
	virtual double BottleneckSetup(const FString& FromModel, const FString& ToModel) const = 0;
};

class FCELLOSimStrategy
{
public:
	explicit FCELLOSimStrategy(const FCELLOSimStrategySpec& InSpec) : Spec(InSpec) {}
	virtual ~FCELLOSimStrategy() = default;

	/** 사건의 rule 필드에 남기는 이름. */
	const FString& Id() const { return Spec.StrategyId; }
	const FCELLOSimStrategySpec& GetSpec() const { return Spec; }

	/** true면 투입 대기 맨 앞 차량만 후보로 본다(FIFO). */
	virtual bool StrictOrder() const { return false; }
	virtual bool UrgentFirst() const { return Param(TEXT("urgentFirst"), 1) != 0.0; }
	/** v0.4 납기 보호. 켜면 DueRisk로 납기 위험 차량을 먼저 후보에 넣는다. */
	bool DueGuard() const { return Param(TEXT("dueGuard"), 0) != 0.0; }
	double GuardMarginSec() const { return Param(TEXT("guardMarginSec"), 0); }
	/** 파라미터 값. 지시서 값 > (v0.5이면) v0.5 기본값 > (v0.4·v0.5이면) v0.4 기본값 > v0.3 기본값(인자). Java Strategy.param과 같다. */
	double Param(const TCHAR* Name, double V03Default) const;
	/** 1 투입 시점. false면 이번 스텝은 투입하지 않는다. */
	virtual bool MayRelease(const ICELLOSimStrategyView& View) { return true; }
	/** 2-a 후보 차량 범위. 입력은 계획 순서의 투입 대기 차량 번호. */
	virtual TArray<int32> ReleasePool(const TArray<int32>& Pending, const ICELLOSimStrategyView& View) { return Pending; }
	/** 2-b 서로 다른 차량 비교. 음수면 A가 먼저. */
	virtual int32 VehiclePrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) { return 0; }
	/** 3 같은 차량의 셀 후보 비교. 0이면 공통 동점 규칙. */
	virtual int32 CellPrimary(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B) { return 0; }
	/** 4 셀 수락: 대기열에서 시작할 차량의 위치. */
	virtual int32 PickQueued(const FString& CellLastModel, const TArray<FCELLOSimQueued>& Queue) { return Earliest(Queue); }
	virtual void OnRelease(const FString& Model) {}
	/** v0.5: 시작할 때 병목 계획이 필요한가 */
	virtual bool WantsPlan() const { return false; }
	/** v0.5: 시작할 때 한 번 받는다. 계획을 만들 수 없었으면 nullptr. */
	virtual void SetPlan(TSharedPtr<FCELLOSimBottleneckPlan> InPlan) {}

	/** 서로 다른 차량 비교: 필수 주문 -> 납기 위험 -> 전략 기준 -> 투입 순서. */
	int32 CompareVehicles(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B);
	/** 같은 차량의 셀 비교: 전략 기준 -> 공통 동점 규칙. */
	int32 CompareCells(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B);

	static int32 Cmp(double X, double Y);
	/** 대기열에서 먼저 도착한 차의 위치(같으면 투입 순서). 비면 INDEX_NONE. */
	static int32 Earliest(const TArray<FCELLOSimQueued>& Queue);

protected:
	/** 전략별 v0.4 기본값. 여기 없는 파라미터는 v0.3 기본값을 쓴다. */
	virtual TMap<FString, double> V04Defaults() const { return {}; }
	/** 전략별 v0.5 기본값. 여기 없는 파라미터는 v0.4 기본값을 쓴다. */
	virtual TMap<FString, double> V05Defaults() const { return {}; }
	FCELLOSimStrategySpec Spec;

private:
	static int32 Tie(const FCELLOSimCandidate& A, const FCELLOSimCandidate& B);
};

namespace CELLOSimStrategy
{
	/** 검증된 지시서로 전략을 만든다. 검증 실패면 nullptr. */
	TSharedPtr<FCELLOSimStrategy> Create(const FCELLOSimStrategySpec& Spec, FString& OutError);
}
