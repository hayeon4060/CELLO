package cello.plan;

import java.util.Map;

/** 예상 KPI와 실행 KPI를 같은 필드로 비교한다(docs/11 §5). 입력은 Kpi.toJson 형식. */
public final class KpiCompare {
    private KpiCompare() {}

    static final String[] FIELDS = {"completed", "makespanSec", "minSlackSec", "meanSlackSec", "onTimeRate", "lateCount", "totalTardinessSec",
        "setupTotalSec", "setupCount", "completedWithin16h", "cellUtilStdevPct", "cellUtilSpreadPct"};

    /** {"fields":[{"field","expected","executed","diff","diffPct"}],"identical":bool,"maxAbsDiffPct":x}. 입력 지문·전략이 다르면 예외. */
    public static String compare(String expectedKpiJson, String executedKpiJson) {
        Map<String, Object> e = Json.object(Json.parse(expectedKpiJson));
        Map<String, Object> x = Json.object(Json.parse(executedKpiJson));
        StringBuilder b = new StringBuilder("{\"fields\": [");
        boolean same = true;
        double maxPct = 0;
        boolean first = true;
        for (String f : FIELDS) {
            Object ev = e.get(f);
            Object xv = x.get(f);
            b.append(first ? "" : ", ").append("{\"field\": ").append(Json.quote(f));
            first = false;
            if (ev == null || xv == null) {
                same &= (ev == null) == (xv == null);
                b.append(", \"expected\": ").append(ev == null ? "null" : ev).append(", \"executed\": ").append(xv == null ? "null" : xv).append("}");
                continue;
            }
            double a = Scenario.num(ev);
            double c = Scenario.num(xv);
            double diff = c - a;
            double pct = a == 0 ? (c == 0 ? 0 : 100) : 100 * diff / Math.abs(a);
            same &= Math.abs(diff) <= 1e-6;
            maxPct = Math.max(maxPct, Math.abs(pct));
            b.append(", \"expected\": ").append(a).append(", \"executed\": ").append(c).append(", \"diff\": ").append(diff).append(", \"diffPct\": ").append(pct).append("}");
        }
        return b.append("], \"identical\": ").append(same).append(", \"maxAbsDiffPct\": ").append(maxPct).append("}").toString();
    }
}
