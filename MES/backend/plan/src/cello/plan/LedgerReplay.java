package cello.plan;

import java.nio.charset.StandardCharsets;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Map;
import java.util.Random;

/**
 * Unreal이 쓴 실적 묶음(batch_NNNN.json)을 MES 장부(ActualsLedger)에 넣어 실행 KPI를 만들고,
 * (1) Unreal이 같은 사건으로 계산한 KPI(executed_kpi.json)와 같은지, (2) 백엔드 예상 KPI와 얼마나 다른지 표로 낸다.
 * 묶음은 일부러 순서를 섞고, 일부는 두 번 보내고, 하나는 늦게 보낸다(재전송·순서 뒤바뀜·누락 처리 확인).
 * 사용: java -cp out cello.plan.LedgerReplay <사례 JSON> <TestData> <actuals 폴더> [결과 CSV]
 */
public final class LedgerReplay {
    private LedgerReplay() {}

    public static void main(String[] args) throws Exception {
        Path casesFile = Paths.get(args[0]);
        Path testData = Paths.get(args[1]);
        Path root = Paths.get(args[2]);
        Map<String, Object> doc = Json.object(Json.parse(new String(Files.readAllBytes(casesFile), StandardCharsets.UTF_8)));
        Map<String, Object> cond = Json.object(doc.get("conditions"));
        StrategyRunner.Options opt = new StrategyRunner.Options();
        opt.agvCount = (int) Scenario.num(cond.get("agv"));
        opt.bufferSize = (int) Scenario.num(cond.get("buffer"));
        opt.mapDir = testData.resolve((String) cond.get("map"));
        opt.agvSpeedCmPerSec = Scenario.num(cond.get("speedCmPerSec"));
        StringBuilder csv = new StringBuilder("tag,ledgerEqualsUnrealKpi,maxDiffVsExpectedPct,exp_makespan,act_makespan,exp_late,act_late,duplicates,gaps,missingBeforeFill\n");
        int bad = 0, n = 0;
        for (Object o : Json.array(doc.get("cases"))) {
            Map<String, Object> c = Json.object(o);
            String tag = (String) c.get("tag");
            Path dir = root.resolve(tag + "__combo");
            if (!Files.isDirectory(dir)) continue;
            Path sc = ExportPlans.find((String) c.get("scenario"), testData, Paths.get("."));
            String orders = new String(Files.readAllBytes(sc.resolve("workorder.json")), StandardCharsets.UTF_8);
            String layout = new String(Files.readAllBytes(sc.resolve("layout.json")), StandardCharsets.UTF_8);
            String specJson = ExportPlans.fromMap(Json.object(c.get("spec"))).toJson();

            Map<String, Object> expectedRoot = Json.object(Json.array(Json.object(Json.parse(MesBridge.calculate(orders, layout, null, opt, List.of(specJson)))).get("results")).get(0));
            String expectedKpi = Json.object(expectedRoot).get("kpi") instanceof Map ? mapToJson(Json.object(Json.object(expectedRoot).get("kpi"))) : "{}";

            int last = Integer.parseInt(new String(Files.readAllBytes(dir.resolve("last_seq.txt")), StandardCharsets.UTF_8).trim());
            List<String> batches = new ArrayList<>();
            for (int s = 1; s <= last; s++) {
                String text = new String(Files.readAllBytes(dir.resolve(String.format("batch_%04d.json", s))), StandardCharsets.UTF_8);
                Map<String, Object> m = Json.object(Json.parse(text));
                if ((int) Scenario.num(m.get("seq")) != s) throw new IllegalStateException(tag + ": 묶음 번호가 어긋남");
                batches.add(text);
            }
            ActualsLedger led = MesBridge.newLedger(orders, layout, null, opt, specJson);
            List<Integer> order = new ArrayList<>();
            for (int s = 1; s <= last; s++) order.add(s);
            Collections.shuffle(order, new Random(tag.hashCode()));
            int late = order.get(order.size() / 2);
            int dup = 0, gaps = 0;
            for (int s : order) {
                if (s == late) continue;
                ActualsLedger.Result r = led.accept(s, events(batches.get(s - 1)));
                gaps += r == ActualsLedger.Result.GAP ? 1 : 0;
                if (s % 4 == 0) dup += led.accept(s, events(batches.get(s - 1))) == ActualsLedger.Result.DUPLICATE ? 1 : 0;
            }
            int missingBefore = led.missing().size();
            if (led.complete("completed", 0, last)) throw new IllegalStateException(tag + ": 빠진 묶음이 있는데 완료됨");
            led.accept(late, events(batches.get(late - 1)));
            if (!led.complete("completed", 0, last)) throw new IllegalStateException(tag + ": 다 받았는데 완료되지 않음");

            String executed = led.executedKpi().toJson();
            String unreal = new String(Files.readAllBytes(dir.resolve("executed_kpi.json")), StandardCharsets.UTF_8);
            Map<String, Object> same = Json.object(Json.parse(KpiCompare.compare(unreal, executed)));
            boolean equal = Boolean.TRUE.equals(same.get("identical")) || Scenario.num(same.get("maxAbsDiffPct")) < 1e-9;
            Map<String, Object> vs = Json.object(Json.parse(KpiCompare.compare(expectedKpi, executed)));
            Map<String, Object> ex = Json.object(Json.parse(expectedKpi));
            Map<String, Object> ac = Json.object(Json.parse(executed));
            if (!equal) bad++;
            n++;
            csv.append(String.format("%s,%s,%.3f,%.0f,%.0f,%.0f,%.0f,%d,%d,%d%n", tag, equal, Scenario.num(vs.get("maxAbsDiffPct")),
                Scenario.num(ex.get("makespanSec")), Scenario.num(ac.get("makespanSec")), Scenario.num(ex.get("lateCount")), Scenario.num(ac.get("lateCount")), dup, gaps, missingBefore));
        }
        System.out.print(csv);
        if (args.length > 3) Files.write(Paths.get(args[3]), csv.toString().getBytes(StandardCharsets.UTF_8));
        System.out.println("실행 " + n + "개, 장부 KPI와 Unreal KPI가 다른 것 " + bad + "개");
        if (n == 0 || bad > 0) System.exit(1);
    }

    private static String events(String batchJson) {
        return batchJson;
    }

    private static String mapToJson(Map<String, Object> m) {
        StringBuilder b = new StringBuilder("{");
        boolean first = true;
        for (Map.Entry<String, Object> e : m.entrySet()) {
            if (e.getValue() instanceof Map) continue;
            b.append(first ? "" : ", ").append(Json.quote(e.getKey())).append(": ");
            Object v = e.getValue();
            b.append(v == null ? "null" : v instanceof String ? Json.quote((String) v) : v.toString());
            first = false;
        }
        return b.append("}").toString();
    }
}
