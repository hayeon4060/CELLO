package cello.plan;

import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.List;
import java.util.Locale;

/**
 * 검증 전용(규칙 동작 없음): v0.7 후보 탐색용 자료 수집. 병목 계획을 한 번 계산해(BottleneckPlan.makeAll)
 * 후보 계획 각각을 고정 계획으로 넣어 PlanSim으로 끝까지 계산하고, 후보별 KPI·위반 수·계산 시간을 기록한다.
 * 고르는 규칙(어떤 후보 묶음을 쓸지)은 이 기록으로 따로 평가한다. 첫 후보(k0.r0) = v0.5 계획.
 * 시간: makeMs = 병목 계획 계산(후보 목록 생성 포함) 1회, 후보 simMs = PlanSim 생성~끝 + KPI(같은 JVM, 두 번째 측정값).
 * 사용: java -cp out cello.plan.EvalCand <시나리오> --agv N --buffer N --map 폴더 --speed cm/s [--k 3]
 */
public final class EvalCand {
    public static void main(String[] a) throws Exception {
        Path dir = Paths.get(a[0]);
        Integer agv = null, buf = null;
        Path map = null;
        double speed = -1;
        int k = 3;
        for (int i = 1; i < a.length; i++) {
            switch (a[i]) {
                case "--agv": agv = Integer.parseInt(a[++i]); break;
                case "--buffer": buf = Integer.parseInt(a[++i]); break;
                case "--map": map = Paths.get(a[++i]); break;
                case "--speed": speed = Double.parseDouble(a[++i]); break;
                case "--k": k = Integer.parseInt(a[++i]); break;
                default: throw new IllegalArgumentException(a[i]);
            }
        }
        Scenario sc = Scenario.load(dir);
        if (agv != null || buf != null || map != null || speed > 0) sc.override(agv, buf, map, speed > 0 ? speed : 40.0);
        StrategySpec v05 = new StrategySpec("MAKESPAN", StrategySpec.V05);
        Kpi k05 = EvalV06.plan(sc, v05);
        List<BottleneckPlan> cands = null;
        double makeMs = 0;
        for (int rep = 0; rep < 2; rep++) {
            long t0 = System.nanoTime();
            PlanSim s0 = new PlanSim(sc, new StrategySpec("MAKESPAN", StrategySpec.V05).with("bnPlan", 0));
            cands = s0.buildPlanCandidates(k, true);
            makeMs = (System.nanoTime() - t0) / 1e6;
        }
        StringBuilder sb = new StringBuilder();
        for (int c = 0; c < cands.size(); c++) {
            BottleneckPlan p = cands.get(c);
            StrategySpec sp = EndgameV06.spec(p.cellOf, p.pos);
            Kpi kp = null;
            double ms = 0;
            for (int rep = 0; rep < 2; rep++) {
                long t0 = System.nanoTime();
                kp = EvalV06.plan(sc, sp);
                ms = (System.nanoTime() - t0) / 1e6;
            }
            PlanSim chk = new PlanSim(sc, sp);
            chk.runToEnd(7.0 * 24 * 3600);
            int viol = Validator.check(sc, chk.events).size();
            sb.append(c == 0 ? "" : ",").append(String.format(Locale.ROOT,
                "{\"tag\":\"%s\",\"makespanSec\":%.0f,\"completed\":%d,\"lateCount\":%d,\"totalTardinessSec\":%.0f,\"violations\":%d,\"simMs\":%.1f}",
                p.tag, kp.makespanSec, kp.completed, kp.lateCount, kp.totalTardinessSec, viol, ms));
        }
        System.out.println(String.format(Locale.ROOT,
            "{\"scenario_id\":\"%s\",\"v05\":{\"makespanSec\":%.0f,\"completed\":%d,\"lateCount\":%d,\"totalTardinessSec\":%.0f},\"makeMs\":%.1f,\"cands\":[%s]}",
            dir.getFileName(), k05.makespanSec, k05.completed, k05.lateCount, k05.totalTardinessSec, makeMs, sb));
    }
}
