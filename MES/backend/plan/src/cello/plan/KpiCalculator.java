package cello.plan;

import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** 사건 목록에서 KPI를 계산한다. 시뮬레이터 내부 상태를 보지 않으므로 Unreal 실적 사건에도 그대로 쓸 수 있다. */
final class KpiCalculator {
    static final double HORIZON_16H = 16 * 3600.0;

    private KpiCalculator() {}

    static Kpi compute(Scenario sc, List<PlanSim.Event> events, boolean finished, double computeMillis) {
        Kpi k = new Kpi();
        k.vehicles = sc.vehicles.size();
        k.finished = finished;
        k.computeMillis = computeMillis;
        Map<String, Double> busy = new HashMap<>();
        Map<String, Double> workBusy = new HashMap<>();
        record WorkStart(double time, double downtime) {}
        Map<String, WorkStart> cellInAt = new HashMap<>();
        CellDowntime downtime = new CellDowntime();
        double slackSum = 0;
        int withDue = 0;
        double minSlack = Double.MAX_VALUE;
        for (PlanSim.Event e : events) {
            switch (e.kind) {
                case "vehicle.setup":
                    k.setupTotalSec += e.durationSec;
                    k.setupCount++;
                    busy.merge(e.cellId, e.durationSec, Double::sum);
                    break;
                case "cell.down": downtime.down(e.cellId, e.t); break;
                case "cell.up": downtime.up(e.cellId, e.t); break;
                case "vehicle.cellIn":
                    cellInAt.put(e.vehicleId + "@" + e.cellId, new WorkStart(e.t, downtime.through(e.cellId, e.t)));
                    break;
                case "vehicle.cellOut": {
                    WorkStart start = cellInAt.remove(e.vehicleId + "@" + e.cellId);
                    if (start != null) {
                        double worked = Math.max(0, e.t - start.time() - (downtime.through(e.cellId, e.t) - start.downtime()));
                        busy.merge(e.cellId, worked, Double::sum);
                        workBusy.merge(e.cellId, worked, Double::sum);
                    }
                    break;
                }
                case "vehicle.completed":
                    k.completed++;
                    k.makespanSec = Math.max(k.makespanSec, e.t);
                    if (e.t <= HORIZON_16H) k.completedWithin16h++;
                    if (e.dueSec >= 0) {
                        withDue++;
                        slackSum += e.marginSec;
                        minSlack = Math.min(minSlack, e.marginSec);
                        if (e.marginSec < 0) {
                            k.lateCount++;
                            k.totalTardinessSec += -e.marginSec;
                        }
                    }
                    break;
                default:
                    break;
            }
        }
        if (withDue > 0) {
            k.minSlackSec = minSlack;
            k.meanSlackSec = slackSum / withDue;
            k.onTimeRate = (withDue - k.lateCount) / (double) withDue;
        }
        double span = Math.max(k.makespanSec, 1);
        double sum = 0;
        Map<String, double[]> byType = new HashMap<>();
        for (Scenario.CellDef c : sc.cells) {
            double u = busy.getOrDefault(c.id, 0.0) / span;
            k.cellUtil.put(c.id, u);
            sum += u;
            double[] mm = byType.computeIfAbsent(c.type, t -> new double[] {Double.MAX_VALUE, -Double.MAX_VALUE});
            mm[0] = Math.min(mm[0], u);
            mm[1] = Math.max(mm[1], u);
        }
        Map<String, Double> typeWork = new HashMap<>();
        Map<String, Integer> typeCells = new HashMap<>();
        for (Scenario.CellDef c : sc.cells) {
            typeWork.merge(c.type, workBusy.getOrDefault(c.id, 0.0), Double::sum);
            typeCells.merge(c.type, 1, Integer::sum);
        }
        for (Map.Entry<String, Double> e : typeWork.entrySet()) {
            double perCell = e.getValue() / typeCells.get(e.getKey());
            if (perCell > k.bottleneckWorkPerCellSec) {
                k.bottleneckWorkPerCellSec = perCell;
                k.bottleneckType = e.getKey();
            }
        }
        double mean = sum / Math.max(1, sc.cells.size());
        double var = 0;
        for (double u : k.cellUtil.values()) var += (u - mean) * (u - mean);
        k.cellUtilStdevPct = 100 * Math.sqrt(var / Math.max(1, sc.cells.size()));
        for (double[] mm : byType.values()) k.cellUtilSpreadPct = Math.max(k.cellUtilSpreadPct, 100 * (mm[1] - mm[0]));
        return k;
    }
}
