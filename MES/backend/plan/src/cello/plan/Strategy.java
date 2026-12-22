package cello.plan;

import java.util.List;

/**
 * 목적별 의사결정 규칙. 공통 운영 규칙(물리 제약·셀 용량·AGV)은 PlanSim이 지키고,
 * 전략은 아래 네 가지 결정에만 관여한다. 전략마다 채우는 수단이 다르다.
 *
 *  1. 투입 시점   mayRelease    — 지금 투입해도 되는가 (흐름 제어)
 *  2. 차량 선택   releasePool, vehiclePrimary — 어떤 차를 투입하는가
 *  3. 셀 선택     cellPrimary   — 그 차를 어느 셀로 보내는가
 *  4. 셀 수락     pickQueued    — 셀이 비었을 때 대기열에서 누구를 받는가
 */
abstract class Strategy {
    static final double EPS = 1e-4;

    final StrategySpec spec;

    Strategy(StrategySpec spec) {
        this.spec = spec;
    }

    String id() {
        return spec.strategyId;
    }

    /** true면 맨 앞 차량만 후보로 본다(FIFO). */
    boolean strictOrder() {
        return false;
    }

    /** 납기가 위험한 차(여유 < 0)를 먼저 고르는가. */
    boolean urgentFirst() {
        return param("urgentFirst", 1) != 0;
    }

    /** 규칙 버전이 0.3.0-draft면 v0.3 기본값을 쓴다(그 밖의 버전은 StrategySpec에서 이미 거부됨). 0.3 지시서는 v0.3과 같은 결과를 낸다(회귀 벡터 kpi_v0.3.0-draft로 확인). */
    final boolean v03() {
        return spec.ruleSetVersion.equals(StrategySpec.V03);
    }

    /** 전략별 v0.4 기본값. 여기 없는 파라미터는 v0.3 기본값을 그대로 쓴다. 값의 근거는 docs/10 §v0.4. */
    java.util.Map<String, Double> v04Defaults() {
        return java.util.Map.of();
    }

    /** 파라미터 값. 지시서에 있으면 그 값, 없으면 규칙 버전에 맞는 기본값(v0.3 기본값은 인자로 준다). */
    final double param(String name, double v03Default) {
        if (spec.ruleSetVersion.equals(StrategySpec.V05)) {
            Double d = v05Defaults().get(name);
            if (d != null) return spec.param(name, d);
        }
        if (!v03()) {
            Double d = v04Defaults().get(name);
            if (d != null) return spec.param(name, d);
        }
        return spec.param(name, v03Default);
    }

    /** 전략별 v0.5 기본값(0.5.0-draft만). 여기 없으면 v0.4 → v0.3 기본값 순서로 쓴다. */
    java.util.Map<String, Double> v05Defaults() {
        return java.util.Map.of();
    }

    /** v0.4 납기 보호. 켜면 EDD 예상 완료로 납기 위험을 미리 찾아 그 차량을 먼저 투입한다(PlanSim.dueRisk). */
    boolean dueGuard() {
        return param("dueGuard", 0) != 0;
    }

    double guardMarginSec() {
        return param("guardMarginSec", 0);
    }

    /** 1. 투입 시점. false면 이번 스텝은 투입하지 않는다. */
    boolean mayRelease(View view) {
        return true;
    }

    /** 2-a. 투입 후보 차량 범위. 입력은 계획 순서의 투입 대기 차량 번호. */
    List<Integer> releasePool(List<Integer> pendingInPlanOrder, View view) {
        return pendingInPlanOrder;
    }

    /** 2-b. 서로 다른 차량(각각 자기 최선 셀 기준) 비교. 음수면 a가 먼저, 0이면 투입 순서가 빠른 차. */
    int vehiclePrimary(Candidate a, Candidate b) {
        return 0;
    }

    /** 3. 같은 차량의 셀 후보 비교. 0이면 공통 동점 규칙으로 간다. */
    int cellPrimary(Candidate a, Candidate b) {
        return 0;
    }

    /** 4. 셀 수락. 대기열 중 시작할 차량의 위치를 돌려준다. 기본은 먼저 도착한 차(같으면 투입 순서). */
    int pickQueued(String cellLastModel, List<Queued> queue) {
        return earliest(queue, -1);
    }

    /** 차량이 투입된 뒤 불린다. 캠페인처럼 상태를 갖는 전략이 쓴다. */
    void onRelease(String model) {}

    /** v0.5: 시작할 때 병목 계획(BottleneckPlan)이 필요한가. */
    boolean wantsPlan() {
        return false;
    }

    /** v0.5: 시작할 때 한 번 계획을 받는다(만들 수 없으면 null). */
    void setPlan(BottleneckPlan plan) {}

    /** 서로 다른 차량 비교: 필수 주문 → 납기 위험 → 전략 기준 → 투입 순서. */
    final int compareVehicles(Candidate a, Candidate b) {
        if (a.required != b.required) return a.required ? -1 : 1;
        if (a.required) {
            // 필수 주문끼리는 납기 여유가 작은 차부터(전략과 무관): 필수 주문 지연을 줄이는 쪽으로 투입한다.
            int r = cmp(a.vehicleSlack, b.vehicleSlack);
            return r != 0 ? r : Integer.compare(a.seq, b.seq);
        }
        // v0.4 납기 보호: 납기 위험 차량 먼저, 그 안에서는 납기가 이른 차 먼저(같으면 전략 기준).
        if (a.atRisk != b.atRisk) return a.atRisk ? -1 : 1;
        if (a.atRisk) {
            int r = cmp(a.dueSec, b.dueSec);
            if (r != 0) return r;
        }
        if (urgentFirst()) {
            boolean ua = a.vehicleSlack < 0;
            boolean ub = b.vehicleSlack < 0;
            if (ua != ub) return ua ? -1 : 1;
            if (ua) {
                int c = cmp(a.vehicleSlack, b.vehicleSlack);
                if (c != 0) return c;
            }
        }
        int c = vehiclePrimary(a, b);
        return c != 0 ? c : Integer.compare(a.seq, b.seq);
    }

    /** 같은 차량의 셀 후보 비교: 전략 기준 → 공통 동점 규칙. */
    final int compareCells(Candidate a, Candidate b) {
        // 필수 주문 차량은 전략과 무관하게 가장 빨리 끝나는 셀로 보낸다.
        int c = a.required ? cmp(a.f, b.f) : cellPrimary(a, b);
        return c != 0 ? c : tie(a, b);
    }

    /** 공통 동점 규칙: 대기 짧은 셀 → 셋업 없는 셀 → 가까운 셀 → 셀 번호. */
    private static int tie(Candidate a, Candidate b) {
        int c = cmp(a.waitBefore, b.waitBefore);
        if (c != 0) return c;
        c = Integer.compare(a.setup > 0 ? 1 : 0, b.setup > 0 ? 1 : 0);
        if (c != 0) return c;
        c = cmp(a.distance, b.distance);
        return c != 0 ? c : Integer.compare(a.cell, b.cell);
    }

    static int cmp(double x, double y) {
        return Math.abs(x - y) <= EPS ? 0 : (x < y ? -1 : 1);
    }

    /** 대기열에서 먼저 도착한 차의 위치. skip 위치는 건너뛴다(-1이면 없음). */
    static int earliest(List<Queued> q, int skip) {
        int best = -1;
        for (int i = 0; i < q.size(); i++) {
            if (i == skip) continue;
            if (best < 0 || cmp(q.get(i).arrivedAt, q.get(best).arrivedAt) < 0
                || (cmp(q.get(i).arrivedAt, q.get(best).arrivedAt) == 0 && q.get(i).seq < q.get(best).seq)) best = i;
        }
        return best;
    }
}
