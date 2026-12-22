package cello.plan;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.List;

/**
 * v0.5 최적화 실험: 외부(정확 모델 등)에서 만든 사건 파일을 시뮬레이터와 같은 검사기(Validator)와 KPI 계산기로 확인한다.
 * 사용: java -cp out cello.plan.CheckPlan <시나리오 폴더> <사건 JSON> [--agv N --buffer N --map 폴더 --speed N]
 * 출력: {"violations":[...], "kpi":{...}}
 */
public final class CheckPlan {
    private CheckPlan() {}

    public static void main(String[] args) throws Exception {
        StrategyRunner.Options o = new StrategyRunner.Options();
        for (int i = 2; i + 1 < args.length; i += 2) {
            switch (args[i]) {
                case "--agv": o.agvCount = Integer.parseInt(args[i + 1]); break;
                case "--buffer": o.bufferSize = Integer.parseInt(args[i + 1]); break;
                case "--map": o.mapDir = Paths.get(args[i + 1]); break;
                case "--speed": o.agvSpeedCmPerSec = Double.parseDouble(args[i + 1]); break;
                default: throw new IllegalArgumentException(args[i]);
            }
        }
        Scenario sc = Scenario.load(Paths.get(args[0]));
        sc.override(o.agvCount, o.bufferSize, o.mapDir, o.agvSpeedCmPerSec);
        List<PlanSim.Event> ev = EventsJson.read(new String(Files.readAllBytes(Paths.get(args[1])), StandardCharsets.UTF_8));
        List<String> viol = Validator.check(sc, ev);
        boolean done = viol.stream().noneMatch(s -> s.contains("완료 0회"));
        Kpi k = KpiCalculator.compute(sc, ev, done, 0);
        StringBuilder b = new StringBuilder("{\"violations\":[");
        for (int i = 0; i < viol.size(); i++) b.append(i == 0 ? "" : ",").append(Json.quote(viol.get(i)));
        b.append("],\"kpi\":").append(k.toJson()).append("}");
        new java.io.PrintStream(new java.io.FileOutputStream(java.io.FileDescriptor.out), true, "UTF-8").println(b);
    }
}
