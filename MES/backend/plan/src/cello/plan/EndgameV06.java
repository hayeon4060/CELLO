package cello.plan;

import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * v0.6 실험(A안, 끝부분 재최적화) 시제품. 규칙 코드는 바꾸지 않는다.
 * 1) v0.5 MAKESPAN을 한 번 돌려 병목 계획(차량별 병목 셀·순위)을 얻는다.
 * 2) 계획 순위가 가장 늦은 K대만 대상으로, 두 차의 순위·셀 맞바꾸기와 한 차의 셀 바꾸기를 PlanSim으로 다시 계산한다.
 *    완료시간이 줄고 지연 대수·총 지연이 늘지 않으면 받아들인다(첫 개선 채택, 개선이 없을 때까지 또는 예산까지).
 * 사용: java cello.plan.EndgameV06 <시나리오> <map> K 예산
 */
public final class EndgameV06 {
    static StrategyRunner.Options opt(Path map) {
        StrategyRunner.Options o = new StrategyRunner.Options();
        o.agvCount = 12;
        o.bufferSize = 3;
        o.mapDir = map;
        o.agvSpeedCmPerSec = 40;
        return o;
    }

    static StrategySpec spec(int[] cell, double[] pos) {
        StrategySpec s = new StrategySpec("MAKESPAN", StrategySpec.V05);
        for (int k = 0; k < cell.length; k++) {
            s.with("bnPos_" + k, pos[k]);
            s.with("bnCell_" + k, cell[k]);
        }
        return s;
    }

    static Kpi sim(Scenario sc, StrategySpec s) {
        PlanSim sim = new PlanSim(sc, s);
        boolean ok = sim.runToEnd(7.0 * 24 * 3600);
        return KpiCalculator.compute(sc, sim.events, ok, 0);
    }

    static boolean better(Kpi a, Kpi b) {
        return a.completed == b.completed && a.makespanSec < b.makespanSec - 1e-9 && a.lateCount <= b.lateCount && a.totalTardinessSec <= b.totalTardinessSec + 1e-9;
    }

    /** v0.5 대비 완료·지연 대수·총 지연이 나빠지지 않음. */
    static boolean ok(Kpi a, Kpi base) {
        return a.completed == base.completed && a.lateCount <= base.lateCount && a.totalTardinessSec <= base.totalTardinessSec + 1e-9;
    }

    public static void main(String[] a) throws Exception {
        Path dir = Paths.get(a[0]);
        Path map = Paths.get(a[1]);
        int K = Integer.parseInt(a[2]);
        int budget = Integer.parseInt(a[3]);
        long t0 = System.nanoTime();
        Scenario sc = Scenario.load(dir);
        sc.override(12, 3, map, 40);
        PlanSim base = new PlanSim(sc, new StrategySpec("MAKESPAN", StrategySpec.V05));
        base.runToEnd(7.0 * 24 * 3600);
        Kpi k05 = KpiCalculator.compute(sc, base.events, true, 0);
        BottleneckPlan p = base.madePlan();
        if (p == null) {
            System.out.println("{\"scenario\":\"" + dir.getFileName() + "\",\"plan\":null,\"v05\":" + k05.makespanSec + "}");
            return;
        }
        int n = p.cellOf.length;
        double[] tailOf = new double[n], headOf = new double[n];
        Arrays.fill(tailOf, 1e18);
        Arrays.fill(headOf, 1e18);
        for (BottleneckPlan.Job j : base.planJobs()) { tailOf[j.vehicle] = j.tail; headOf[j.vehicle] = j.head; }
        int[] cell = p.cellOf.clone();
        double[] pos = p.pos.clone();
        Kpi cur = sim(sc, spec(cell, pos));
        double replay = cur.makespanSec;
        Integer[] idx = new Integer[n];
        for (int i = 0; i < n; i++) idx[i] = i;
        int sims = 1, acc = 0;
        boolean improved = true;
        java.util.Random rnd = new java.util.Random(a.length > 4 ? Long.parseLong(a[4]) : 1L);
        Kpi best = cur;
        int[] bestCell = cell.clone();
        double[] bestPos = pos.clone();
        int kicks = 0;
        while (sims < budget) {
            if (!improved) {
                // 수렴: 지금까지 최선에서 무작위로 병목 차 두 대의 순위·셀을 맞바꾼 뒤 다시 오른다(반복 지역 탐색)
                if (ok(cur, k05) && cur.makespanSec < best.makespanSec) { best = cur; bestCell = cell.clone(); bestPos = pos.clone(); }
                if (a.length <= 5 || kicks >= Integer.parseInt(a[5])) break;
                System.arraycopy(bestCell, 0, cell, 0, n);
                System.arraycopy(bestPos, 0, pos, 0, n);
                List<Integer> bn = new ArrayList<>();
                for (int i = 0; i < n; i++) if (cell[i] >= 0 && pos[i] < 1e11) bn.add(i);
                for (int r = 0; r < 2; r++) {
                    int x = bn.get(rnd.nextInt(bn.size())), y = bn.get(rnd.nextInt(bn.size()));
                    double t = pos[x]; pos[x] = pos[y]; pos[y] = t;
                    int c = cell[x]; cell[x] = cell[y]; cell[y] = c;
                }
                cur = sim(sc, spec(cell, pos));
                sims++;
                kicks++;
            }
            improved = false;
            Integer[] o = idx.clone();
            Arrays.sort(o, (x, y) -> Double.compare(pos[y], pos[x]));
            List<Integer> last = new ArrayList<>();
            for (int i = 0; i < n && last.size() < K; i++) if (cell[o[i]] >= 0 && pos[o[i]] < 1e11) last.add(o[i]);
            List<int[]> moves = new ArrayList<>();
            for (int i = 0; i < last.size(); i++) {
                moves.add(new int[] {last.get(i), -1});
                for (int j = i + 1; j < last.size(); j++) moves.add(new int[] {last.get(i), last.get(j)});
            }
            int[] cells = Arrays.stream(cell).filter(c -> c >= 0).distinct().sorted().toArray();
            // 끝/앞 옮기기: 꼬리(또는 head)가 짧은 차 M대를 각 셀의 맨 끝(맨 앞)으로
            Integer[] byTail = idx.clone(), byHead = idx.clone();
            Arrays.sort(byTail, (x, y) -> Double.compare(tailOf[x], tailOf[y]));
            Arrays.sort(byHead, (x, y) -> Double.compare(headOf[x], headOf[y]));
            int M = Integer.getInteger("M", 12);
            for (int i = 0, got = 0; i < n && got < M; i++) if (cell[byTail[i]] >= 0) { got++; for (int c : cells) moves.add(new int[] {byTail[i], -2, c}); }
            for (int i = 0, got = 0; i < n && got < M; i++) if (cell[byHead[i]] >= 0) { got++; for (int c : cells) moves.add(new int[] {byHead[i], -3, c}); }
            for (int[] m : moves) {
                if (sims >= budget) break;
                int[] c2 = cell.clone();
                double[] p2 = pos.clone();
                if (m[1] == -2 || m[1] == -3) {
                    double ext = m[1] == -2 ? -1e18 : 1e18;
                    for (int k = 0; k < n; k++) if (c2[k] >= 0 && p2[k] < 1e11) ext = m[1] == -2 ? Math.max(ext, p2[k]) : Math.min(ext, p2[k]);
                    p2[m[0]] = m[1] == -2 ? ext + 1 : ext - 1;
                    c2[m[0]] = m[2];
                } else if (m[1] < 0) {
                    c2[m[0]] = c2[m[0]] == cells[0] ? cells[cells.length - 1] : cells[0];
                } else {
                    double t = p2[m[0]]; p2[m[0]] = p2[m[1]]; p2[m[1]] = t;
                    int c = c2[m[0]]; c2[m[0]] = c2[m[1]]; c2[m[1]] = c;
                }
                Kpi k = sim(sc, spec(c2, p2));
                sims++;
                if (better(k, cur)) {
                    cur = k;
                    System.arraycopy(c2, 0, cell, 0, n);
                    System.arraycopy(p2, 0, pos, 0, n);
                    acc++;
                    improved = true;
                    break;
                }
            }
        }
        if (ok(cur, k05) && cur.makespanSec < best.makespanSec) { best = cur; bestCell = cell.clone(); bestPos = pos.clone(); }
        cur = best;
        double ms = (System.nanoTime() - t0) / 1e6;
        int viol = -1;
        String evOut = System.getProperty("events");
        if (evOut != null) {
            // 최선 해를 다시 실행해 Validator 위반 수를 세고 사건 파일을 남긴다(계산시간에는 넣지 않음)
            PlanSim fin = new PlanSim(sc, spec(bestCell, bestPos));
            fin.runToEnd(7.0 * 24 * 3600);
            viol = Validator.check(sc, fin.events).size();
            java.nio.file.Files.write(Paths.get(evOut), EventsJson.write(sc.runId, fin.events).getBytes(java.nio.charset.StandardCharsets.UTF_8));
        }
        System.out.println(String.format(java.util.Locale.ROOT,
            "{\"scenario\":\"%s\",\"v05\":%.0f,\"replay\":%.0f,\"v06a\":%.0f,\"late05\":%d,\"late06\":%d,\"tard05\":%.0f,\"tard06\":%.0f,\"sims\":%d,\"accepted\":%d,\"ms\":%.0f,\"violations\":%d}",
            dir.getFileName(), k05.makespanSec, replay, cur.makespanSec, k05.lateCount, cur.lateCount, k05.totalTardinessSec, cur.totalTardinessSec, sims, acc, ms, viol));
    }
}
