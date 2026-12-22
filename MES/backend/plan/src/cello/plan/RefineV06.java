package cello.plan;

import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Locale;

/**
 * v0.6 후보(실험): v0.5 계획(1회)과 끝부분 재배치 계획(bnRefine=1, 1회)을 계산해
 * v0.5보다 지연 대수·총 지연이 늘지 않으면서 완료시간이 짧은 쪽을 고른다(아니면 v0.5). 계산 2회.
 * 시간은 같은 JVM에서 처음 1회를 버리고 5회 반복의 중앙값.
 * 사용: java cello.plan.RefineV06 <시나리오> <map>
 */
public final class RefineV06 {
    static Kpi run(Scenario sc, StrategySpec s) {
        PlanSim sim = new PlanSim(sc, s);
        boolean ok = sim.runToEnd(7.0 * 24 * 3600);
        if (!Validator.check(sc, sim.events).isEmpty()) throw new IllegalStateException("위반");
        return KpiCalculator.compute(sc, sim.events, ok, 0);
    }

    public static void main(String[] a) throws Exception {
        Path dir = Paths.get(a[0]);
        Scenario sc = Scenario.load(dir);
        sc.override(12, 3, Paths.get(a[1]), 40);
        Kpi k05 = null, kr = null, pick = null;
        double[] ts = new double[6];
        for (int rep = 0; rep < 6; rep++) {
            long t0 = System.nanoTime();
            k05 = run(sc, new StrategySpec("MAKESPAN", StrategySpec.V05));
            kr = run(sc, new StrategySpec("MAKESPAN", StrategySpec.V05).with("bnRefine", Integer.getInteger("refine", 1)));
            pick = EndgameV06.ok(kr, k05) && kr.makespanSec < k05.makespanSec ? kr : k05;
            ts[rep] = (System.nanoTime() - t0) / 1e6;
        }
        double[] t = java.util.Arrays.copyOfRange(ts, 1, 6);
        java.util.Arrays.sort(t);
        System.out.println(String.format(Locale.ROOT,
            "{\"scenario\":\"%s\",\"v05\":%.0f,\"refine\":%.0f,\"v06\":%.0f,\"late05\":%d,\"lateR\":%d,\"late06\":%d,\"tard05\":%.0f,\"tardR\":%.0f,\"tard06\":%.0f,\"used\":\"%s\",\"msMedian5\":%.1f,\"violations\":0}",
            dir.getFileName(), k05.makespanSec, kr.makespanSec, pick.makespanSec, k05.lateCount, kr.lateCount, pick.lateCount, k05.totalTardinessSec, kr.totalTardinessSec, pick.totalTardinessSec, pick == kr ? "refine" : "v05", t[2]));
    }
}
