package cello.plan;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Map;
import java.util.Random;

/** MES 입구(MesBridge, ActualsLedger, KpiCompare) 시험. 실행: java -cp out cello.plan.MesBridgeTests (plan 폴더에서) */
public final class MesBridgeTests {
    static int pass, fail;
    static final Path TEST_DATA = Paths.get("../../../UNREAL/TestData");

    static void check(boolean ok, String name) {
        if (ok) pass++;
        else {
            fail++;
            System.out.println("실패: " + name);
        }
    }

    static String read(Path p) throws Exception {
        return new String(Files.readAllBytes(p), StandardCharsets.UTF_8);
    }

    static StrategyRunner.Options standard() {
        StrategyRunner.Options o = new StrategyRunner.Options();
        o.agvCount = 12;
        o.bufferSize = 3;
        o.mapDir = TEST_DATA.resolve("map_hong_factoryrun");
        o.agvSpeedCmPerSec = 40;
        return o;
    }

    public static void main(String[] args) throws Exception {
        Path dir = TEST_DATA.resolve("v2_due50");
        String orders = read(dir.resolve("workorder.json"));
        String layout = read(dir.resolve("layout.json"));
        StrategyRunner.Options opt = standard();
        String slack = "{\"strategyId\":\"SLACK\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{\"priority\":1,\"accept\":0,\"urgentFirst\":0}}";
        String fifo = "{\"strategyId\":\"FIFO\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{}}";

        // 1. 계산: 파일 입구(StrategyRunner)와 같은 KPI
        String out = MesBridge.calculate(orders, layout, null, opt, List.of(fifo, slack));
        Map<String, Object> root = Json.object(Json.parse(out));
        List<Object> results = Json.array(root.get("results"));
        check(results.size() == 2, "전략 2개 결과");
        check(((String) root.get("inputHash")).length() == 64, "입력 지문 길이");
        check(root.get("inputHash").equals(MesBridge.inputHash(orders, layout, opt)), "입력 지문 일관");
        StrategyRunner.Result file = StrategyRunner.run(dir, opt, StrategySpec.fromJson(slack));
        Map<String, Object> mes = Json.object(Json.object(results.get(1)).get("kpi"));
        check(Scenario.num(mes.get("makespanSec")) == file.kpi.makespanSec, "MES 입구와 파일 입구 makespan 같음");
        check(Scenario.num(mes.get("lateCount")) == file.kpi.lateCount, "MES 입구와 파일 입구 지연 대수 같음");
        check(Json.array(Json.object(results.get(0)).get("violations")).isEmpty(), "제약 위반 없음");
        check(!MesBridge.inputHash(orders, layout, opt).equals(MesBridge.inputHash(orders + " ", layout, opt)), "주문이 다르면 지문이 다름");

        // 2. 필수 주문 판정 포함
        String req = "{\"strategyId\":\"SLACK\",\"ruleSetVersion\":\"0.3.0-draft\",\"params\":{},\"requiredOrderIds\":[\"O-0018\",\"O-0020\"]}";
        Map<String, Object> r2 = Json.object(Json.array(Json.object(Json.parse(MesBridge.calculate(orders, layout, null, opt, List.of(req)))).get("results")).get(0));
        check(r2.containsKey("required"), "필수 주문 판정 있음");
        check(Json.array(Json.object(r2.get("required")).get("items")).size() == 2, "필수 주문 2건 항목");

        // 3. 지시서: 투입 순서·시각 없음, 지문 포함
        String inst = MesBridge.instruction("R-1", "abc", slack);
        check(inst.contains("\"inputHash\"") && inst.contains("\"strategyId\""), "지시서에 지문·전략");
        check(!inst.contains("releaseSeq") && !inst.contains("releaseAt"), "지시서에 투입 순서·시각 없음");

        // 4. 실적 장부: 중복·누락·순서 뒤바뀜
        StrategyRunner.Result run = StrategyRunner.run(dir, opt, StrategySpec.fromJson(slack));
        List<PlanSim.Event> evs = EventsJson.read(run.eventsJson);
        List<String> batches = new ArrayList<>();
        for (int i = 0; i < evs.size(); i += 100) batches.add(EventsJson.write("R", evs.subList(i, Math.min(evs.size(), i + 100))));
        int n = batches.size();
        ActualsLedger led = MesBridge.newLedger(orders, layout, null, opt, slack);
        List<Integer> order = new ArrayList<>();
        for (int s = 1; s <= n; s++) order.add(s);
        Collections.shuffle(order, new Random(7));
        int dropped = order.get(order.size() / 2);
        int duplicates = 0, gaps = 0;
        for (int s : order) {
            if (s == dropped) continue;
            ActualsLedger.Result r = led.accept(s, batches.get(s - 1));
            gaps += r == ActualsLedger.Result.GAP ? 1 : 0;
            if (s % 3 == 0) duplicates += led.accept(s, batches.get(s - 1)) == ActualsLedger.Result.DUPLICATE ? 1 : 0;
        }
        check(gaps > 0, "순서가 뒤바뀌면 GAP");
        check(duplicates > 0, "같은 seq 재전송은 DUPLICATE");
        check(led.missing().contains(dropped) || dropped > led.appliedSeq() + led.missing().size(), "빠진 묶음을 알림");
        check(!led.complete("completed", run.kpi.makespanSec, n), "빠진 묶음이 있으면 완료 불가");
        check(!led.executedKpi().finished, "빠진 묶음이 있으면 실행 KPI는 미완료");
        led.accept(dropped, batches.get(dropped - 1));
        check(led.missing().isEmpty(), "다 받으면 빠진 것 없음");
        check(led.complete("completed", run.kpi.makespanSec, n), "다 받으면 완료");
        check(led.executedKpi().finished, "실행 KPI 완료");
        check(led.eventCount() == evs.size(), "사건 수 같음(중복 반영 없음)");
        Map<String, Object> cmp = Json.object(Json.parse(KpiCompare.compare(run.kpi.toJson(), led.executedKpi().toJson())));
        check(Boolean.TRUE.equals(cmp.get("identical")), "예상과 실행 KPI 같음(같은 사건)");
        boolean rejected = false;
        try {
            MesBridge.newLedger(orders, layout, null, opt, slack).accept(1, "{\"events\":[{\"t\":1,\"kind\":\"plan.release\",\"vehicleId\":\"V-1\"}]}");
        } catch (IllegalArgumentException e) {
            rejected = true;
        }
        check(rejected, "예정 사건은 실적으로 받지 않음");
        boolean closed = false;
        try {
            led.accept(n + 1, batches.get(0));
        } catch (IllegalStateException e) {
            closed = true;
        }
        check(closed, "완료된 실행은 더 받지 않음");

        // 5. KPI 비교가 차이를 잡는다
        String e1 = "{\"completed\": 60, \"makespanSec\": 1000, \"lateCount\": 0, \"minSlackSec\": null}";
        String x1 = "{\"completed\": 60, \"makespanSec\": 1100, \"lateCount\": 2, \"minSlackSec\": null}";
        Map<String, Object> c2 = Json.object(Json.parse(KpiCompare.compare(e1, x1)));
        check(Boolean.FALSE.equals(c2.get("identical")), "다르면 identical=false");
        check(Math.abs(Scenario.num(c2.get("maxAbsDiffPct")) - 100) < 1e-9, "차이 비율(lateCount 0 → 2)");

        var disrupted = MesBridge.newLedger(orders, layout, null, opt, slack);
        String cell = MesBridge.scenario(orders, layout, null, opt).cells.get(0).id;
        disrupted.accept(1, """
                {"events":[
                  {"t":10,"kind":"vehicle.cellIn","vehicleId":"V-1","cellId":"%s"},
                  {"t":20,"kind":"vehicle.workDelayed","vehicleId":"V-1","cellId":"%s","durationSec":20},
                  {"t":30,"kind":"cell.down","cellId":"%s","durationSec":1000},
                  {"t":60,"kind":"cell.up","cellId":"%s","durationSec":30},
                  {"t":100,"kind":"vehicle.cellOut","vehicleId":"V-1","cellId":"%s"},
                  {"t":100,"kind":"vehicle.completed","vehicleId":"V-1"}
                ]}
                """.formatted(cell, cell, cell, cell, cell));
        check(Math.abs(disrupted.executedKpi().cellUtil.get(cell) - 0.6) < 1e-9,
                "Actual work includes the extension and excludes the outage");

        System.out.println("통과 " + pass + ", 실패 " + fail);
        if (fail > 0) System.exit(1);
    }
}
