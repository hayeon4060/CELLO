package cello.plan;

import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.List;
import java.util.Locale;

/**
 * 검증 전용: 전략별 계산시간을 같은 JVM에서 반복 측정한다(첫 회 = 예열 없음, 이후 = 예열됨).
 * 시간 범위는 StrategyRunner.run과 같다(PlanSim 생성~runToEnd, 입력 읽기·KPI·검증 제외).
 * 사용: java -cp out cello.plan.Bench60 <시나리오 폴더> <버전> <회수> [--agv 12] [--buffer 3] [--map 폴더] [--speed 40]
 * 출력: 한 줄 = 한 측정 JSON {strategy, version, run, ms, makespanSec, lateCount, violations}
 */
public final class Bench60 {
    public static void main(String[] a) throws Exception {
        Path dir = Paths.get(a[0]);
        String ver = a[1];
        int n = Integer.parseInt(a[2]);
        StrategyRunner.Options opt = new StrategyRunner.Options();
        for (int k = 3; k < a.length; k++) {
            switch (a[k]) {
                case "--agv": opt.agvCount = Integer.parseInt(a[++k]); break;
                case "--buffer": opt.bufferSize = Integer.parseInt(a[++k]); break;
                case "--map": opt.mapDir = Paths.get(a[++k]); break;
                case "--speed": opt.agvSpeedCmPerSec = Double.parseDouble(a[++k]); break;
                default: throw new IllegalArgumentException(a[k]);
            }
        }
        for (String id : List.of("FIFO", "MAKESPAN", "SLACK", "SETUP", "BALANCE")) {
            for (int r = 1; r <= n; r++) {
                StrategyRunner.Result res = StrategyRunner.run(dir, opt, new StrategySpec(id, ver));
                System.out.println(String.format(Locale.ROOT,
                    "{\"strategy\":\"%s\",\"version\":\"%s\",\"run\":%d,\"ms\":%.1f,\"makespanSec\":%.0f,\"lateCount\":%d,\"violations\":%d}",
                    id, ver, r, res.kpi.computeMillis, res.kpi.makespanSec, res.kpi.lateCount, res.violations.size()));
            }
        }
    }
}
