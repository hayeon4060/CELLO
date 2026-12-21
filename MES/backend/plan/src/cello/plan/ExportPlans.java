package cello.plan;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.List;
import java.util.Map;

/**
 * Unreal 정합 시험용 사건 파일을 만든다. 시험 사례 목록(testvectors/strategy_cases.json)의 각 사례를 Java 계산기로 돌려
 * <출력 폴더>/plan_<tag>.json (docs/06 §5 형식 사건)과 <tag>.kpi.json을 쓴다. Unreal 자동 테스트 CELLO.Sim.Strategy가 같은 사례를 돌려 비교한다.
 * 사용: java -cp out cello.plan.ExportPlans <사례 JSON> <TestData 폴더> <출력 폴더>
 */
public final class ExportPlans {
    private ExportPlans() {}

    static Path find(String name, Path testData, Path planDir) {
        for (Path base : new Path[] {testData, planDir.resolve("testdata_unseen"), planDir.resolve("testdata_final")}) {
            if (Files.exists(base.resolve(name).resolve("workorder.json"))) return base.resolve(name);
        }
        throw new IllegalArgumentException("시나리오를 찾을 수 없습니다: " + name);
    }

    static StrategySpec fromMap(Map<String, Object> m) {
        StrategySpec s = new StrategySpec((String) m.get("strategyId"), (String) m.get("ruleSetVersion"));
        if (m.containsKey("params")) for (Map.Entry<String, Object> e : Json.object(m.get("params")).entrySet()) s.params.put(e.getKey(), Scenario.num(e.getValue()));
        if (m.containsKey("requiredOrderIds")) for (Object o : Json.array(m.get("requiredOrderIds"))) s.requiredOrderIds.add((String) o);
        return s;
    }

    public static void main(String[] args) throws Exception {
        Path casesFile = Paths.get(args[0]);
        Path testData = Paths.get(args[1]);
        Path out = Paths.get(args[2]);
        Path planDir = Paths.get(".");
        Map<String, Object> doc = Json.object(Json.parse(new String(Files.readAllBytes(casesFile), StandardCharsets.UTF_8)));
        Map<String, Object> cond = Json.object(doc.get("conditions"));
        StrategyRunner.Options opt = new StrategyRunner.Options();
        opt.agvCount = (int) Scenario.num(cond.get("agv"));
        opt.bufferSize = (int) Scenario.num(cond.get("buffer"));
        opt.mapDir = testData.resolve((String) cond.get("map"));
        opt.agvSpeedCmPerSec = Scenario.num(cond.get("speedCmPerSec"));
        Files.createDirectories(out);
        List<Object> cases = Json.array(doc.get("cases"));
        for (Object o : cases) {
            Map<String, Object> c = Json.object(o);
            String tag = (String) c.get("tag");
            StrategySpec spec = fromMap(Json.object(c.get("spec")));
            StrategyRunner.Result r = StrategyRunner.run(find((String) c.get("scenario"), testData, planDir), opt, spec);
            if (!r.violations.isEmpty()) throw new IllegalStateException(tag + ": " + r.violations.get(0));
            StrategyRunner.writeEvents(r, out.resolve("plan_" + tag + ".json"));
            Files.write(out.resolve(tag + ".kpi.json"), r.kpi.toJson().getBytes(StandardCharsets.UTF_8));
        }
        System.out.println("사례 " + cases.size() + "개를 " + out + "에 썼습니다");
    }
}
