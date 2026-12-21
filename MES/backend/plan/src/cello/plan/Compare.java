package cello.plan;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * 같은 주문·공장 조건에서 전략별 KPI를 비교한다.
 * 사용: java -cp out cello.plan.Compare <시나리오 폴더> [--agv 12] [--buffer 3] [--map <길 표 폴더>] [--speed 40]
 *        [--strategies FIFO,MAKESPAN,SLACK,SETUP,BALANCE] [--required O-0001,O-0002] [--param 이름=값 ...] [--out <폴더>]
 */
public final class Compare {
    public static void main(String[] args) throws IOException {
        // 표를 파일로 돌려받아도 한글이 깨지지 않게 항상 UTF-8로 출력한다.
        System.setOut(new java.io.PrintStream(new java.io.FileOutputStream(java.io.FileDescriptor.out), true, "UTF-8"));
        if (args.length < 1) {
            System.err.println("사용법: java -cp out cello.plan.Compare <시나리오 폴더> [--agv N] [--buffer N] [--map 폴더] [--speed cm/s] [--strategies A,B] [--required id,id] [--param k=v] [--out 폴더]");
            System.exit(2);
        }
        Path dir = Paths.get(args[0]);
        StrategyRunner.Options opt = new StrategyRunner.Options();
        List<String> ids = new ArrayList<>(List.of("FIFO", "MAKESPAN", "SLACK", "SETUP", "BALANCE"));
        List<String> required = new ArrayList<>();
        List<String[]> params = new ArrayList<>();
        Path out = null;
        for (int k = 1; k < args.length; k++) {
            switch (args[k]) {
                case "--agv": opt.agvCount = Integer.parseInt(args[++k]); break;
                case "--buffer": opt.bufferSize = Integer.parseInt(args[++k]); break;
                case "--map": opt.mapDir = Paths.get(args[++k]); break;
                case "--speed": opt.agvSpeedCmPerSec = Double.parseDouble(args[++k]); break;
                case "--strategies": ids = List.of(args[++k].split(",")); break;
                case "--required": required = List.of(args[++k].split(",")); break;
                case "--param": params.add(args[++k].split("=", 2)); break;
                case "--out": out = Paths.get(args[++k]); break;
                default: throw new IllegalArgumentException("알 수 없는 옵션: " + args[k]);
            }
        }
        List<StrategySpec> specs = new ArrayList<>();
        for (String id : ids) {
            StrategySpec s = StrategySpec.of(id);
            for (String[] p : params) s.with(p[0], Double.parseDouble(p[1]));
            for (String r : required) s.required(r);
            specs.add(s);
        }
        List<StrategyRunner.Result> results = StrategyRunner.compare(dir, opt, specs);
        System.out.print(table(dir.getFileName().toString(), results));
        if (out != null) {
            Files.createDirectories(out);
            StringBuilder json = new StringBuilder("[");
            for (int k = 0; k < results.size(); k++) {
                StrategyRunner.Result r = results.get(k);
                StrategyRunner.writeEvents(r, out.resolve("events_" + r.spec.strategyId + ".json"));
                json.append(k == 0 ? "\n  " : ",\n  ").append("{\"strategy\": ").append(r.spec.toJson())
                    .append(", \"violations\": ").append(r.violations.size()).append(", \"kpi\": ").append(r.kpi.toJson()).append("}");
            }
            Files.write(out.resolve("kpi.json"), (json + "\n]\n").getBytes(java.nio.charset.StandardCharsets.UTF_8));
        }
    }

    static String table(String name, List<StrategyRunner.Result> rs) {
        StringBuilder b = new StringBuilder();
        b.append("### ").append(name).append("\n\n");
        b.append("| 전략 | 완료 | 완료시간(h) | 최소 여유(분) | 평균 여유(분) | 납기 준수율 | 지연 대수 | 총 지연(분) | 셋업(분/횟수) | 16h 내 완료 | 가동률 편차(%p) | 종류 내 격차(%p) | 계산(ms) | 위반 |\n");
        b.append("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|\n");
        for (StrategyRunner.Result r : rs) {
            Kpi k = r.kpi;
            b.append(String.format(Locale.ROOT, "| %s | %d/%d | %.2f | %s | %s | %s | %d | %.0f | %.0f/%d | %d | %.1f | %.1f | %.0f | %d |\n",
                r.spec.strategyId, k.completed, k.vehicles, k.makespanSec / 3600,
                Double.isNaN(k.minSlackSec) ? "-" : String.format(Locale.ROOT, "%.0f", k.minSlackSec / 60),
                Double.isNaN(k.meanSlackSec) ? "-" : String.format(Locale.ROOT, "%.0f", k.meanSlackSec / 60),
                Double.isNaN(k.onTimeRate) ? "-" : String.format(Locale.ROOT, "%.1f%%", 100 * k.onTimeRate),
                k.lateCount, k.totalTardinessSec / 60, k.setupTotalSec / 60, k.setupCount, k.completedWithin16h,
                k.cellUtilStdevPct, k.cellUtilSpreadPct, k.computeMillis, r.violations.size()));
        }
        for (StrategyRunner.Result r : rs) {
            if (!r.violations.isEmpty()) {
                b.append("\n- ").append(r.spec.strategyId).append(" 위반 ").append(r.violations.size()).append("건, 처음 3건: ")
                    .append(String.join(" / ", r.violations.subList(0, Math.min(3, r.violations.size())))).append("\n");
            }
            if (!r.kpi.finished) b.append("\n- ").append(r.spec.strategyId).append(": 제한 시간 안에 끝나지 않음\n");
        }
        return b.append("\n").toString();
    }
}
