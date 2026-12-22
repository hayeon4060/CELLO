package cello.plan;

import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * 접근 방식 비교용(이번에 재구성): 투입 순서 완전탐색. 차량 투입 순서 n!개를 모두 만들어 FIFO(v0.4, 순서 그대로 투입·셀은 규칙)로 계산하고
 * 완료시간 최소를 찾는다. 탐색 공간은 "투입 순서" 하나뿐이라 셀 배정·셀 안 순서는 규칙이 정한다. 그래서 이 값은 전역 최적이 아니라
 * 투입 순서 공간 안의 최적이다. 제한 시간을 넘으면 그때까지의 최선과 timeout을 적는다.
 * 사용: java cello.plan.ExhaustiveRelease <시나리오> <map> <제한 초>
 */
public final class ExhaustiveRelease {
    public static void main(String[] a) throws Exception {
        Path dir = Paths.get(a[0]);
        double limit = Double.parseDouble(a[2]);
        Scenario sc = Scenario.load(dir);
        sc.override(12, 3, Paths.get(a[1]), 40);
        List<Scenario.VehicleOrder> orig = new ArrayList<>(sc.vehicles);
        int n = orig.size();
        int[] perm = new int[n];
        for (int i = 0; i < n; i++) perm[i] = i;
        StrategySpec spec = new StrategySpec("FIFO", StrategySpec.V04);
        long t0 = System.nanoTime();
        double best = Double.MAX_VALUE;
        long tried = 0;
        int violations = 0;
        boolean timeout = false;
        int[] c = new int[n];
        // Heap 알고리즘(모든 순열)
        int i = 0;
        best = Math.min(best, eval(sc, orig, perm, spec));
        tried++;
        while (i < n) {
            if (c[i] < i) {
                int j = i % 2 == 0 ? 0 : c[i];
                int t = perm[j]; perm[j] = perm[i]; perm[i] = t;
                double v = eval(sc, orig, perm, spec);
                tried++;
                if (v < best) best = v;
                c[i]++;
                i = 0;
                if ((System.nanoTime() - t0) / 1e9 > limit) { timeout = true; break; }
            } else {
                c[i] = 0;
                i++;
            }
        }
        double ms = (System.nanoTime() - t0) / 1e6;
        double space = 1;
        for (int k = 2; k <= n; k++) space *= k;
        System.out.println(String.format(Locale.ROOT, "{\"scenario\":\"%s\",\"vehicles\":%d,\"method\":\"exhaustive-release-order\",\"search_space\":%.0f,\"candidates_evaluated\":%d,\"timeout\":%s,\"best_makespan\":%.0f,\"ms\":%.0f}",
            dir.getFileName(), n, space, tried, timeout, best, ms));
    }

    static double eval(Scenario sc, List<Scenario.VehicleOrder> orig, int[] perm, StrategySpec spec) {
        sc.vehicles.clear();
        for (int k = 0; k < perm.length; k++) {
            Scenario.VehicleOrder v = orig.get(perm[k]);
            v.seq = k + 1;
            sc.vehicles.add(v);
        }
        PlanSim sim = new PlanSim(sc, spec);
        boolean ok = sim.runToEnd(7.0 * 24 * 3600);
        if (!ok) return Double.MAX_VALUE;
        if (!Validator.check(sc, sim.events).isEmpty()) throw new IllegalStateException("위반");
        return KpiCalculator.compute(sc, sim.events, ok, 0).makespanSec;
    }
}
