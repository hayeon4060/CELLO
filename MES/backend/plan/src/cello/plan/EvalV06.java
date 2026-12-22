package cello.plan;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

/**
 * 검증 전용 비교 실행기(규칙 동작 없음): 한 시나리오에서 FIFO와 v0.6 후보(MAKESPAN)를 같은 조건으로 계산한다.
 * v0.6 후보 = RefineV06과 같은 규칙: v0.5 계획(1회)과 끝부분 재배치 계획(bnRefine=1, 1회)을 계산해
 *   v0.5보다 지연 대수·총 지연이 늘지 않으면서 완료시간이 짧은 쪽, 아니면 v0.5. v0.6에서 달라진 전략은 MAKESPAN뿐이다.
 * v0.5 MAKESPAN 값도 함께 낸다(문제 D 납기 상한·protocol 회귀용).
 * 시간: 같은 JVM에서 1회(cold) + 5회 반복 중앙값(warm). FIFO·v0.5 = 계획 계산(PlanSim 생성~끝)만.
 *   v0.6 = 계획 계산 2회 + 고르는 데 필요한 KPI 계산 2회(v0.6 결정에 필요한 전부). 입력 읽기, 제약 검사(Validator), 사건 파일 쓰기는 제외.
 * 사용: java -cp out cello.plan.EvalV06 <시나리오 폴더> <출력 폴더> [--agv N --buffer N --map 폴더 --speed cm/s]
 *   조건을 주지 않으면 시나리오 파일의 값을 그대로 쓴다.
 * 출력: 한 줄 JSON, <출력 폴더>/<시나리오>.FIFO.events.json, .V06.events.json, .V05.events.json
 */
public final class EvalV06 {
    static final class R {
        Kpi kpi;
        int violations;
        List<PlanSim.Event> events;
    }

    static R run(Scenario sc, StrategySpec s) {
        PlanSim sim = new PlanSim(sc, s);
        boolean ok = sim.runToEnd(7.0 * 24 * 3600);
        R r = new R();
        r.kpi = KpiCalculator.compute(sc, sim.events, ok, 0);
        r.violations = Validator.check(sc, sim.events).size();
        r.events = sim.events;
        return r;
    }

    static Kpi plan(Scenario sc, StrategySpec s) {
        PlanSim sim = new PlanSim(sc, s);
        boolean ok = sim.runToEnd(7.0 * 24 * 3600);
        return KpiCalculator.compute(sc, sim.events, ok, 0);
    }

    static void planOnly(Scenario sc, StrategySpec s) {
        new PlanSim(sc, s).runToEnd(7.0 * 24 * 3600);
    }

    static double timeMs(Runnable f) {
        long t0 = System.nanoTime();
        f.run();
        return (System.nanoTime() - t0) / 1e6;
    }

    static String kpiJson(R r, double[] t) {
        double cold = t[0];
        double[] w = Arrays.copyOfRange(t, 1, 6);
        double[] ws = w.clone();
        Arrays.sort(ws);
        double warm = ws[2];
        StringBuilder runs = new StringBuilder();
        for (int i = 0; i < 5; i++) runs.append(i == 0 ? "" : ",").append(String.format(Locale.ROOT, "%.1f", w[i]));
        Kpi k = r.kpi;
        double uph = k.makespanSec > 0 ? k.completed * 3600.0 / k.makespanSec : 0;
        return String.format(Locale.ROOT,
            "{\"makespanSec\":%.0f,\"vehicles\":%d,\"completed\":%d,\"uph\":%.4f,\"setupCount\":%d,\"setupTotalSec\":%.0f,\"lateCount\":%d,\"totalTardinessSec\":%.0f,\"violations\":%d,\"utilSpreadPct\":%.3f,\"msCold\":%.1f,\"msWarm5\":[%s],\"msWarmMedian5\":%.1f}",
            k.makespanSec, k.vehicles, k.completed, uph, k.setupCount, k.setupTotalSec, k.lateCount, k.totalTardinessSec, r.violations, k.cellUtilSpreadPct, cold, runs, warm);
    }

    /** [첫 회(cold), 이어서 5회]. */
    static double[] times(Runnable f) {
        double[] t = new double[6];
        for (int i = 0; i < 6; i++) t[i] = timeMs(f);
        return t;
    }

    public static void main(String[] a) throws Exception {
        Path dir = Paths.get(a[0]);
        Path out = Paths.get(a[1]);
        Files.createDirectories(out);
        Integer agv = null, buf = null;
        Path map = null;
        double speed = -1;
        for (int k = 2; k < a.length; k++) {
            switch (a[k]) {
                case "--agv": agv = Integer.parseInt(a[++k]); break;
                case "--buffer": buf = Integer.parseInt(a[++k]); break;
                case "--map": map = Paths.get(a[++k]); break;
                case "--speed": speed = Double.parseDouble(a[++k]); break;
                default: throw new IllegalArgumentException(a[k]);
            }
        }
        Scenario sc = Scenario.load(dir);
        if (agv != null || buf != null || map != null || speed > 0) sc.override(agv, buf, map, speed > 0 ? speed : 40.0);
        StrategySpec fifo = new StrategySpec("FIFO", StrategySpec.V05);
        StrategySpec v05 = new StrategySpec("MAKESPAN", StrategySpec.V05);
        StrategySpec ref = new StrategySpec("MAKESPAN", StrategySpec.V05).with("bnRefine", 1);
        R rf = run(sc, fifo);
        R r5 = run(sc, v05);
        R rr = run(sc, ref);
        boolean useR = rr.violations == 0 && EndgameV06.ok(rr.kpi, r5.kpi) && rr.kpi.makespanSec < r5.kpi.makespanSec;
        R r6 = useR ? rr : r5;
        double[] tf = times(() -> planOnly(sc, fifo));
        double[] t5 = times(() -> planOnly(sc, v05));
        double[] t6 = times(() -> { Kpi x = plan(sc, v05); Kpi y = plan(sc, ref); if (EndgameV06.ok(y, x) && y.makespanSec < x.makespanSec) x = y; });
        String name = dir.getFileName().toString();
        Files.write(out.resolve(name + ".FIFO.events.json"), EventsJson.write(sc.runId, rf.events).getBytes(java.nio.charset.StandardCharsets.UTF_8));
        Files.write(out.resolve(name + ".V05.events.json"), EventsJson.write(sc.runId, r5.events).getBytes(java.nio.charset.StandardCharsets.UTF_8));
        Files.write(out.resolve(name + ".V06.events.json"), EventsJson.write(sc.runId, r6.events).getBytes(java.nio.charset.StandardCharsets.UTF_8));
        System.out.println(String.format(Locale.ROOT, "{\"scenario_id\":\"%s\",\"fifo\":%s,\"v05\":%s,\"v06\":%s,\"v06_used\":\"%s\",\"refine_makespanSec\":%.0f}",
            name, kpiJson(rf, tf), kpiJson(r5, t5), kpiJson(r6, t6), useR ? "bnRefine=1" : "v0.5", rr.kpi.makespanSec));
    }
}
