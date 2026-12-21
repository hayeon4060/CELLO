package cello.plan;

import java.io.IOException;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * 필수 주문 우선 재계산. 필수 주문을 지정하면 (1) 필수 주문 차량이 가장 먼저 투입되고(전략과 무관) (2) 필수 주문끼리는 납기 여유가 작은 차부터,
 * (3) 가장 빨리 끝나는 셀로, (4) 셀이 비면 먼저 받는다. 그다음 후보 전략·파라미터를 모두 돌려
 * 필수 주문 지연 대수 → 필수 주문 총 지연 → 전체 총 지연 → 완료시간 순서로 가장 좋은 조합을 고른다.
 *
 * 판정(결과 status):
 *  ALL_REQUIRED_MET        시험한 조합 중 필수 주문을 모두 납기 안에 끝내는 것이 있다
 *  BEST_FOUND_NOT_PROVEN   없다. 가장 지연이 작은 조합을 돌려준다. 불가능을 증명하지는 못했다(탐색 범위 안에서 못 찾음)
 *  PROVEN_IMPOSSIBLE       표준 작업시간만으로도 납기를 못 맞추는 필수 주문이 있다(어떤 투입 순서로도 불가능)
 * 이 판정은 전 주문의 납기 충족 탐색이 아니다. 필수 주문이 아닌 주문의 지연은 최소화 대상이 아니라 비교 기준일 뿐이다.
 */
public final class RequiredSolver {
    public static final class Outcome {
        public String status;
        public StrategySpec best;
        public Kpi kpi;
        public RequiredReport report;
        public int tried;
        public double elapsedMillis;
    }

    static List<StrategySpec> candidates(List<String> required) {
        List<StrategySpec> out = new ArrayList<>();
        for (String id : Strategies.IDS) out.add(withRequired(StrategySpec.of(id), required));
        out.add(withRequired(StrategySpec.of("SLACK").with("priority", 1), required));
        out.add(withRequired(StrategySpec.of("SLACK").with("accept", 0), required));
        out.add(withRequired(StrategySpec.of("SLACK").with("priority", 1).with("accept", 0).with("urgentFirst", 0), required));
        out.add(withRequired(StrategySpec.of("SETUP").with("campaignMax", 4).with("switchBy", 1).with("acceptSame", 0).with("guardSlackSec", 14400), required));
        out.add(withRequired(StrategySpec.of("MAKESPAN").with("window", 12), required));
        out.add(withRequired(StrategySpec.of("MAKESPAN").with("bnSetup", 0), required));
        return out;
    }

    private static StrategySpec withRequired(StrategySpec s, List<String> required) {
        for (String id : required) s.required(id);
        return s;
    }

    public static Outcome solve(Path scenarioDir, StrategyRunner.Options opt, List<String> required) throws IOException {
        return solve(() -> {
            try {
                Scenario sc = Scenario.load(scenarioDir);
                if (opt != null) sc.override(opt.agvCount, opt.bufferSize, opt.mapDir, opt.agvSpeedCmPerSec);
                return sc;
            } catch (IOException e) {
                throw new java.io.UncheckedIOException(e);
            }
        }, opt == null ? 7.0 * 24 * 3600 : opt.maxSimSec, required);
    }

    /** 시나리오를 매번 새로 만들어 주는 공급자로 푼다(시험에서 납기를 바꿔 쓰기 위함). */
    static Outcome solve(java.util.function.Supplier<Scenario> source, double maxSimSec, List<String> required) {
        long t0 = System.nanoTime();
        Outcome best = null;
        double[] bestKey = null;
        for (StrategySpec spec : candidates(required)) {
            Scenario sc = source.get();
            PlanSim sim = new PlanSim(sc, spec);
            boolean ok = sim.runToEnd(maxSimSec);
            List<String> violations = Validator.check(sc, sim.events);
            if (!violations.isEmpty() || !ok) continue;
            Kpi k = KpiCalculator.compute(sc, sim.events, ok, 0);
            RequiredReport rep = RequiredReport.compute(sc, sim.events, required);
            double[] key = {rep.lateCount, rep.totalTardinessSec, k.totalTardinessSec, k.makespanSec};
            if (bestKey == null || lex(key, bestKey) < 0) {
                bestKey = key;
                best = new Outcome();
                best.best = spec;
                best.kpi = k;
                best.report = rep;
            }
        }
        if (best == null) throw new IllegalStateException("제약을 지키는 실행이 없습니다");
        best.tried = candidates(required).size();
        best.elapsedMillis = (System.nanoTime() - t0) / 1e6;
        boolean proven = false;
        for (RequiredReport.Item it : best.report.items) if (it.status.equals("PROVEN_IMPOSSIBLE")) proven = true;
        best.status = best.report.lateCount == 0 ? "ALL_REQUIRED_MET" : proven ? "PROVEN_IMPOSSIBLE" : "BEST_FOUND_NOT_PROVEN";
        return best;
    }

    private static int lex(double[] a, double[] b) {
        for (int i = 0; i < a.length; i++) {
            if (Math.abs(a[i] - b[i]) > 1e-6) return a[i] < b[i] ? -1 : 1;
        }
        return 0;
    }

    /** 사용: java -cp out cello.plan.RequiredSolver <시나리오 폴더> <필수 주문 ID,...> [--agv N --buffer N --map 폴더 --speed N] */
    public static void main(String[] args) throws IOException {
        StrategyRunner.Options o = new StrategyRunner.Options();
        for (int i = 2; i + 1 < args.length; i += 2) {
            switch (args[i]) {
                case "--agv": o.agvCount = Integer.parseInt(args[i + 1]); break;
                case "--buffer": o.bufferSize = Integer.parseInt(args[i + 1]); break;
                case "--map": o.mapDir = java.nio.file.Paths.get(args[i + 1]); break;
                case "--speed": o.agvSpeedCmPerSec = Double.parseDouble(args[i + 1]); break;
                default: throw new IllegalArgumentException(args[i]);
            }
        }
        List<String> req = java.util.Arrays.asList(args[1].split(","));
        Outcome r = solve(java.nio.file.Paths.get(args[0]), o, req);
        java.io.PrintStream out = new java.io.PrintStream(new java.io.FileOutputStream(java.io.FileDescriptor.out), true, "UTF-8");
        out.println("판정: " + r.status + " (시험한 조합 " + r.tried + "개, " + String.format(Locale.ROOT, "%.0f", r.elapsedMillis) + " ms)");
        out.println("선택: " + r.best.toJson());
        for (RequiredReport.Item it : r.report.items) {
            out.println(String.format(Locale.ROOT, "  %s 납기 %.0f 완료 %.0f 지연 %.0f 하한 %.0f → %s", it.orderId, it.dueSec, it.completedSec, it.tardinessSec, it.lowerBoundSec, it.status));
        }
        out.println(String.format(Locale.ROOT, "전체: 완료시간 %.2fh 지연 %d대 총 지연 %.0f분", r.kpi.makespanSec / 3600, r.kpi.lateCount, r.kpi.totalTardinessSec / 60));
    }
}
