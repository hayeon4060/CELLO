package cello.plan;

import java.util.List;

/**
 * v0.7 후보(실험, 계획 생성 규칙. MAKESPAN만): 병목 계획을 한 번 계산해 후보 계획을 여러 개 만들고(BottleneckPlan.makeAll),
 * 각각 PlanSim으로 끝까지 계산해 고른다. 첫 후보 = v0.5 계획(기준).
 *   1) 후보: 나눔 순위 0..K-1(K=3) × 끝부분 재배치 없음/있음(refineEnds). 같은 계획은 하나만.
 *   2) 차량 40대 이하: 고른 계획에서 병목 순서 지역 탐색(BnSearch, 평가 횟수 15대 이하 200·40대 이하 60, 시드 1).
 *   3) 고르는 기준: 완료 대수가 v0.5와 같고 지연 대수·총 지연이 v0.5 이하인 것 중 완료시간 최소(같으면 먼저 나온 것). 없으면 v0.5.
 * 병목 셀이 2개가 아니어서 계획을 못 만들면 v0.5와 같다(MAKESPAN V05 그대로 실행).
 * 시계를 쓰지 않는다(평가 횟수로만 멈춤) → 같은 입력이면 같은 결과.
 */
final class PlanV07 {
    static final int K = 3;
    static final long SEED = 1;

    static int budget(int vehicles) {
        if (vehicles <= 15) return 200;
        if (vehicles <= 40) return 60;
        return 0;
    }

    static final class Out {
        /** 고른 계획(null이면 v0.5 규칙 그대로). */
        BottleneckPlan plan;
        Kpi kpi;
        Kpi base;
        String used = "v0.5";
        int sims;
    }

    static StrategySpec specOf(BottleneckPlan p) {
        return EndgameV06.spec(p.cellOf, p.pos);
    }

    static Kpi sim(Scenario sc, StrategySpec s) {
        PlanSim sim = new PlanSim(sc, s);
        boolean ok = sim.runToEnd(7.0 * 24 * 3600);
        return KpiCalculator.compute(sc, sim.events, ok, 0);
    }

    static Out run(Scenario sc) {
        Out o = new Out();
        PlanSim s0 = new PlanSim(sc, new StrategySpec("MAKESPAN", StrategySpec.V05).with("bnPlan", 0));
        List<BottleneckPlan> cands = s0.buildPlanCandidates(K, false);
        if (cands.isEmpty()) {
            o.base = o.kpi = sim(sc, new StrategySpec("MAKESPAN", StrategySpec.V05));
            o.sims = 1;
            return o;
        }
        Kpi base = sim(sc, specOf(cands.get(0)));
        o.base = base;
        o.plan = cands.get(0);
        o.kpi = base;
        o.sims = 1;
        for (int c = 1; c < cands.size(); c++) {
            Kpi x = sim(sc, specOf(cands.get(c)));
            o.sims++;
            if (BnSearch.ok(x, base) && x.makespanSec < o.kpi.makespanSec) {
                o.plan = cands.get(c);
                o.kpi = x;
                o.used = cands.get(c).tag;
            }
        }
        int b = budget(cands.get(0).pos.length);
        if (b > 0) {
            BnSearch.Result r = BnSearch.run(o.plan, o.kpi, base, s0.planJobs(), s0.lastSetup, s0.lastCells, o.plan.pos.length, b, SEED,
                p -> sim(sc, specOf(p)));
            o.sims += r.evals;
            if (r.kpi.makespanSec < o.kpi.makespanSec) {
                o.plan = r.plan;
                o.kpi = r.kpi;
                o.used = o.used + "+search";
            }
        }
        return o;
    }
}
