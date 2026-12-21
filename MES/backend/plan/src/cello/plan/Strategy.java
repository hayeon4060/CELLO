package cello.plan;

/**
 * 목적별 의사결정 규칙. 공통 운영 규칙(물리 제약·셀 용량·AGV)은 PlanSim이 지키고,
 * 전략은 "어느 (차량, 셀) 쌍을 먼저 고를까"만 정한다.
 */
abstract class Strategy {
    private static final double EPS = 1e-4;

    final StrategySpec spec;

    Strategy(StrategySpec spec) {
        this.spec = spec;
    }

    String id() {
        return spec.strategyId;
    }

    /** 실시간 의사결정 점수. 낮을수록 좋다. 최종 KPI(목적함수)와는 별개다. */
    abstract double score(Candidate c);

    /** true면 맨 앞 차량만 후보로 본다(FIFO). */
    boolean strictOrder() {
        return false;
    }

    /** 납기가 위험한 차(여유 < 0)를 먼저 고르는가. */
    boolean urgentFirst() {
        return spec.param("urgentFirst", 1) != 0;
    }

    /** 전략의 1차 비교. 음수면 a가 먼저. 같으면 0. */
    int primary(Candidate a, Candidate b) {
        return cmp(score(a), score(b));
    }

    /** 서로 다른 차량 쌍 포함 비교: 필수 주문 → 납기 위험 → 전략 점수 → 공통 동점 규칙. */
    final int compare(Candidate a, Candidate b) {
        if (a.required != b.required) return a.required ? -1 : 1;
        if (urgentFirst() && a.vehicle != b.vehicle) {
            boolean ua = a.vehicleSlack < 0;
            boolean ub = b.vehicleSlack < 0;
            if (ua != ub) return ua ? -1 : 1;
            if (ua) {
                int c = cmp(a.vehicleSlack, b.vehicleSlack);
                if (c != 0) return c;
            }
        }
        int c = primary(a, b);
        return c != 0 ? c : tie(a, b);
    }

    /** 같은 차량의 셀 후보끼리 비교(다음 공정 셀 선택). */
    final int compareCells(Candidate a, Candidate b) {
        int c = cmp(score(a), score(b));
        return c != 0 ? c : tie(a, b);
    }

    /** 공통 동점 규칙: 대기 짧은 셀 → 셋업 없는 셀 → 가까운 셀 → 투입 순서 → 셀 번호. */
    private static int tie(Candidate a, Candidate b) {
        int c = cmp(a.waitBefore, b.waitBefore);
        if (c != 0) return c;
        c = Integer.compare(a.setup > 0 ? 1 : 0, b.setup > 0 ? 1 : 0);
        if (c != 0) return c;
        c = cmp(a.distance, b.distance);
        if (c != 0) return c;
        c = Integer.compare(a.seq, b.seq);
        return c != 0 ? c : Integer.compare(a.cell, b.cell);
    }

    static int cmp(double x, double y) {
        return Math.abs(x - y) <= EPS ? 0 : (x < y ? -1 : 1);
    }
}
