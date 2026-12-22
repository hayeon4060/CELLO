package cello.plan;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/**
 * v0.5 최적화 실험: 시나리오를 정확 모델(opt/)이 읽는 정규화 입력으로 내보낸다.
 * 작업·셋업·이동 시간은 PlanSim의 계산식을 그대로 불러 쓰므로 시뮬레이터와 같은 값이다.
 * 사용: java -cp out cello.plan.ExportInstance <시나리오 폴더> <출력 JSON> [--agv N --buffer N --map 폴더 --speed N]
 */
public final class ExportInstance {
    private ExportInstance() {}

    static String export(Scenario sc) {
        PlanSim sim = new PlanSim(sc);
        Set<String> models = new LinkedHashSet<>();
        for (Scenario.VehicleOrder v : sc.vehicles) models.add(v.model);
        List<String> ms = new ArrayList<>(models);
        StringBuilder b = new StringBuilder("{\n");
        b.append("\"stepSec\":").append(n(sc.stepSec)).append(",\"agvCount\":").append(sc.agvCount).append(",\n");
        b.append("\"models\":").append(strs(ms)).append(",\n\"cells\":[\n");
        for (int c = 0; c < sc.cells.size(); c++) {
            Scenario.CellDef d = sc.cells.get(c);
            b.append(c == 0 ? "" : ",\n").append("{\"id\":\"").append(d.id).append("\",\"type\":\"").append(d.type)
                .append("\",\"capacity\":").append(1 + sc.bufferSize.getOrDefault(d.type, 0)).append(",\"setup\":[");
            for (int i = 0; i < ms.size(); i++) {
                b.append(i == 0 ? "[" : ",[");
                for (int j = 0; j < ms.size(); j++) b.append(j == 0 ? "" : ",").append(n(sim.setupOf(c, ms.get(i), ms.get(j))));
                b.append("]");
            }
            b.append("]}");
        }
        b.append("\n],\n\"move\":[");
        for (int f = -1; f < sc.cells.size(); f++) {
            b.append(f == -1 ? "[" : ",[");
            for (int t = -1; t < sc.cells.size(); t++) {
                double m;
                try { m = sim.moveOf(f, t); } catch (IllegalStateException e) { m = -1; }
                b.append(t == -1 ? "" : ",").append(n(m));
            }
            b.append("]");
        }
        b.append("],\n\"vehicles\":[\n");
        for (int k = 0; k < sc.vehicles.size(); k++) {
            Scenario.VehicleOrder v = sc.vehicles.get(k);
            List<String> flow = sc.processFlow.get(v.model);
            b.append(k == 0 ? "" : ",\n").append("{\"id\":\"").append(v.id).append("\",\"orderId\":\"").append(v.orderId)
                .append("\",\"model\":\"").append(v.model).append("\",\"release\":").append(n(v.releaseAt))
                .append(",\"due\":").append(n(v.dueSec)).append(",\"flow\":").append(strs(flow)).append(",\"work\":[");
            for (int p = 0; p < flow.size(); p++) b.append(p == 0 ? "" : ",").append(n(sim.workOf(k, flow.get(p))));
            b.append("]}");
        }
        return b.append("\n]}\n").toString();
    }

    private static String n(double v) {
        return v == Math.rint(v) ? String.valueOf((long) v) : String.format(Locale.ROOT, "%.6f", v);
    }

    private static String strs(List<String> xs) {
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < xs.size(); i++) b.append(i == 0 ? "" : ",").append('"').append(xs.get(i)).append('"');
        return b.append("]").toString();
    }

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
        Path out = Paths.get(args[1]);
        Files.write(out, export(sc).getBytes(StandardCharsets.UTF_8));
    }
}
