package cello.plan;

import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * v0.6 후보(실험): v0.5 병목 계획과 변형 계획 몇 개를 실제로 계산(PlanSim)해 가장 좋은 것을 고른다.
 * 고르는 기준: v0.5 계획보다 지연 대수·총 지연이 늘지 않는 것 중 완료시간 최소(같으면 v0.5). 그래서 v0.5보다 나빠지지 않는다.
 * 변형: (덩어리 안 순서 0=납기, 1=꼬리 긴 차 먼저) × (나눔 순위 0..P-1). 계산 수 = 2P.
 * 사용: java cello.plan.PortfolioV06 <시나리오> <map> P
 */
public final class PortfolioV06 {
    public static void main(String[] a) throws Exception {
        Path dir = Paths.get(a[0]);
        int P = Integer.parseInt(a[2]);
        Scenario sc = Scenario.load(dir);
        sc.override(12, 3, Paths.get(a[1]), 40);
        long t0 = System.nanoTime();
        PlanSim base = new PlanSim(sc, new StrategySpec("MAKESPAN", StrategySpec.V05));
        base.runToEnd(7.0 * 24 * 3600);
        Kpi k05 = KpiCalculator.compute(sc, base.events, true, 0);
        Kpi best = k05;
        String bestTag = "v05";
        int sims = 1;
        List<String> tried = new ArrayList<>();
        for (int order = 0; order <= 1; order++) {
            for (int pick = 0; pick < P; pick++) {
                if (order == 0 && pick == 0) continue;
                BottleneckPlan p = base.buildPlanVariant(order, pick);
                if (p == null) continue;
                Kpi k = EndgameV06.sim(sc, EndgameV06.spec(p.cellOf, p.pos));
                sims++;
                tried.add(String.format(Locale.ROOT, "\"o%dp%d\":[%.0f,%d,%.0f]", order, pick, k.makespanSec, k.lateCount, k.totalTardinessSec));
                if (EndgameV06.ok(k, k05) && k.makespanSec < best.makespanSec) {
                    best = k;
                    bestTag = "o" + order + "p" + pick;
                }
            }
        }
        double ms = (System.nanoTime() - t0) / 1e6;
        System.out.println(String.format(Locale.ROOT, "{\"scenario\":\"%s\",\"v05\":%.0f,\"v06\":%.0f,\"pick\":\"%s\",\"late05\":%d,\"late06\":%d,\"sims\":%d,\"ms\":%.0f,%s}",
            dir.getFileName(), k05.makespanSec, best.makespanSec, bestTag, k05.lateCount, best.lateCount, sims, ms, String.join(",", tried)));
    }
}
