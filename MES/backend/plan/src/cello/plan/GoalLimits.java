package cello.plan;

import java.time.Duration;
import java.time.LocalTime;
import java.time.OffsetDateTime;
import java.util.ArrayList;
import java.util.Map;

public final class GoalLimits {
    private final LocalTime latest;
    private final Double slack;
    private final Double setups;
    private final Double spread;

    public GoalLimits(Map<String, Object> values) {
        Map<String, Object> limits = values == null ? Map.of() : values;
        for (String key : limits.keySet()) {
            if (!java.util.Set.of("latestCompleteAt", "minSlackMin", "maxSetupCount",
                    "maxCellUtilSpreadPct").contains(key)) throw invalid(key);
        }
        Object time = limits.get("latestCompleteAt");
        if (limits.containsKey("latestCompleteAt")
                && (!(time instanceof String value) || !value.matches("(?:[01][0-9]|2[0-3]):[0-5][0-9]"))) {
            throw invalid("latestCompleteAt");
        }
        latest = time == null ? null : LocalTime.parse((String) time);
        slack = number(limits, "minSlackMin", 0, Double.MAX_VALUE);
        setups = number(limits, "maxSetupCount", 0, Integer.MAX_VALUE);
        if (setups != null && setups != Math.rint(setups)) throw invalid("maxSetupCount");
        spread = number(limits, "maxCellUtilSpreadPct", 0, 100);
    }

    boolean isEmpty() {
        return latest == null && slack == null && setups == null && spread == null;
    }

    private static Double number(Map<String, Object> limits, String key, double min, double max) {
        if (!limits.containsKey(key)) return null;
        if (!(limits.get(key) instanceof Number number)) throw invalid(key);
        double value = number.doubleValue();
        if (!Double.isFinite(value) || value < min || value > max) throw invalid(key);
        return value;
    }

    private static IllegalArgumentException invalid(String key) {
        return new IllegalArgumentException("잘못된 목표값: " + key);
    }

    record Detail(String key, String target, String actual, Double gap, String unit, double scale) {
        boolean met() { return gap != null && gap == 0; }

        String toJson() {
            return "{\"key\":" + Json.quote(key) + ",\"target\":" + target + ",\"actual\":" + actual
                    + ",\"met\":" + met() + ",\"gap\":" + gap + ",\"unit\":" + Json.quote(unit) + "}";
        }
    }

    record Evaluation(java.util.List<Detail> details) {
        boolean met() { return details.stream().allMatch(Detail::met); }

        double score() {
            return details.stream().mapToDouble(d -> d.gap == null ? Double.POSITIVE_INFINITY : d.gap / d.scale).sum();
        }

        String toJson() {
            double score = score();
            String status = details.isEmpty() ? "NOT_SET" : met() ? "ALL_MET" : "NOT_MET";
            return "{\"status\":" + Json.quote(status) + ",\"score\":" + (Double.isFinite(score) ? score : "null")
                    + ",\"details\":[" + String.join(",", details.stream().map(Detail::toJson).toList()) + "]}";
        }
    }

    Evaluation evaluate(Kpi kpi, OffsetDateTime start) {
        var details = new ArrayList<Detail>();
        if (latest != null) {
            var target = start.toLocalDate().atTime(latest).atOffset(start.getOffset());
            String actual = "null";
            if (kpi.finished && Double.isFinite(kpi.makespanSec)) {
                var completion = start.plusNanos(Math.round(kpi.makespanSec * 1e9));
                actual = Json.quote(completion.toLocalDate().equals(start.toLocalDate())
                        ? completion.toLocalTime().toString() : completion.toString());
            }
            double targetSec = Duration.between(start, target).getSeconds();
            details.add(new Detail("latestCompleteAt", Json.quote(latest.toString()), actual,
                    gap(kpi.finished ? (kpi.makespanSec - targetSec) / 60 : Double.NaN), "min", 10));
        }
        if (slack != null) details.add(numeric("minSlackMin", slack, kpi.minSlackSec / 60, true, "min", 10));
        if (setups != null) details.add(numeric("maxSetupCount", setups, kpi.setupCount, false, "count", 1));
        if (spread != null) details.add(numeric("maxCellUtilSpreadPct", spread, kpi.cellUtilSpreadPct, false, "%p", 1));
        return new Evaluation(details);
    }

    private static Detail numeric(String key, double target, double actual, boolean minimum, String unit, double scale) {
        return new Detail(key, Double.toString(target), Double.isFinite(actual) ? Double.toString(actual) : "null",
                gap(minimum ? target - actual : actual - target), unit, scale);
    }

    private static Double gap(double value) {
        return Double.isFinite(value) ? (value <= 1e-9 ? 0 : value) : null;
    }
}
