package cello.plan;

import java.util.List;

/** 전략 레지스트리. 새 전략은 여기에 한 줄과 클래스 하나를 더하면 된다. */
public final class Strategies {
    private Strategies() {}

    public static final List<String> IDS = List.of("FIFO", "MAKESPAN", "SLACK", "SETUP", "BALANCE");

    static Strategy create(StrategySpec spec) {
        switch (spec.strategyId) {
            case "FIFO": return new Fifo(spec);
            case "MAKESPAN": return new Makespan(spec);
            case "SLACK": return new Slack(spec);
            case "SETUP": return new SetupMin(spec);
            case "BALANCE": return new Balance(spec);
            default: throw new IllegalArgumentException("알 수 없는 전략: " + spec.strategyId);
        }
    }

    /** 계획 줄 순서 그대로 투입. 셀은 공통 동점 규칙(대기 → 셋업 → 거리)으로만 고른다. 최적화 없음. */
    static final class Fifo extends Strategy {
        Fifo(StrategySpec s) { super(s); }
        @Override double score(Candidate c) { return 0; }
        @Override boolean strictOrder() { return true; }
        @Override boolean urgentFirst() { return false; }
    }

    /**
     * 생산성: 이 공정 완료 시각과 다음 공정 예상 대기의 합 f + w가 가장 작은 쌍.
     * 기본값은 순수 f + w다. setupWeight, loadWeight는 원인 분석(민감도 실험)용 선택 항이며 기본 0이다.
     */
    static final class Makespan extends Strategy {
        Makespan(StrategySpec s) { super(s); }
        @Override double score(Candidate c) {
            return c.f + c.w + spec.param("setupWeight", 0) * c.setup
                + spec.param("loadWeight", 0) * (c.cellAssigned - c.typeMeanAssigned);
        }
    }

    /** 납기 안정성: 여유가 가장 작은 차를 먼저, 셀은 f + w 최소. */
    static final class Slack extends Strategy {
        Slack(StrategySpec s) { super(s); }
        @Override double score(Candidate c) { return c.f + c.w; }
        @Override int primary(Candidate a, Candidate b) {
            if (a.vehicle != b.vehicle) {
                int c = cmp(a.vehicleSlack, b.vehicleSlack);
                if (c != 0) return c;
            }
            return cmp(score(a), score(b));
        }
    }

    /** 공정 전환 최소: 셋업 × setupWeight + f. 셋업이 없는 쌍이 크게 유리하다. */
    static final class SetupMin extends Strategy {
        SetupMin(StrategySpec s) { super(s); }
        @Override double score(Candidate c) { return c.setup * spec.param("setupWeight", 10) + c.f; }
    }

    /** 보조 전략: f + beta × (그 셀 누적 작업 − 같은 종류 셀 평균). */
    static final class Balance extends Strategy {
        Balance(StrategySpec s) { super(s); }
        @Override double score(Candidate c) { return c.f + spec.param("beta", 1) * (c.cellAssigned - c.typeMeanAssigned); }
    }
}
