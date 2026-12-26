package cello.plan;

import java.nio.file.Files;
import java.nio.file.Path;
import java.time.OffsetDateTime;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

public final class GoalSearchTests {
    public static void main(String[] args) throws Exception {
        Path fixture = Path.of(args[0]);
        String orders = Files.readString(fixture.resolve("workorder.json"));
        String layout = Files.readString(fixture.resolve("layout.json"));
        var start = OffsetDateTime.parse((String) Json.object(Json.parse(orders)).get("startAt"));
        Path map = fixture.getParent().resolve((String) Json.object(Json.parse(layout)).get("map"));
        check(Files.isRegularFile(map.resolve("points.csv")), "route map available");
        var specs = Strategies.IDS.stream().map(id -> new StrategySpec(id, StrategySpec.OPERATION_VERSION).toJson()).toList();
        var events = new HashMap<String, String>();
        long began = System.nanoTime();
        var rows = rows(MesBridge.calculate(orders, layout, map, null, specs, events::put, new GoalLimits(null), start));
        System.out.printf("five strategies in %.0f ms%n", (System.nanoTime() - began) / 1e6);
        check(rows.size() == 5, "five strategy results");
        var repeat = rows(MesBridge.calculate(orders, layout, map, null, specs, null, new GoalLimits(Map.of()), start));
        for (int i = 0; i < rows.size(); i++) {
            var row = Json.object(rows.get(i));
            var kpi = Json.object(row.get("kpi"));
            check(Boolean.TRUE.equals(kpi.get("finished")) && Scenario.num(kpi.get("completed")) == 60,
                    "60 complete for " + Strategies.IDS.get(i));
            check(((List<?>) row.get("violations")).isEmpty(), "valid candidate");
            check(Json.object(row.get("goalEvaluation")).get("status").equals("NOT_SET"), "empty goals");
            check(row.get("strategy").equals(Json.object(repeat.get(i)).get("strategy")), "empty goals preserve the default rule");
            var spec = row.get("strategy");
            var strategy = Json.object(spec);
            check(Json.object(strategy.get("params")).isEmpty(), "no goals use default parameters");
            var fixed = new StrategySpec((String) strategy.get("strategyId"), (String) strategy.get("ruleSetVersion"));
            Json.object(strategy.get("params")).forEach((key, value) -> fixed.with(key, Scenario.num(value)));
            var fixedEvents = new HashMap<String, String>();
            var rerun = Json.object(rows(MesBridge.calculate(orders, layout, map, null,
                    List.of(fixed.toJson()), fixedEvents::put)).get(0));
            check(events.get(fixed.strategyId).equals(fixedEvents.get(fixed.strategyId)), "winner event consistency");
            check(kpi.get("makespanSec").equals(Json.object(rerun.get("kpi")).get("makespanSec")), "winner KPI consistency");
        }
        var startGoals = new GoalLimits(Map.of("latestCompleteAt", "06:00", "maxSetupCount", 0));
        var goalRows = rows(MesBridge.calculate(orders, layout, map, null, specs, null, startGoals, start));
        for (Object value : goalRows) {
            var evaluation = Json.object(Json.object(value).get("goalEvaluation"));
            check("NOT_MET".equals(evaluation.get("status")) && Scenario.num(evaluation.get("score")) > 0,
                    "zero and conflicting deadlines evaluated");
        }

        String orderId = Scenario.parse(orders, layout, map).vehicles.get(0).orderId;
        String required = new StrategySpec("SLACK", StrategySpec.OPERATION_VERSION).with("priority", 1)
                .required(orderId).toJson();
        String possibleOrders = orders.replaceAll("\"dueAt\"\\s*:\\s*\"[^\"]+\"", "\"dueAt\":\"" + start.plusDays(4) + "\"");
        String impossibleOrders = orders.replaceAll("\"dueAt\"\\s*:\\s*\"[^\"]+\"", "\"dueAt\":\"" + start.plusSeconds(1) + "\"");
        var possible = Json.object(rows(MesBridge.calculate(possibleOrders, layout, map, null, List.of(required))).get(0));
        var impossible = Json.object(rows(MesBridge.calculate(impossibleOrders, layout, map, null, List.of(required))).get(0));
        var possibleReport = Json.object(possible.get("required"));
        var impossibleReport = Json.object(impossible.get("required"));
        check(possibleReport.get("status").equals("ALL_REQUIRED_MET"), "feasible required order");
        check(impossibleReport.get("status").equals("PROVEN_IMPOSSIBLE"), "tight due date with lower-bound proof");
        check(Scenario.num(impossibleReport.get("lateCount")) == 1
                && Scenario.num(impossibleReport.get("totalTardinessSec")) > 0, "required order tardiness");
        var truncated = new StrategyRunner.Options();
        truncated.maxSimSec = 0;
        var incomplete = Json.object(rows(MesBridge.calculate(orders, layout, map, truncated, List.of(required))).get(0));
        check("INCOMPLETE".equals(Json.object(incomplete.get("required")).get("status")), "unfinished order is inconclusive");

        Kpi kpi = new Kpi();
        kpi.finished = true;
        kpi.makespanSec = 19 * 3600;
        kpi.minSlackSec = 60;
        kpi.setupCount = 2;
        var evaluation = new GoalLimits(Map.of("latestCompleteAt", "21:30", "maxSetupCount", 0)).evaluate(kpi, start);
        check(evaluation.score() == 23, "next-day completion and setup gaps");
        check(evaluation.details().get(0).actual().contains(start.toLocalDate().plusDays(1).toString()), "next-day date");
        check(new GoalLimits(Map.of("maxSetupCount", 3)).evaluate(kpi, start).met(), "goal change affects evaluation");
        check(CandidateRanking.key("FIFO", new Kpi(), List.of(), null, 0, evaluation) == null, "incomplete excluded");
        check(CandidateRanking.key("FIFO", kpi, List.of("broken"), null, 0, evaluation) == null, "invalid excluded");
        var easierGoal = new GoalLimits(null).evaluate(kpi, start);
        var onTime = CandidateRanking.key("SETUP", kpi, List.of(), null, 0, evaluation);
        var late = CandidateRanking.key("SETUP", kpi, List.of(), null, 1, easierGoal);
        check(CandidateRanking.better(onTime, late), "deadline comes before goals");
        var betterGoal = CandidateRanking.key("SETUP", kpi, List.of(), null, 0, easierGoal);
        check(CandidateRanking.better(betterGoal, onTime), "same deadline favors lower goal gap");
        for (Map<String, Object> bad : List.<Map<String, Object>>of(Map.of("typo", 0),
                Map.of("maxSetupCount", "0"), Map.of("latestCompleteAt", "24:00"))) {
            try {
                new GoalLimits(bad);
                throw new AssertionError("accepted invalid limits");
            } catch (IllegalArgumentException expected) {
                // Contract rejects invalid limits.
            }
        }
        System.out.println("GoalSearchTests passed");
    }

    private static List<?> rows(String json) {
        return (List<?>) Json.object(Json.parse(json)).get("results");
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
}
