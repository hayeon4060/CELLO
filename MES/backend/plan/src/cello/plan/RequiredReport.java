package cello.plan;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * 필수 주문의 납기 충족 보고. 주문 단위로 마지막 차량의 완료 시각을 납기와 비교한다.
 * 불가능 판정은 하한(lowerBound)으로만 한다: 한 차량의 표준 작업시간 합이 납기보다 길면 어떤 투입 순서로도 못 맞춘다(증명된 불가능).
 * 하한을 넘지만 늦은 경우는 "시험한 전략으로는 못 찾음"이지 불가능이 아니다.
 */
public final class RequiredReport {
    public static final class Item {
        public String orderId;
        public double dueSec = -1;
        public double completedSec;
        public double tardinessSec;
        /** 이 주문의 한 차량이 바로 시작해 쉬지 않고 가도 걸리는 시간(표준 작업시간 합). */
        public double lowerBoundSec;
        /** MET / LATE_NOT_PROVEN_IMPOSSIBLE / PROVEN_IMPOSSIBLE / NO_DUE / INCOMPLETE */
        public String status;
    }

    public final List<Item> items = new ArrayList<>();
    public int lateCount;
    public double totalTardinessSec;

    static RequiredReport compute(Scenario sc, List<PlanSim.Event> events, List<String> requiredOrderIds) {
        Map<String, Double> doneAt = new LinkedHashMap<>();
        for (PlanSim.Event e : events) {
            if (e.kind.equals("vehicle.completed")) doneAt.merge(e.vehicleId, e.t, Math::max);
        }
        RequiredReport r = new RequiredReport();
        for (String id : requiredOrderIds) {
            Item it = new Item();
            it.orderId = id;
            it.completedSec = Double.NaN;
            double lastCompletion = 0;
            boolean complete = true;
            boolean matched = false;
            for (Scenario.VehicleOrder v : sc.vehicles) {
                if (!v.orderId.equals(id)) continue;
                matched = true;
                it.dueSec = v.dueSec;
                Double completion = doneAt.get(v.id);
                if (completion == null) complete = false;
                else lastCompletion = Math.max(lastCompletion, completion);
                double sum = 0;
                for (String t : sc.processFlow.get(v.model)) sum += sc.standardWork(v, t);
                it.lowerBoundSec = Math.max(it.lowerBoundSec, sum);
            }
            if (complete && matched) it.completedSec = lastCompletion;
            if (it.dueSec < 0) {
                it.status = "NO_DUE";
            } else if (!Double.isFinite(it.completedSec)) {
                it.status = "INCOMPLETE";
                it.tardinessSec = Double.NaN;
            } else {
                it.tardinessSec = Math.max(0, it.completedSec - it.dueSec);
                if (it.tardinessSec <= 0) it.status = "MET";
                else {
                    it.status = it.lowerBoundSec > it.dueSec ? "PROVEN_IMPOSSIBLE" : "LATE_NOT_PROVEN_IMPOSSIBLE";
                    r.lateCount++;
                    r.totalTardinessSec += it.tardinessSec;
                }
            }
            r.items.add(it);
        }
        return r;
    }
}
