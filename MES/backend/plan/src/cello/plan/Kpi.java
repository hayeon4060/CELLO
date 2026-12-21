package cello.plan;

import java.util.LinkedHashMap;
import java.util.Map;

/** 전략 1회 실행의 KPI. 시간은 모두 초, 비율은 0~1(%는 이름에 Pct). 납기가 없는 입력이면 납기 관련 값은 NaN. */
public final class Kpi {
    public int vehicles;
    public int completed;
    /** 전체 생산 완료시간: 마지막 vehicle.completed 시각. */
    public double makespanSec;
    public double minSlackSec = Double.NaN;
    public double meanSlackSec = Double.NaN;
    public double onTimeRate = Double.NaN;
    public int lateCount;
    public double totalTardinessSec;
    public double setupTotalSec;
    public int setupCount;
    /** 시작 후 16시간(57,600초) 안에 완료한 대수. */
    public int completedWithin16h;
    /** 셀별 가동률 = (셋업 + 작업) / 전체 생산 완료시간. */
    public final Map<String, Double> cellUtil = new LinkedHashMap<>();
    /** 셀 가동률의 표준편차(전체 셀). */
    public double cellUtilStdevPct;
    /** 같은 종류 셀 사이 가동률 최대−최소 중 가장 큰 값. docs/05 maxCellUtilSpreadPct와 같은 정의. */
    public double cellUtilSpreadPct;
    /** 병목 공정 종류와 그 종류의 셀당 작업시간(셋업 제외). 완료시간의 하한 참고값이다: 이보다 짧게 끝날 수 없다. */
    public String bottleneckType = "";
    public double bottleneckWorkPerCellSec;
    public double computeMillis;
    public boolean finished;

    public String toJson() {
        StringBuilder b = new StringBuilder("{");
        b.append("\"vehicles\": ").append(vehicles).append(", \"completed\": ").append(completed);
        b.append(", \"finished\": ").append(finished);
        b.append(", \"makespanSec\": ").append(makespanSec);
        b.append(", \"minSlackSec\": ").append(num(minSlackSec)).append(", \"meanSlackSec\": ").append(num(meanSlackSec));
        b.append(", \"onTimeRate\": ").append(num(onTimeRate)).append(", \"lateCount\": ").append(lateCount);
        b.append(", \"totalTardinessSec\": ").append(totalTardinessSec);
        b.append(", \"setupTotalSec\": ").append(setupTotalSec).append(", \"setupCount\": ").append(setupCount);
        b.append(", \"completedWithin16h\": ").append(completedWithin16h);
        b.append(", \"cellUtilStdevPct\": ").append(cellUtilStdevPct).append(", \"cellUtilSpreadPct\": ").append(cellUtilSpreadPct);
        b.append(", \"bottleneckType\": ").append(Json.quote(bottleneckType)).append(", \"bottleneckWorkPerCellSec\": ").append(bottleneckWorkPerCellSec);
        b.append(", \"computeMillis\": ").append(computeMillis).append(", \"cellUtil\": {");
        boolean first = true;
        for (Map.Entry<String, Double> e : cellUtil.entrySet()) {
            b.append(first ? "" : ", ").append(Json.quote(e.getKey())).append(": ").append(e.getValue());
            first = false;
        }
        return b.append("}}").toString();
    }

    private static String num(double v) {
        return Double.isNaN(v) ? "null" : Double.toString(v);
    }
}
