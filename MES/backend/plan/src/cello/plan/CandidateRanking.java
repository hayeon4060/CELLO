package cello.plan;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;

final class CandidateRanking {
    private CandidateRanking() {}

    static List<StrategySpec> candidates(StrategySpec base) {
        var candidates = new ArrayList<StrategySpec>();
        candidates.add(base);
        if (!base.params.isEmpty() || "FIFO".equals(base.strategyId)) return candidates;

        // Vary one supported parameter at a time, keeping the version's other defaults.
        add(candidates, base, "maxWip", 16, 24, 32);
        switch (base.strategyId) {
            case "MAKESPAN" -> {
                add(candidates, base, "window", 8, 16);
                add(candidates, base, "acceptLongest", 1);
                if (StrategySpec.V05.equals(base.ruleSetVersion)) {
                    add(candidates, base, "planMarginSec", 1800, 5400);
                }
            }
            case "SLACK" -> {
                add(candidates, base, "priority", 1);
                add(candidates, base, "accept", 0);
                add(candidates, base, "maxWip", 8, 12, 48);
            }
            case "SETUP" -> {
                add(candidates, base, "campaignMax", 4, 8, 16, 24, 40);
                add(candidates, base, "guardSlackSec", 1800, 3600);
            }
            case "BALANCE" -> {
                add(candidates, base, "maxWip", 8, 12, 48);
                if (!StrategySpec.V03.equals(base.ruleSetVersion)) {
                    add(candidates, base, "loadTolSec", 300, 900);
                    add(candidates, base, "cellSetupFirst", 1);
                }
            }
            default -> throw new IllegalArgumentException("알 수 없는 전략: " + base.strategyId);
        }
        return candidates;
    }

    private static void add(List<StrategySpec> candidates, StrategySpec base, String name, double... values) {
        for (double value : values) {
            StrategySpec copy = new StrategySpec(base.strategyId, base.ruleSetVersion).with(name, value);
            base.requiredOrderIds.forEach(copy::required);
            candidates.add(copy);
        }
    }

    static int lateOrders(Scenario scenario, List<PlanSim.Event> events) {
        Map<String, Scenario.VehicleOrder> vehicles = new HashMap<>();
        for (var vehicle : scenario.vehicles) vehicles.put(vehicle.id, vehicle);
        var late = new HashSet<String>();
        for (var event : events) {
            if (!event.kind.equals("vehicle.completed")) continue;
            var vehicle = vehicles.get(event.vehicleId);
            if (vehicle.dueSec >= 0 && event.t > vehicle.dueSec) late.add(vehicle.orderId);
        }
        return late.size();
    }

    static double[] key(String strategy, Kpi kpi, List<String> violations, RequiredReport required,
            int lateOrders, GoalLimits.Evaluation goals) {
        if (!violations.isEmpty() || !kpi.finished || kpi.completed != kpi.vehicles
                || !Double.isFinite(kpi.makespanSec) || !Double.isFinite(kpi.totalTardinessSec)
                || !Double.isFinite(kpi.cellUtilSpreadPct) || Double.isInfinite(kpi.minSlackSec)) return null;
        double primary = switch (strategy) {
            case "SLACK" -> Double.isNaN(kpi.minSlackSec) ? 0 : -kpi.minSlackSec;
            case "SETUP" -> kpi.setupCount;
            case "BALANCE" -> kpi.cellUtilSpreadPct;
            default -> kpi.makespanSec;
        };
        return new double[] {required == null ? 0 : required.lateCount,
                required == null ? 0 : required.totalTardinessSec,
                lateOrders, kpi.lateCount, kpi.totalTardinessSec, goals.met() ? 0 : 1, goals.score(), primary};
    }

    static boolean better(double[] candidate, double[] incumbent) {
        return candidate != null && (incumbent == null || java.util.Arrays.compare(candidate, incumbent) < 0);
    }
}
