package cello.plan;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Arrays;
import java.util.Locale;

/**
 * v0.5 MAKESPAN 최종 검증 실행기(결과 계산용, 규칙 동작 없음). 시나리오마다 FIFO(0.4)·MAKESPAN 0.3·0.4·0.5를
 * 1회 실행해 사건 파일과 KPI를 남기고, 계산시간은 같은 JVM에서 예열 1회 뒤 5회 반복(runKpi)한 중앙값·최소·최대를 적는다.
 * 사용: java -cp out cello.plan.FinalEvalV05 <출력 폴더> <맵 폴더> <시나리오 폴더>...
 * 출력: <출력 폴더>/<시나리오>__<전략>__<버전>.json(사건), results.jsonl(한 줄 = 실행 하나)
 */
public final class FinalEvalV05 {
    private FinalEvalV05() {}

    static final String[][] SPECS = {{"FIFO", "0.4.0-draft"}, {"MAKESPAN", "0.3.0-draft"}, {"MAKESPAN", "0.4.0-draft"}, {"MAKESPAN", "0.5.0-draft"}};

    public static void main(String[] args) throws Exception {
        Path out = Paths.get(args[0]);
        Files.createDirectories(out);
        StrategyRunner.Options o = new StrategyRunner.Options();
        o.agvCount = 12;
        o.bufferSize = 3;
        o.mapDir = Paths.get(args[1]);
        o.agvSpeedCmPerSec = 40;
        StringBuilder lines = new StringBuilder();
        for (int a = 2; a < args.length; a++) {
            Path dir = Paths.get(args[a]);
            String sc = dir.getFileName().toString();
            for (String[] s : SPECS) {
                StrategySpec spec = new StrategySpec(s[0], s[1]);
                StrategyRunner.Result r = StrategyRunner.run(dir, o, spec);
                String tag = sc + "__" + s[0] + "__" + s[1].substring(0, 3);
                StrategyRunner.writeEvents(r, out.resolve(tag + ".json"));
                StrategyRunner.runKpi(dir, o, spec); // 예열
                double[] ms = new double[5];
                for (int i = 0; i < 5; i++) ms[i] = StrategyRunner.runKpi(dir, o, spec).computeMillis;
                double[] sorted = ms.clone();
                Arrays.sort(sorted);
                lines.append(String.format(Locale.ROOT,
                    "{\"scenario\":\"%s\",\"strategy\":\"%s\",\"ruleSetVersion\":\"%s\",\"violations\":%d,\"timeMedianMs\":%.3f,\"timeMinMs\":%.3f,\"timeMaxMs\":%.3f,\"timesMs\":%s,\"kpi\":%s}\n",
                    sc, s[0], s[1], r.violations.size(), sorted[2], sorted[0], sorted[4], Arrays.toString(ms), r.kpi.toJson()));
                System.out.println(tag + " makespan " + r.kpi.makespanSec + " late " + r.kpi.lateCount + " median ms " + sorted[2]);
            }
        }
        Files.write(out.resolve("results.jsonl"), lines.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
    }
}
