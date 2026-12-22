package cello.plan;

import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.List;
import java.util.function.BiConsumer;

/**
 * MES(Spring)가 부르는 계산기 입구. 파일 없이 MES가 주는 work-orders / layout JSON 문자열로 일한다.
 * 확정된 사항은 docs/11이다. 이 클래스의 JSON 모양(runId, inputHash, results)은 아직 MES와 합의 전인 제안이다(docs/15).
 *
 * 하는 일
 *  1. calculate: 같은 주문·자원·조건에 전략별 예상 KPI를 계산한다(필수 주문 판정 포함).
 *  2. instruction: 사용자가 고른 전략을 Unreal에 줄 전략 지시서로 만든다. 투입 순서·시각은 담지 않는다.
 *  3. newLedger: Unreal이 보낸 실적을 받아 중복·누락을 가리고 실행 KPI를 계산한다.
 */
public final class MesBridge {
    private MesBridge() {}

    /** 입력의 고정 지문. 같은 지문이면 같은 주문·자원·조건이다. 예상 KPI와 실행 KPI를 짝지을 때 쓴다. */
    public static String inputHash(String workOrdersJson, String layoutJson, StrategyRunner.Options opt) {
        String cond = opt == null ? "" : opt.agvCount + "|" + opt.bufferSize + "|" + opt.agvSpeedCmPerSec + "|" + (opt.mapDir == null ? "" : opt.mapDir.getFileName());
        return sha256(workOrdersJson + "\n" + layoutJson + "\n" + cond);
    }

    static Scenario scenario(String workOrdersJson, String layoutJson, Path mapRoot, StrategyRunner.Options opt) {
        Scenario sc = Scenario.parse(workOrdersJson, layoutJson, mapRoot);
        if (opt != null) {
            try {
                sc.override(opt.agvCount, opt.bufferSize, opt.mapDir, opt.agvSpeedCmPerSec);
            } catch (java.io.IOException e) {
                throw new java.io.UncheckedIOException(e);
            }
        }
        return sc;
    }

    /**
     * 전략마다 예상 KPI를 계산한다.
     * @param mapRoot 길 표(points.csv, edges.csv) 폴더. layout에 길이 없으면 null
     * @param strategyJsons 전략 지시서 JSON들(docs/11 §2)
     * @return {"runId","inputHash","results":[{"strategy","kpi","violations","required"?}]}
     */
    public static String calculate(String workOrdersJson, String layoutJson, Path mapRoot, StrategyRunner.Options opt, List<String> strategyJsons) {
        return calculate(workOrdersJson, layoutJson, mapRoot, opt, strategyJsons, null);
    }

    /** 위와 같고, 전략마다 예상 사건 JSON(EventsJson)을 eventsSink(strategyId, json)로도 넘긴다. */
    public static String calculate(String workOrdersJson, String layoutJson, Path mapRoot, StrategyRunner.Options opt, List<String> strategyJsons, BiConsumer<String, String> eventsSink) {
        Scenario first = scenario(workOrdersJson, layoutJson, mapRoot, opt);
        StringBuilder b = new StringBuilder("{\"runId\": ").append(Json.quote(first.runId == null ? "" : first.runId));
        b.append(", \"inputHash\": ").append(Json.quote(inputHash(workOrdersJson, layoutJson, opt)));
        b.append(", \"results\": [");
        boolean firstItem = true;
        for (String json : strategyJsons) {
            StrategySpec spec = StrategySpec.fromJson(json);
            Scenario sc = scenario(workOrdersJson, layoutJson, mapRoot, opt);
            long t0 = System.nanoTime();
            PlanSim sim = new PlanSim(sc, spec);
            boolean ok = sim.runToEnd(opt == null ? 7.0 * 24 * 3600 : opt.maxSimSec);
            double ms = (System.nanoTime() - t0) / 1e6;
            if (eventsSink != null) eventsSink.accept(spec.strategyId, EventsJson.write(sc.runId, sim.events));
            List<String> violations = Validator.check(sc, sim.events);
            Kpi kpi = KpiCalculator.compute(sc, sim.events, ok, ms);
            b.append(firstItem ? "" : ", ").append("{\"strategy\": ").append(spec.toJson());
            b.append(", \"kpi\": ").append(kpi.toJson()).append(", \"violations\": [");
            for (int i = 0; i < violations.size(); i++) b.append(i == 0 ? "" : ", ").append(Json.quote(violations.get(i)));
            b.append("]");
            if (!spec.requiredOrderIds.isEmpty()) b.append(", \"required\": ").append(requiredJson(RequiredReport.compute(sc, sim.events, new ArrayList<>(spec.requiredOrderIds))));
            b.append("}");
            firstItem = false;
        }
        return b.append("]}").toString();
    }

    static String requiredJson(RequiredReport rep) {
        boolean proven = false;
        for (RequiredReport.Item it : rep.items) if (it.status.equals("PROVEN_IMPOSSIBLE")) proven = true;
        String status = rep.lateCount == 0 ? "ALL_REQUIRED_MET" : proven ? "PROVEN_IMPOSSIBLE" : "BEST_FOUND_NOT_PROVEN";
        StringBuilder b = new StringBuilder("{\"status\": ").append(Json.quote(status)).append(", \"lateCount\": ").append(rep.lateCount);
        b.append(", \"totalTardinessSec\": ").append(rep.totalTardinessSec).append(", \"items\": [");
        for (int i = 0; i < rep.items.size(); i++) {
            RequiredReport.Item it = rep.items.get(i);
            b.append(i == 0 ? "" : ", ").append("{\"orderId\": ").append(Json.quote(it.orderId)).append(", \"dueSec\": ").append(it.dueSec);
            b.append(", \"completedSec\": ").append(it.completedSec).append(", \"tardinessSec\": ").append(it.tardinessSec);
            b.append(", \"lowerBoundSec\": ").append(it.lowerBoundSec).append(", \"status\": ").append(Json.quote(it.status)).append("}");
        }
        return b.append("]}").toString();
    }

    /**
     * Unreal에 줄 전략 지시서. 주문 풀은 work-orders가 따로 준다. 투입 순서·시각은 담지 않는다.
     * runId와 inputHash를 같이 실어, 나중에 받는 실적을 이 지시와 짝지을 수 있다.
     */
    public static String instruction(String runId, String inputHash, String strategyJson) {
        StrategySpec spec = StrategySpec.fromJson(strategyJson);
        String s = spec.toJson();
        return "{\"runId\": " + Json.quote(runId) + ", \"inputHash\": " + Json.quote(inputHash) + ", \"strategy\": " + s + "}";
    }

    /** 실적을 받는 장부를 만든다. */
    public static ActualsLedger newLedger(String workOrdersJson, String layoutJson, Path mapRoot, StrategyRunner.Options opt, String strategyJson) {
        Scenario sc = scenario(workOrdersJson, layoutJson, mapRoot, opt);
        return new ActualsLedger(sc, inputHash(workOrdersJson, layoutJson, opt), StrategySpec.fromJson(strategyJson));
    }

    static String sha256(String text) {
        try {
            byte[] d = MessageDigest.getInstance("SHA-256").digest(text.getBytes(StandardCharsets.UTF_8));
            StringBuilder b = new StringBuilder();
            for (byte x : d) b.append(String.format("%02x", x));
            return b.toString();
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    static List<String> list(String... xs) {
        return new ArrayList<>(List.of(xs));
    }
}
