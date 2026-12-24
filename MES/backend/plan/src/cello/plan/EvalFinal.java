package cello.plan;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Locale;

/**
 * 검증 전용 비교 실행기(규칙 동작 없음): 한 시나리오에서 FIFO, v0.5 MAKESPAN, v0.7 후보(PlanV07)를 같은 조건으로 계산한다.
 * 시간: 같은 JVM에서 1회(cold) + 5회 반복 중앙값(warm). FIFO·v0.5 = PlanSim 생성~끝. v0.7 = PlanV07.run 전체(계획 1회 + 후보·탐색 계산 전부).
 *   입력 읽기, 제약 검사(Validator), 사건 파일 쓰기는 제외.
 * 사용: java -cp out cello.plan.EvalFinal <시나리오> <출력 폴더> [--agv N --buffer N --map 폴더 --speed cm/s]
 * 출력: 한 줄 JSON, <출력 폴더>/<시나리오>.FIFO/.V05/.V07.events.json
 */
public final class EvalFinal {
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
        EvalV06.R rf = EvalV06.run(sc, fifo);
        EvalV06.R r5 = EvalV06.run(sc, v05);
        PlanV07.Out o = PlanV07.run(sc);
        EvalV06.R r7 = EvalV06.run(sc, o.plan == null ? v05 : PlanV07.specOf(o.plan));
        if (r7.kpi.makespanSec != o.kpi.makespanSec) throw new IllegalStateException("재계산 불일치");
        if (o.base.makespanSec != r5.kpi.makespanSec || o.base.totalTardinessSec != r5.kpi.totalTardinessSec) throw new IllegalStateException("기준 불일치");
        double[] tf = EvalV06.times(() -> EvalV06.planOnly(sc, fifo));
        double[] t5 = EvalV06.times(() -> EvalV06.planOnly(sc, v05));
        double[] t7 = EvalV06.times(() -> PlanV07.run(sc));
        String name = dir.getFileName().toString();
        Files.write(out.resolve(name + ".FIFO.events.json"), EventsJson.write(sc.runId, rf.events).getBytes(java.nio.charset.StandardCharsets.UTF_8));
        Files.write(out.resolve(name + ".V05.events.json"), EventsJson.write(sc.runId, r5.events).getBytes(java.nio.charset.StandardCharsets.UTF_8));
        Files.write(out.resolve(name + ".V07.events.json"), EventsJson.write(sc.runId, r7.events).getBytes(java.nio.charset.StandardCharsets.UTF_8));
        System.out.println(String.format(Locale.ROOT, "{\"scenario_id\":\"%s\",\"fifo\":%s,\"v05\":%s,\"v07\":%s,\"v07_used\":\"%s\",\"v07_sims\":%d}",
            name, EvalV06.kpiJson(rf, tf), EvalV06.kpiJson(r5, t5), EvalV06.kpiJson(r7, t7), o.used, o.sims));
    }
}
