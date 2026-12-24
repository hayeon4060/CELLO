package cello.plan;

import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.List;
import java.util.Locale;

/**
 * 검증 전용(규칙 동작 없음): 개선 1(후보 묶음 선택) 뒤 개선 2(BnSearch)를 돌려 평가 횟수별 최선 완료시간과 시간을 기록한다.
 * 후보 묶음: BottleneckPlan.makeAll(k, inside=false) = 나눔 순위 0..k-1 × 끝부분 재배치 없음/있음.
 * 사용: java -cp out cello.plan.EvalSearch <시나리오> --agv N --buffer N --map 폴더 --speed cm/s [--k 3] [--budget 200] [--seed 1]
 */
public final class EvalSearch {
    public static void main(String[] a) throws Exception {
        Path dir = Paths.get(a[0]);
        Integer agv = null, buf = null;
        Path map = null;
        double speed = -1;
        int k = 3, budget = 200, surIters = 30, surM = 5;
        long seed = 1;
        for (int i = 1; i < a.length; i++) {
            switch (a[i]) {
                case "--agv": agv = Integer.parseInt(a[++i]); break;
                case "--buffer": buf = Integer.parseInt(a[++i]); break;
                case "--map": map = Paths.get(a[++i]); break;
                case "--speed": speed = Double.parseDouble(a[++i]); break;
                case "--k": k = Integer.parseInt(a[++i]); break;
                case "--budget": budget = Integer.parseInt(a[++i]); break;
                case "--seed": seed = Long.parseLong(a[++i]); break;
                case "--sur": surIters = Integer.parseInt(a[++i]); break;
                case "--surm": surM = Integer.parseInt(a[++i]); break;
                default: throw new IllegalArgumentException(a[i]);
            }
        }
        Scenario sc = Scenario.load(dir);
        if (agv != null || buf != null || map != null || speed > 0) sc.override(agv, buf, map, speed > 0 ? speed : 40.0);
        long t0 = System.nanoTime();
        PlanSim s0 = new PlanSim(sc, new StrategySpec("MAKESPAN", StrategySpec.V05).with("bnPlan", 0));
        List<BottleneckPlan> cands = s0.buildPlanCandidates(k, false);
        double makeMs = (System.nanoTime() - t0) / 1e6;
        BnSearch.Eval ev = p -> EvalV06.plan(sc, EndgameV06.spec(p.cellOf, p.pos));
        long t1 = System.nanoTime();
        Kpi base = ev.run(cands.get(0));
        BottleneckPlan best = cands.get(0);
        Kpi bk = base;
        for (int c = 1; c < cands.size(); c++) {
            Kpi x = ev.run(cands.get(c));
            if (BnSearch.ok(x, base) && x.makespanSec < bk.makespanSec) { best = cands.get(c); bk = x; }
        }
        double candMs = (System.nanoTime() - t1) / 1e6;
        double candBest = bk.makespanSec;
        // 개선 3: 예상 점수 반복 지역 탐색 → 상위 m개를 실제 계산
        long t3 = System.nanoTime();
        List<List<List<BottleneckPlan.Job>>> starts = new java.util.ArrayList<>();
        for (BottleneckPlan c : cands) starts.add(BnSearch.seqOf(c, s0.planJobs(), s0.lastCells));
        double[] e0 = BnSearch.estimate(starts.get(0), s0.lastSetup);
        List<List<List<BottleneckPlan.Job>>> sur = BnSearch.surrogate(starts, s0.lastSetup, e0[1], e0[2], surIters, surM, seed);
        double surMs = (System.nanoTime() - t3) / 1e6;
        long t4 = System.nanoTime();
        String surBest = "";
        int surWin = 0;
        for (List<List<BottleneckPlan.Job>> sq : sur) {
            BottleneckPlan p = BottleneckPlan.toPlan(sq, s0.lastSetup, s0.lastCells, best.pos.length, 0, new double[] {0, 0, 0});
            Kpi x = ev.run(p);
            if (System.getProperty("dbg") != null) System.err.println("sur est " + java.util.Arrays.toString(BnSearch.estimate(sq, s0.lastSetup)) + " sim " + x.makespanSec + " late " + x.lateCount + " tard " + x.totalTardinessSec + " base " + base.lateCount + "/" + base.totalTardinessSec);
            if (BnSearch.ok(x, base) && x.makespanSec < bk.makespanSec) { best = p; bk = x; surWin++; }
        }
        double surSimMs = (System.nanoTime() - t4) / 1e6;
        double afterSur = bk.makespanSec;
        long t2 = System.nanoTime();
        BnSearch.Result r = BnSearch.run(best, bk, base, s0.planJobs(), s0.lastSetup, s0.lastCells, best.pos.length, budget, seed, ev);
        double searchMs = (System.nanoTime() - t2) / 1e6;
        PlanSim chk = new PlanSim(sc, EndgameV06.spec(r.plan.cellOf, r.plan.pos));
        chk.runToEnd(7.0 * 24 * 3600);
        int viol = Validator.check(sc, chk.events).size();
        StringBuilder tr = new StringBuilder();
        for (int i = 0; i < r.trace.size(); i++) tr.append(i == 0 ? "" : ",").append(String.format(Locale.ROOT, "%.0f", r.trace.get(i)));
        System.out.println(String.format(Locale.ROOT,
            "{\"scenario_id\":\"%s\",\"v05\":%.0f,\"cand\":%.0f,\"nCands\":%d,\"afterSur\":%.0f,\"surWin\":%d,\"surMs\":%.1f,\"surSimMs\":%.1f,\"final\":%.0f,\"lateCount\":%d,\"totalTardinessSec\":%.0f,\"completed\":%d,\"violations\":%d,\"base_late\":%d,\"base_tard\":%.0f,\"makeMs\":%.1f,\"candMs\":%.1f,\"searchMs\":%.1f,\"evals\":%d,\"trace\":[%s]}",
            dir.getFileName(), base.makespanSec, candBest, cands.size(), afterSur, surWin, surMs, surSimMs, r.kpi.makespanSec, r.kpi.lateCount, r.kpi.totalTardinessSec, r.kpi.completed, viol,
            base.lateCount, base.totalTardinessSec, makeMs, candMs, searchMs, r.evals, tr));
    }
}
