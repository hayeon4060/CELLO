package cello.plan;

import java.io.IOException;
import java.io.PrintStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.stream.Collectors;

/**
 * 전략별 파라미터 격자 탐색과 FIFO 대비 성과 평가.
 *
 * 순서: (1) 기본 규칙 성과 → (2) 학습 시나리오에서 격자 전수 탐색 → (3) 선정한 파라미터를 고정해 검증 시나리오에 적용 →
 *       (4) --unseen이면 탐색·규칙 수정에 한 번도 쓰지 않은 시나리오(plan/testdata_final)에 적용.
 * 모든 실행은 먼저 하드 제약(전 차량 완료, 셀·버퍼·AGV·공정순서 위반 없음)을 확인한다. 위반이면 예외로 중단한다.
 * 그다음 목적별 KPI를 FIFO와 비교한다. 개선율은 평균뿐 아니라 시나리오별, 최악, 개선 성공 비율로 기록한다.
 *
 * 목적별 1차 KPI(이득, 클수록 좋음)와 함께 지켜야 하는 조건(상충 확인)
 *  MAKESPAN: 완료시간 단축률(%)          조건: 지연 대수가 FIFO보다 늘지 않을 것
 *  SLACK   : 최소 납기 여유 증가(분)     조건: 완료시간이 FIFO의 +2% 이내, 지연 대수가 늘지 않을 것
 *  SETUP   : 총 셋업 시간 감소율(%)      조건: 완료시간이 FIFO의 +2% 이내, 지연 대수가 늘지 않을 것
 *  BALANCE : 같은 종류 셀 가동률 격차 감소(%p)  조건: 완료시간이 FIFO의 +2% 이내
 * "성공" = 1차 KPI가 FIFO보다 좋고 조건도 지킨 시나리오.
 *
 * 사용: java -cp out cello.plan.Tune [--unseen] [--out 결과.md] [--csv 격자결과.csv]
 */
public final class Tune {
    static final Path DATA = Paths.get("../../../UNREAL/TestData");
    static final Path UNSEEN_DIR = Paths.get("testdata_unseen");
    static final Path FINAL_DIR = Paths.get("testdata_final");
    static final String[] TRAIN = {"v2_due50", "v2_group5", "v2_verify3", "day100"};
    // u1~u6은 v0.2 결과를 보고 규칙(v0.3)을 고친 뒤이므로 더 이상 미사용이 아니다. 검증으로 쓴다.
    static final String[] VALID = {"v2_due30", "v2_due70", "v2_group10", "v2_mixed8", "v2_base8", "u1_group3", "u2_verify3", "u3_group2_tight", "u4_mixed", "u5_hev", "u6_vol80"};
    // v0.3 규칙·격자를 확정한 뒤 처음 실행하는 시나리오
    static final String[] UNSEEN = {"f1_group3", "f2_verify3", "f3_group2_tight", "f4_mixed", "f5_ev", "f6_vol80"};
    static final double MAKESPAN_TOL = 1.02;

    static Path dirOf(String sc) {
        boolean numbered = sc.length() > 1 && sc.charAt(1) >= '0' && sc.charAt(1) <= '9';
        if (sc.startsWith("u") && numbered) return UNSEEN_DIR.resolve(sc);
        if (sc.startsWith("f") && numbered) return FINAL_DIR.resolve(sc);
        if (sc.startsWith("g") && numbered) return Paths.get("testdata_v04_unseen").resolve(sc);
        return DATA.resolve(sc);
    }

    static Map<String, Map<String, double[]>> grids() {
        Map<String, Map<String, double[]>> g = new LinkedHashMap<>();
        Map<String, double[]> m = new LinkedHashMap<>();
        m.put("bnSetup", new double[] {0, 1});
        m.put("priority", new double[] {0, 1});
        m.put("window", new double[] {0, 6, 12, 24});
        m.put("bnTarget", new double[] {0, 0.75});
        m.put("acceptLongest", new double[] {0, 1});
        g.put("MAKESPAN", m);
        Map<String, double[]> s = new LinkedHashMap<>();
        s.put("priority", new double[] {0, 1});
        s.put("accept", new double[] {0, 1});
        s.put("maxWip", new double[] {0, 24, 36, 48});
        s.put("urgentFirst", new double[] {0, 1});
        g.put("SLACK", s);
        Map<String, double[]> t = new LinkedHashMap<>();
        t.put("campaignMax", new double[] {2, 3, 4, 6, 8, 12, 20, 40});
        t.put("switchBy", new double[] {0, 1});
        t.put("acceptSame", new double[] {0, 1});
        t.put("guardSlackSec", new double[] {0, 3600, 14400});
        t.put("cellTolSec", new double[] {0, 1200, 99999});
        g.put("SETUP", t);
        return g;
    }

    static StrategyRunner.Options standard() {
        StrategyRunner.Options o = new StrategyRunner.Options();
        o.agvCount = 12;
        o.bufferSize = 3;
        o.mapDir = DATA.resolve("map_hong_factoryrun");
        o.agvSpeedCmPerSec = 40;
        return o;
    }

    static List<Map<String, Double>> combos(Map<String, double[]> grid) {
        List<Map<String, Double>> out = new ArrayList<>();
        out.add(new LinkedHashMap<>());
        for (Map.Entry<String, double[]> e : grid.entrySet()) {
            List<Map<String, Double>> next = new ArrayList<>();
            for (Map<String, Double> base : out) {
                for (double v : e.getValue()) {
                    Map<String, Double> c = new LinkedHashMap<>(base);
                    c.put(e.getKey(), v);
                    next.add(c);
                }
            }
            out = next;
        }
        return out;
    }

    static StrategySpec spec(String id, Map<String, Double> params) {
        StrategySpec s = StrategySpec.of(id);
        for (Map.Entry<String, Double> e : params.entrySet()) s.with(e.getKey(), e.getValue());
        return s;
    }

    static final java.util.concurrent.atomic.AtomicInteger RUNS = new java.util.concurrent.atomic.AtomicInteger();

    /** 하드 제약(제약 위반은 runKpi가 예외, 미완료는 여기서 예외)을 확인하고 KPI를 돌려준다. */
    static Kpi run(String scenario, StrategySpec spec) {
        try {
            RUNS.incrementAndGet();
            Kpi k = StrategyRunner.runKpi(dirOf(scenario), standard(), spec);
            if (!k.finished || k.completed != k.vehicles) {
                throw new IllegalStateException("전 차량 미완료: " + scenario + " " + spec.toJson());
            }
            return k;
        } catch (IOException e) {
            throw new RuntimeException(e);
        }
    }

    static Map<String, Kpi> runAll(StrategySpec spec, String[] scenarios) {
        Map<String, Kpi> out = new LinkedHashMap<>();
        for (String s : scenarios) out.put(s, run(s, spec));
        return out;
    }

    /** 1차 KPI 이득(클수록 좋음). 단위는 단위 문자열 참고. NaN이면 비교 불가(납기 없음). */
    static double gain(String id, Kpi k, Kpi f) {
        switch (id) {
            case "MAKESPAN": return 100 * (1 - k.makespanSec / f.makespanSec);
            case "SLACK": return Double.isNaN(k.minSlackSec) ? Double.NaN : (k.minSlackSec - f.minSlackSec) / 60;
            case "SETUP": return 100 * (1 - k.setupTotalSec / Math.max(1, f.setupTotalSec));
            default: return f.cellUtilSpreadPct - k.cellUtilSpreadPct;
        }
    }

    static String unit(String id) {
        return id.equals("MAKESPAN") ? "완료시간 단축(%)" : id.equals("SLACK") ? "최소 여유 증가(분)" : id.equals("SETUP") ? "셋업 감소(%)" : "격차 감소(%p)";
    }

    /** 함께 지켜야 하는 조건. */
    static boolean conditionOk(String id, Kpi k, Kpi f) {
        boolean mk = k.makespanSec <= f.makespanSec * MAKESPAN_TOL;
        switch (id) {
            case "MAKESPAN": return k.lateCount <= f.lateCount;
            case "BALANCE": return mk;
            default: return mk && k.lateCount <= f.lateCount;
        }
    }

    /** 비용 벡터(사전식, 작을수록 좋음). 학습 시나리오만 쓴다. */
    static double[] cost(String id, Map<String, Kpi> kpis, Map<String, Kpi> base, String[] scenarios) {
        double mk = 0, tard = 0, slack = 0, setup = 0, viol = 0;
        int n = 0;
        for (String s : scenarios) {
            Kpi k = kpis.get(s), b = base.get(s);
            mk += k.makespanSec / b.makespanSec;
            setup += k.setupTotalSec / Math.max(1, b.setupTotalSec);
            if (!conditionOk(id, k, b)) viol += 1 + Math.max(0, k.makespanSec / b.makespanSec - MAKESPAN_TOL);
            if (!Double.isNaN(k.minSlackSec)) {
                tard += (k.totalTardinessSec + 600) / (b.totalTardinessSec + 600);
                slack += k.minSlackSec;
                n++;
            }
        }
        int m = scenarios.length;
        switch (id) {
            case "MAKESPAN": return new double[] {viol, mk / m};
            case "SLACK": return new double[] {viol, tard / Math.max(1, n), -slack / Math.max(1, n), mk / m};
            default: return new double[] {viol, setup / m, mk / m};
        }
    }

    static int lex(double[] a, double[] b) {
        for (int i = 0; i < a.length; i++) {
            if (Math.abs(a[i] - b[i]) > 1e-9) return a[i] < b[i] ? -1 : 1;
        }
        return 0;
    }

    static String[] trainFor(String id) {
        return id.equals("SLACK") ? new String[] {"v2_due50", "day100"} : TRAIN;
    }

    public static void main(String[] args) throws IOException {
        Path outFile = null, csvFile = null;
        boolean unseen = false;
        for (int k = 0; k < args.length; k++) {
            if (args[k].equals("--out")) outFile = Paths.get(args[++k]);
            else if (args[k].equals("--csv")) csvFile = Paths.get(args[++k]);
            else if (args[k].equals("--unseen")) unseen = true;
        }
        long t0 = System.nanoTime();
        StringBuilder md = new StringBuilder();
        StringBuilder csv = new StringBuilder("strategy,params,cost\n");
        List<String> evalSets = new ArrayList<>();
        evalSets.addAll(java.util.Arrays.asList(TRAIN));
        evalSets.addAll(java.util.Arrays.asList(VALID));
        if (unseen) evalSets.addAll(java.util.Arrays.asList(UNSEEN));
        String[] all = evalSets.toArray(new String[0]);
        Map<String, Kpi> fifo = runAll(StrategySpec.of("FIFO"), all);

        md.append("## 실험 구성\n\n");
        md.append("- 조건: AGV 12대, 버퍼 3칸, map_hong_factoryrun, 40 cm/s, 작업시간 편차 0, 같은 주문·같은 설비\n");
        md.append("- 학습(탐색에 사용): ").append(String.join(", ", TRAIN)).append(" (SLACK은 납기가 있는 v2_due50, day100만)\n");
        md.append("- 검증(파라미터 고정 후 적용, 단 기본값 결과는 설계 중 본 적 있음): ").append(String.join(", ", VALID)).append("\n");
        md.append("- 미사용(규칙·파라미터 확정 뒤 처음 실행): ").append(unseen ? String.join(", ", UNSEEN) : "이번 실행에서는 제외").append("\n");
        md.append("- 하드 제약: 전 차량 완료, 셀 이중점유·버퍼·AGV 수·공정순서 위반 없음. 모든 실행에서 확인했고 위반 0건이다(위반이 있으면 실행이 중단된다).\n");
        md.append("- 주의: v2_due30·due50·due70은 같은 주문 풀에 납기 배율만 다르다. 서로 독립 표본이 아니다.\n\n");

        Map<String, Map<String, double[]>> grids = grids();
        Map<String, String> summary = new LinkedHashMap<>();
        StringBuilder detail = new StringBuilder();
        StringBuilder camp = new StringBuilder();
        long searchRuns = 0;
        long searchMs = 0;
        StringBuilder cost = new StringBuilder("| 전략 | 격자 조합 수 | 탐색 실행 수 | 탐색 시간(초) | 1회 실행(ms, 평균) |\n|---|---:|---:|---:|---:|\n");

        List<String> ids = new ArrayList<>(grids.keySet());
        ids.add("BALANCE");
        for (String id : ids) {
            String[] train = trainFor(id);
            Map<String, Double> bestParams = new LinkedHashMap<>();
            double[] bestCost = null;
            int combosN = 1;
            long ms0 = System.nanoTime();
            int runs0 = RUNS.get();
            if (grids.containsKey(id)) {
                List<Map<String, Double>> cs = combos(grids.get(id));
                combosN = cs.size();
                final Map<String, Kpi> baseTrain = new LinkedHashMap<>();
                for (String sc : train) baseTrain.put(sc, fifo.get(sc));
                List<double[]> costs = cs.parallelStream().map(c -> cost(id, runAll(spec(id, c), train), baseTrain, train)).collect(Collectors.toList());
                int best = 0;
                for (int i = 1; i < cs.size(); i++) if (lex(costs.get(i), costs.get(best)) < 0) best = i;
                for (int i = 0; i < cs.size(); i++) csv.append(id).append(",\"").append(cs.get(i)).append("\",\"").append(java.util.Arrays.toString(costs.get(i))).append("\"\n");
                bestParams = cs.get(best);
                bestCost = costs.get(best);
            }
            long ms = (System.nanoTime() - ms0) / 1_000_000;
            int runs = RUNS.get() - runs0;
            searchRuns += runs;
            searchMs += ms;
            StrategySpec def = StrategySpec.of(id);
            StrategySpec tuned = spec(id, bestParams);
            Map<String, Kpi> defK = runAll(def, all);
            Map<String, Kpi> tunedK = runAll(tuned, all);
            double meanRunMs = 0;
            for (Kpi k : tunedK.values()) meanRunMs += k.computeMillis;
            meanRunMs /= tunedK.size();
            cost.append(String.format(Locale.ROOT, "| %s | %d | %d | %.1f | %.1f |\n", id, combosN, runs, ms / 1000.0, meanRunMs));

            detail.append("### ").append(id).append("\n\n");
            detail.append("- 1차 KPI: ").append(unit(id)).append(" (FIFO 대비, 클수록 좋음)\n");
            detail.append("- 기본값: `").append(def.params).append("` / 탐색값: `").append(bestParams).append("`");
            if (bestCost != null) detail.append(" (학습 비용 ").append(Arrays(bestCost)).append(")");
            detail.append("\n\n");
            detail.append("| 시나리오 | 구분 | 버전 | 완료(h) | 완료 Δ% | 지연 대수(FIFO) | 총 지연(분) | 최소 여유(분)(FIFO) | 셋업(분) Δ% | 가동률 격차(%p)(FIFO) | 1차 KPI 이득 | 조건 |\n|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|\n");
            for (String sc : all) {
                String tag = java.util.Arrays.asList(TRAIN).contains(sc) ? "학습" : java.util.Arrays.asList(VALID).contains(sc) ? "검증" : "미사용";
                row(detail, id, sc, tag, "기본값", defK.get(sc), fifo.get(sc));
                row(detail, id, sc, tag, "탐색값", tunedK.get(sc), fifo.get(sc));
            }
            detail.append("\n");
            for (String ver : new String[] {"기본값", "탐색값"}) {
                Map<String, Kpi> kk = ver.equals("기본값") ? defK : tunedK;
                for (String grp : new String[] {"학습", "검증", "미사용"}) {
                    List<String> scs = new ArrayList<>();
                    for (String sc : all) {
                        String tag = java.util.Arrays.asList(TRAIN).contains(sc) ? "학습" : java.util.Arrays.asList(VALID).contains(sc) ? "검증" : "미사용";
                        if (tag.equals(grp)) scs.add(sc);
                    }
                    if (id.equals("SLACK") && grp.equals("학습")) scs.retainAll(java.util.Arrays.asList(train));
                    if (scs.isEmpty()) continue;
                    summary.put(id + "|" + ver + "|" + grp, stats(id, kk, fifo, scs));
                }
            }
        }
        md.append("## 요약: FIFO 대비 개선 (평균·최악·성공 비율)\n\n");
        md.append("성공 = 1차 KPI가 FIFO보다 좋고 함께 지킬 조건(완료시간 +2% 이내·지연 대수 유지 등)도 지킨 시나리오. 최악은 1차 KPI 이득의 최솟값.\n\n");
        md.append("| 전략 | 버전 | 집합 | 1차 KPI | 평균 이득 | 최악 | 성공/시나리오 |\n|---|---|---|---|---:|---:|---:|\n");
        for (Map.Entry<String, String> e : summary.entrySet()) {
            String[] p = e.getKey().split("\\|");
            md.append("| ").append(p[0]).append(" | ").append(p[1]).append(" | ").append(p[2]).append(" | ").append(unit(p[0])).append(" | ").append(e.getValue()).append(" |\n");
        }
        md.append("\n");

        // SETUP 캠페인 길이 민감도: 다른 파라미터는 기본값, 학습 시나리오 평균
        camp.append("## SETUP 캠페인 길이 분석\n\n");
        camp.append("다른 파라미터는 기본값(switchBy 0, acceptSame 1, guardSlackSec 0)으로 두고 최대 연속 투입 대수만 바꾼 학습 시나리오 평균(FIFO=100).\n\n");
        camp.append("| campaignMax | 완료시간 | 총 셋업 | 지연 대수 합 |\n|---:|---:|---:|---:|\n");
        double[] lens = {2, 3, 4, 6, 8, 12, 20, 40, 9999};
        for (double len : lens) {
            Map<String, Kpi> kp = runAll(spec("SETUP", new LinkedHashMap<>(java.util.Map.of("campaignMax", len))), TRAIN);
            double mk = 0, su = 0;
            int late = 0;
            for (String sc : TRAIN) {
                mk += kp.get(sc).makespanSec / fifo.get(sc).makespanSec;
                su += kp.get(sc).setupTotalSec / Math.max(1, fifo.get(sc).setupTotalSec);
                late += kp.get(sc).lateCount;
            }
            camp.append(String.format(Locale.ROOT, "| %s | %.1f | %.1f | %d |\n", len >= 9999 ? "제한 없음" : String.valueOf((int) len), 100 * mk / TRAIN.length, 100 * su / TRAIN.length, late));
        }
        int fl = 0;
        for (String sc : TRAIN) fl += fifo.get(sc).lateCount;
        camp.append("\n(FIFO 지연 대수 합 ").append(fl).append(")\n\n");

        md.append(camp).append("## 시나리오별 상세\n\n").append(detail);
        md.append("## 계산 비용 (실제 MES에서 쓸 수 있는가)\n\n").append(cost);
        md.append(String.format(Locale.ROOT, "\n탐색 총 실행 %d회, 탐색 시간 %.1f초(병렬 %d스레드). 1회 실행은 60~100대 기준 약 0.1초(병렬 탐색 중 측정, 단독 실행은 더 빠를 수 있다). 5개 전략을 모두 돌려도 1초 안팎이라 MES가 요청 시점에 비교 계산을 해도 된다. 격자 탐색은 설정이 바뀔 때만 하는 오프라인 작업으로 둔다(수십 초)\n",
            searchRuns, searchMs / 1000.0, Runtime.getRuntime().availableProcessors()));
        md.append(String.format(Locale.ROOT, "전체 소요 %.1f초\n", (System.nanoTime() - t0) / 1e9));
        if (outFile != null) Files.write(outFile, md.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
        if (csvFile != null) Files.write(csvFile, csv.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
        PrintStream out = new PrintStream(new java.io.FileOutputStream(java.io.FileDescriptor.out), true, "UTF-8");
        out.print(md);
    }

    static String Arrays(double[] v) {
        StringBuilder b = new StringBuilder("(");
        for (int i = 0; i < v.length; i++) b.append(i == 0 ? "" : ", ").append(String.format(Locale.ROOT, "%.3f", v[i]));
        return b.append(")").toString();
    }

    static String stats(String id, Map<String, Kpi> kk, Map<String, Kpi> fifo, List<String> scs) {
        double sum = 0, worst = Double.MAX_VALUE;
        int n = 0, ok = 0;
        for (String sc : scs) {
            double g = gain(id, kk.get(sc), fifo.get(sc));
            if (Double.isNaN(g)) continue;
            n++;
            sum += g;
            worst = Math.min(worst, g);
            if (g > 1e-9 && conditionOk(id, kk.get(sc), fifo.get(sc))) ok++;
        }
        if (n == 0) return "- | - | -";
        return String.format(Locale.ROOT, "%.1f | %.1f | %d/%d", sum / n, worst, ok, n);
    }

    static void row(StringBuilder md, String id, String sc, String tag, String ver, Kpi k, Kpi f) {
        double g = gain(id, k, f);
        md.append(String.format(Locale.ROOT, "| %s | %s | %s | %.2f | %+.1f | %d (%d) | %.0f | %s (%s) | %+.1f | %.1f (%.1f) | %s | %s |\n",
            sc, tag, ver, k.makespanSec / 3600, 100 * (k.makespanSec / f.makespanSec - 1), k.lateCount, f.lateCount, k.totalTardinessSec / 60,
            Double.isNaN(k.minSlackSec) ? "-" : String.format(Locale.ROOT, "%.0f", k.minSlackSec / 60),
            Double.isNaN(f.minSlackSec) ? "-" : String.format(Locale.ROOT, "%.0f", f.minSlackSec / 60),
            100 * (k.setupTotalSec / Math.max(1, f.setupTotalSec) - 1), k.cellUtilSpreadPct, f.cellUtilSpreadPct,
            Double.isNaN(g) ? "-" : String.format(Locale.ROOT, "%+.1f", g), conditionOk(id, k, f) ? "충족" : "위반"));
    }
}
