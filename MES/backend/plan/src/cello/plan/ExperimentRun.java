package cello.plan;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.time.OffsetDateTime;
import java.time.temporal.ChronoUnit;
import java.util.List;

/**
 * 실험 원시값 기록용 실행기. 작업 목록을 한 스레드로 차례로 실행해 실행마다 KPI를 한 줄(JSON)로 쓴다.
 * 작업 목록은 탭으로 구분한다: 키, 시나리오 폴더, 전략 지시서 JSON(StrategySpec.fromJson).
 * 직접 쓰지 않고 scripts/record_experiment.py가 부른다.
 * 사용: java -cp out cello.plan.ExperimentRun <작업 목록> <출력 JSONL> <AGV 대수> <버퍼 칸> <지도 폴더> <속도 cm/s>
 */
public final class ExperimentRun {
    private static final int WARMUP_RUNS = 20;

    private ExperimentRun() {}

    public static void main(String[] args) throws Exception {
        StrategyRunner.Options opt = new StrategyRunner.Options();
        opt.agvCount = Integer.parseInt(args[2]);
        opt.bufferSize = Integer.parseInt(args[3]);
        opt.mapDir = Paths.get(args[4]);
        opt.agvSpeedCmPerSec = Double.parseDouble(args[5]);
        List<String> jobs = Files.readAllLines(Paths.get(args[0]), StandardCharsets.UTF_8);
        // 계산시간에 JIT 준비 시간이 섞이지 않게 먼저 돌려 둔다.
        for (int k = 0; k < WARMUP_RUNS; k++) run(jobs.get(k % jobs.size()), opt);
        StringBuilder out = new StringBuilder();
        for (String job : jobs) {
            StrategyRunner.Result r = run(job, opt);
            out.append("{\"key\": ").append(Json.quote(job.split("\t")[0]))
                .append(", \"finishedAt\": ").append(Json.quote(OffsetDateTime.now().truncatedTo(ChronoUnit.SECONDS).toString()))
                .append(", \"spec\": ").append(r.spec.toJson())
                .append(", \"violations\": ").append(r.violations.size())
                .append(", \"kpi\": ").append(r.kpi.toJson()).append("}\n");
        }
        Files.write(Paths.get(args[1]), out.toString().getBytes(StandardCharsets.UTF_8));
    }

    private static StrategyRunner.Result run(String job, StrategyRunner.Options opt) throws Exception {
        String[] c = job.split("\t");
        return StrategyRunner.run(Paths.get(c[1]), opt, StrategySpec.fromJson(c[2]));
    }
}
