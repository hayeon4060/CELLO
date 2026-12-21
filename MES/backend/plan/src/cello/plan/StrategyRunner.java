package cello.plan;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;

/**
 * Spring MES 등 다른 코드가 부르는 입구.
 * 같은 시나리오(주문 풀 + 공장 조건)에 전략만 바꿔 실행하고 KPI와 제약 위반 목록을 돌려준다.
 */
public final class StrategyRunner {
    private StrategyRunner() {}

    /** 실험용 조건 덮어쓰기. 값이 없으면 시나리오 파일 그대로. */
    public static final class Options {
        public Integer agvCount;
        public Integer bufferSize;
        public Path mapDir;
        public double agvSpeedCmPerSec = 40.0;
        public double maxSimSec = 7.0 * 24 * 3600;
    }

    public static final class Result {
        public final StrategySpec spec;
        public final Kpi kpi;
        /** 비어 있으면 공통 운영 규칙(셀 용량·AGV 수·공정 순서·완료 1회)을 모두 지킨 것. */
        public final List<String> violations;
        public final String eventsJson;

        Result(StrategySpec spec, Kpi kpi, List<String> violations, String eventsJson) {
            this.spec = spec;
            this.kpi = kpi;
            this.violations = violations;
            this.eventsJson = eventsJson;
        }
    }

    public static Result run(Path scenarioDir, Options opt, StrategySpec spec) throws IOException {
        Scenario sc = Scenario.load(scenarioDir);
        if (opt != null) sc.override(opt.agvCount, opt.bufferSize, opt.mapDir, opt.agvSpeedCmPerSec);
        long t0 = System.nanoTime();
        PlanSim sim = new PlanSim(sc, spec);
        boolean ok = sim.runToEnd(opt == null ? 7.0 * 24 * 3600 : opt.maxSimSec);
        double ms = (System.nanoTime() - t0) / 1e6;
        Kpi kpi = KpiCalculator.compute(sc, sim.events, ok, ms);
        return new Result(spec, kpi, Validator.check(sc, sim.events), EventsJson.write(sc.runId, sim.events));
    }

    /** 사건 JSON을 만들지 않고 KPI만 구한다(파라미터 탐색용). 위반이 있으면 예외로 알린다. */
    public static Kpi runKpi(Path scenarioDir, Options opt, StrategySpec spec) throws IOException {
        Scenario sc = Scenario.load(scenarioDir);
        if (opt != null) sc.override(opt.agvCount, opt.bufferSize, opt.mapDir, opt.agvSpeedCmPerSec);
        long t0 = System.nanoTime();
        PlanSim sim = new PlanSim(sc, spec);
        boolean ok = sim.runToEnd(opt == null ? 7.0 * 24 * 3600 : opt.maxSimSec);
        double ms = (System.nanoTime() - t0) / 1e6;
        List<String> violations = Validator.check(sc, sim.events);
        if (!violations.isEmpty()) throw new IllegalStateException(spec.toJson() + " " + scenarioDir.getFileName() + ": " + violations.get(0));
        return KpiCalculator.compute(sc, sim.events, ok, ms);
    }

    /** FIFO 기준안을 맨 앞에 두고 요청한 전략을 같은 조건으로 차례로 실행한다. */
    public static List<Result> compare(Path scenarioDir, Options opt, List<StrategySpec> specs) throws IOException {
        List<Result> out = new ArrayList<>();
        for (StrategySpec s : specs) out.add(run(scenarioDir, opt, s));
        return out;
    }

    public static void writeEvents(Result r, Path file) throws IOException {
        if (file.toAbsolutePath().getParent() != null) Files.createDirectories(file.toAbsolutePath().getParent());
        Files.write(file, r.eventsJson.getBytes(StandardCharsets.UTF_8));
    }
}
