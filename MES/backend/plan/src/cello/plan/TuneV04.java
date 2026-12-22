package cello.plan;

import java.io.IOException;
import java.io.PrintStream;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.stream.Collectors;

/**
 * v0.4 규칙 탐색과 FIFO·v0.3·v0.4 비교. v0.3 결과(Tune)는 건드리지 않는다.
 *
 * 시나리오 구분
 *  탐색: v0.3 학습 4개 + f1~f6 (f1~f6은 v0.4 원인 분석에 썼으므로 탐색에 넣는다)
 *  검증: v0.3 검증 11개(v2_* 5개 + u1~u6). 탐색에 쓰지 않는다.
 *  미사용: g1~g8(testdata_v04_unseen). 규칙·파라미터를 확정(커밋)한 뒤 --final로 한 번만 실행한다.
 *
 * 같은 조건(Tune.standard)에서 FIFO, v0.3(문서 docs/10의 탐색값), v0.4를 비교한다. 성공 판정은 세 버전 모두 같은 기준이다.
 *  v0.3 조건: Tune.conditionOk (MAKESPAN 지연 대수 ≤ FIFO / SLACK·SETUP 완료 +2% 이내·지연 대수 ≤ FIFO / BALANCE 완료 +2% 이내)
 *  v0.4 추가 조건(BALANCE): 지연 대수 ≤ FIFO, 총 셋업 ≤ FIFO
 *
 * 사용:
 *  java -cp out cello.plan.TuneV04 --search [--out search.md] [--csv grid.csv]   격자 탐색 + 단일 변경 분석(탐색·검증 집합)
 *  java -cp out cello.plan.TuneV04 --eval [--final] [--out eval.md]               v0.4 기본값(ruleSetVersion 0.4) 평가
 */
public final class TuneV04 {
    static final String V04 = "0.4.0-draft";
    static final String V03 = "0.3.0-draft";
    static final String[] SEARCH = {"v2_due50", "v2_group5", "v2_verify3", "day100", "f1_group3", "f2_verify3", "f3_group2_tight", "f4_mixed", "f5_ev", "f6_vol80"};
    static final String[] VALID = Tune.VALID;
    static final String[] FINAL = {"g1_group3", "g2_verify3", "g3_group2_tight", "g4_mixed", "g5_hev", "g6_vol80", "g7_group5_tight", "g8_ev_vol70"};
    static final String[] IDS = {"MAKESPAN", "SLACK", "SETUP", "BALANCE"};

    /** v0.3 비교 기준: docs/10·docs/11에 적은 v0.3 탐색값. */
    static Map<String, Double> v03Params(String id) {
        Map<String, Double> m = new LinkedHashMap<>();
        switch (id) {
            case "MAKESPAN": m.put("bnSetup", 1.0); m.put("priority", 1.0); m.put("window", 0.0); m.put("bnTarget", 0.0); m.put("acceptLongest", 0.0); break;
            case "SLACK": m.put("priority", 1.0); m.put("accept", 0.0); m.put("maxWip", 0.0); m.put("urgentFirst", 0.0); break;
            case "SETUP": m.put("campaignMax", 40.0); m.put("switchBy", 1.0); m.put("acceptSame", 0.0); m.put("guardSlackSec", 3600.0); m.put("cellTolSec", 1200.0); break;
            default: break;
        }
        return m;
    }

    static StrategySpec specOf(String id, String version, Map<String, Double> params) {
        StrategySpec s = new StrategySpec(id, version);
        for (Map.Entry<String, Double> e : params.entrySet()) s.with(e.getKey(), e.getValue());
        return s;
    }

    static StrategySpec v03(String id) { return specOf(id, V03, v03Params(id)); }

    /** v0.4 탐색 격자. 기준은 v0.3 탐색값이고 그 위에 v0.4 파라미터를 더한다. dueGuard=0이면 guardMarginSec는 쓰지 않는다. */
    static Map<String, double[]> grid(String id) {
        Map<String, double[]> g = new LinkedHashMap<>();
        switch (id) {
            case "MAKESPAN":
                g.put("guard", new double[] {-1, 0, 1800, 3600, 7200, 14400});   // -1 = dueGuard 끔, 그 외 = dueGuard 1 + guardMarginSec
                g.put("bnStreams", new double[] {0, 1});
                g.put("bnCellTolSec", new double[] {0, 600, 1200});
                g.put("urgentFirst", new double[] {0, 1});
                g.put("window", new double[] {0, 24});
                break;
            case "SETUP":
                g.put("guard", new double[] {-1, 0, 1800, 3600, 7200, 14400});
                g.put("guardSameModel", new double[] {0, 1});
                g.put("campaignMax", new double[] {8, 12, 20, 40});
                g.put("switchBy", new double[] {0, 1});
                g.put("acceptSame", new double[] {0, 1});
                g.put("guardSlackSec", new double[] {0, 3600});
                break;
            case "BALANCE":
                g.put("guard", new double[] {-1, 0, 1800, 3600, 7200, 14400});
                g.put("balanceBy", new double[] {0, 1, 2});
                g.put("loadTolSec", new double[] {0, 600, 1800, 3600, 7200});
                g.put("cellSetupFirst", new double[] {0, 1});
                g.put("urgentFirst", new double[] {0, 1});
                break;
            default:
                break;
        }
        return g;
    }

    /** 격자 조합 → 실제 파라미터(v0.3 탐색값 위에 덮어쓴다). */
    static Map<String, Double> paramsOf(String id, Map<String, Double> combo) {
        Map<String, Double> p = new LinkedHashMap<>(v03Params(id));
        for (Map.Entry<String, Double> e : combo.entrySet()) {
            if (e.getKey().equals("guard")) {
                p.put("dueGuard", e.getValue() < 0 ? 0.0 : 1.0);
                if (e.getValue() >= 0) p.put("guardMarginSec", e.getValue());
            } else p.put(e.getKey(), e.getValue());
        }
        if (id.equals("BALANCE") && p.getOrDefault("balanceBy", 1.0) == 0) { p.remove("loadTolSec"); p.remove("cellSetupFirst"); }
        return p;
    }

    /** BALANCE v0.4 추가 조건까지 본 판정(다른 전략은 v0.3 조건과 같다). */
    static boolean condV04(String id, Kpi k, Kpi f) {
        boolean ok = Tune.conditionOk(id, k, f);
        if (id.equals("BALANCE")) ok = ok && k.lateCount <= f.lateCount && k.setupTotalSec <= f.setupTotalSec + 1e-6;
        return ok;
    }

    /**
     * 탐색 비용 [위반, 1차, 지연 대수 비율, 총 지연 비율, 보조]. 모두 작을수록 좋다. 위반 = 조건 위반 시나리오 수 + 위반 정도.
     * 1차: MAKESPAN 완료 비율 평균 / SETUP 셋업 비율 평균 / BALANCE 가동률 격차 차이(%p) 평균 / SLACK 총 지연 비율.
     * 지연 대수 비율 = 지연 대수 합 ÷ FIFO 지연 대수 합. 고르는 방법은 select().
     */
    static double[] cost(String id, Map<String, Kpi> kk, Map<String, Kpi> fifo, String[] scs) {
        double viol = 0, mk = 0, setup = 0, tard = 0, spread = 0;
        for (String s : scs) {
            Kpi k = kk.get(s), f = fifo.get(s);
            if (!condV04(id, k, f)) {
                viol += 1 + Math.max(0, k.lateCount - f.lateCount) / (double) Math.max(1, k.vehicles)
                    + Math.max(0, k.makespanSec / f.makespanSec - Tune.MAKESPAN_TOL);
                if (id.equals("BALANCE")) viol += Math.max(0, k.setupTotalSec / Math.max(1, f.setupTotalSec) - 1);
            }
            mk += k.makespanSec / f.makespanSec;
            setup += k.setupTotalSec / Math.max(1, f.setupTotalSec);
            tard += (k.totalTardinessSec + 600) / (f.totalTardinessSec + 600);
            spread += k.cellUtilSpreadPct - f.cellUtilSpreadPct;
        }
        int n = scs.length;
        double late = 0, flate = 0;
        for (String s : scs) { late += kk.get(s).lateCount; flate += fifo.get(s).lateCount; }
        double lr = late / Math.max(1, flate);
        switch (id) {
            case "MAKESPAN": return new double[] {viol, mk / n, lr, tard / n, setup / n};
            case "SETUP": return new double[] {viol, setup / n, lr, tard / n, mk / n};
            case "BALANCE": return new double[] {viol, spread / n, lr, tard / n, setup / n};
            default: return new double[] {viol, tard / n, lr, tard / n, mk / n};
        }
    }

    /** 1차 KPI 허용폭: 최선값에서 이만큼 안이면 같은 성과로 보고 지연이 적은 쪽을 고른다. */
    static double tol(String id) {
        switch (id) {
            case "MAKESPAN": return 0.005;   // 완료 비율 0.5%p
            case "SETUP": return 0.02;       // 셋업 비율 2%p
            case "BALANCE": return 1.0;      // 가동률 격차 1%p
            default: return 0;
        }
    }

    /**
     * 순위: (1) 위반이 가장 적은 것 (2) 그 안에서 1차가 최선 + 허용폭 이내인 것 (3) 지연 대수 비율 (4) 총 지연 비율 (5) 1차 (6) 보조.
     * 목적 KPI를 거의 잃지 않는 범위에서 납기 부작용이 가장 작은 조합을 고르기 위한 규칙이다(v0.4, g1~g8 실행 전에 정함).
     */
    static Integer[] rank(String id, List<double[]> costs) {
        double minViol = Double.MAX_VALUE;
        for (double[] c : costs) minViol = Math.min(minViol, c[0]);
        double best = Double.MAX_VALUE;
        for (double[] c : costs) if (c[0] <= minViol + 1e-9) best = Math.min(best, c[1]);
        final double mv = minViol, lim = best + tol(id) + 1e-9;
        Integer[] order = new Integer[costs.size()];
        for (int i = 0; i < order.length; i++) order[i] = i;
        Arrays.sort(order, (a, b) -> {
            double[] x = costs.get(a), y = costs.get(b);
            int c = Boolean.compare(x[0] > mv + 1e-9, y[0] > mv + 1e-9);
            if (c != 0) return c;
            if (x[0] > mv + 1e-9) return Tune.lex(x, y);
            c = Boolean.compare(x[1] > lim, y[1] > lim);
            if (c != 0) return c;
            double[] xs = {x[2], x[3], x[1], x[4]}, ys = {y[2], y[3], y[1], y[4]};
            return Tune.lex(xs, ys);
        });
        return order;
    }

    static Map<String, Kpi> runAll(StrategySpec spec, String[] scs) { return Tune.runAll(spec, scs); }

    static String[] concat(String[]... a) {
        List<String> out = new ArrayList<>();
        for (String[] x : a) out.addAll(Arrays.asList(x));
        return out.toArray(new String[0]);
    }

    static String setOf(String sc) {
        if (Arrays.asList(SEARCH).contains(sc)) return "탐색";
        if (Arrays.asList(VALID).contains(sc)) return "검증";
        return "미사용";
    }

    /** 한 집합의 요약 한 줄. */
    static String summary(String id, String ver, String set, Map<String, Kpi> kk, Map<String, Kpi> fifo, List<String> scs) {
        double gsum = 0, worst = Double.MAX_VALUE, mkd = 0, sud = 0, spread = 0, tard = 0, ftard = 0;
        int gn = 0, ok3 = 0, ok4 = 0, late = 0, flate = 0, worseLate = 0;
        for (String sc : scs) {
            Kpi k = kk.get(sc), f = fifo.get(sc);
            double g = Tune.gain(id, k, f);
            if (!Double.isNaN(g)) {
                gn++;
                gsum += g;
                worst = Math.min(worst, g);
                if (g > 1e-9 && Tune.conditionOk(id, k, f)) ok3++;
                if (g > 1e-9 && condV04(id, k, f)) ok4++;
            }
            mkd += 100 * (k.makespanSec / f.makespanSec - 1);
            sud += 100 * (k.setupTotalSec / Math.max(1, f.setupTotalSec) - 1);
            spread += k.cellUtilSpreadPct;
            late += k.lateCount;
            flate += f.lateCount;
            tard += k.totalTardinessSec / 60;
            ftard += f.totalTardinessSec / 60;
            if (k.lateCount > f.lateCount) worseLate++;
        }
        int n = scs.size();
        return String.format(Locale.ROOT, "| %s | %s | %s | %s | %s | %s/%d | %s/%d | %+.1f | %+.1f | %.1f | %d (%d) | %.0f (%.0f) | %d/%d |",
            id, ver, set,
            gn == 0 ? "-" : String.format(Locale.ROOT, "%.1f", gsum / gn), gn == 0 ? "-" : String.format(Locale.ROOT, "%.1f", worst),
            gn == 0 ? "-" : String.valueOf(ok3), gn, gn == 0 ? "-" : String.valueOf(ok4), gn,
            mkd / n, sud / n, spread / n, late, flate, tard, ftard, worseLate, n);
    }

    static final String SUMMARY_HEAD = "| 전략 | 버전 | 집합 | 1차 KPI 평균 | 최악 | 성공(v0.3 조건) | 성공(v0.4 조건) | 완료 Δ% 평균 | 셋업 Δ% 평균 | 가동률 격차(%p) 평균 | 지연 대수 합(FIFO) | 총 지연(분) 합(FIFO) | FIFO보다 지연 대수 많은 시나리오 |\n"
        + "|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|\n";

    static void detailRow(StringBuilder md, String sc, String ver, Kpi k, Kpi f, String id) {
        double g = Tune.gain(id, k, f);
        md.append(String.format(Locale.ROOT, "| %s | %s | %s | %.2f | %+.1f | %d (%d) | %.0f (%.0f) | %s (%s) | %+.1f | %.1f (%.1f) | %s | %s |\n",
            sc, setOf(sc), ver, k.makespanSec / 3600, 100 * (k.makespanSec / f.makespanSec - 1), k.lateCount, f.lateCount,
            k.totalTardinessSec / 60, f.totalTardinessSec / 60,
            Double.isNaN(k.minSlackSec) ? "-" : String.format(Locale.ROOT, "%.0f", k.minSlackSec / 60),
            Double.isNaN(f.minSlackSec) ? "-" : String.format(Locale.ROOT, "%.0f", f.minSlackSec / 60),
            100 * (k.setupTotalSec / Math.max(1, f.setupTotalSec) - 1), k.cellUtilSpreadPct, f.cellUtilSpreadPct,
            Double.isNaN(g) ? "-" : String.format(Locale.ROOT, "%+.1f", g), condV04(id, k, f) ? "충족" : "위반"));
    }

    static final String DETAIL_HEAD = "| 시나리오 | 집합 | 버전 | 완료(h) | 완료 Δ% | 지연 대수(FIFO) | 총 지연(분)(FIFO) | 최소 여유(분)(FIFO) | 셋업 Δ% | 가동률 격차(%p)(FIFO) | 1차 KPI 이득 | 조건(v0.4) |\n"
        + "|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|\n";

    static String fmt(double[] v) {
        StringBuilder b = new StringBuilder("(");
        for (int i = 0; i < v.length; i++) b.append(i == 0 ? "" : ", ").append(String.format(Locale.ROOT, "%.4f", v[i]));
        return b.append(")").toString();
    }

    /** 격자 탐색(탐색 집합) → 최선 조합, 단일 변경 분석, 검증 집합 적용. */
    static void search(StringBuilder md, StringBuilder csv) {
        String[] all = concat(SEARCH, VALID);
        Map<String, Kpi> fifo = runAll(StrategySpec.of("FIFO"), all);
        md.append("# v0.4 탐색 (자동 생성, TuneV04 --search)\n\n");
        md.append("- 조건: AGV 12대, 버퍼 3칸, map_hong_factoryrun, 40 cm/s, 작업시간 편차 0\n");
        md.append("- 탐색: ").append(String.join(", ", SEARCH)).append("\n");
        md.append("- 검증(탐색에 쓰지 않음): ").append(String.join(", ", VALID)).append("\n");
        md.append("- 미사용 g1~g8: 이 실행에서는 돌리지 않는다\n\n");
        StringBuilder sum = new StringBuilder("## 요약 (탐색 집합·검증 집합)\n\n").append(SUMMARY_HEAD);
        StringBuilder detail = new StringBuilder();
        for (String id : IDS) {
            Map<String, double[]> g = grid(id);
            Map<String, Double> bestParams = v03Params(id);
            double[] bestCost = null;
            List<String> top = new ArrayList<>();
            if (!g.isEmpty()) {
                List<Map<String, Double>> cs = Tune.combos(g);
                List<double[]> costs = cs.parallelStream().map(c -> cost(id, runAll(specOf(id, V04, paramsOf(id, c)), SEARCH), fifo, SEARCH)).collect(Collectors.toList());
                Integer[] order = rank(id, costs);
                bestParams = paramsOf(id, cs.get(order[0]));
                bestCost = costs.get(order[0]);
                for (int i = 0; i < Math.min(10, order.length); i++) top.add("| " + (i + 1) + " | `" + paramsOf(id, cs.get(order[i])) + "` | " + fmt(costs.get(order[i])) + " |");
                for (int i = 0; i < cs.size(); i++) csv.append(id).append(",\"").append(paramsOf(id, cs.get(i))).append("\",\"").append(Arrays.toString(costs.get(i))).append("\"\n");
            }
            Map<String, Kpi> k3 = runAll(v03(id), all);
            Map<String, Kpi> k4 = runAll(specOf(id, V04, bestParams), all);
            for (String set : new String[] {"탐색", "검증"}) {
                List<String> scs = new ArrayList<>();
                for (String sc : all) if (setOf(sc).equals(set)) scs.add(sc);
                sum.append(summary(id, "FIFO", set, fifo, fifo, scs)).append("\n");
                sum.append(summary(id, "v0.3", set, k3, fifo, scs)).append("\n");
                sum.append(summary(id, "v0.4 후보", set, k4, fifo, scs)).append("\n");
            }
            detail.append("### ").append(id).append("\n\n");
            detail.append("- v0.3: `").append(v03Params(id)).append("`\n- v0.4 후보: `").append(bestParams).append("`");
            if (bestCost != null) detail.append(" (탐색 비용 ").append(fmt(bestCost)).append(")");
            detail.append("\n\n");
            if (!top.isEmpty()) {
                detail.append("격자 상위 10개(비용 = 위반, 1차, 지연 대수 비율, 총 지연 비율, 보조 / 1차 허용폭 ").append(tol(id)).append(", 순위 규칙은 TuneV04.rank)\n\n| 순위 | 파라미터 | 비용 |\n|---:|---|---|\n");
                for (String t : top) detail.append(t).append("\n");
                detail.append("\n");
                // 단일 변경 분석: v0.3 탐색값에서 v0.4 파라미터 하나만 바꾼다(탐색 집합).
                detail.append("단일 변경(v0.3 탐색값 + 아래 하나만, 탐색 집합)\n\n").append(SUMMARY_HEAD);
                detail.append(summary(id, "v0.3", "탐색", k3, fifo, Arrays.asList(SEARCH))).append("\n");
                for (Map.Entry<String, double[]> e : g.entrySet()) {
                    for (double v : e.getValue()) {
                        Map<String, Double> one = new LinkedHashMap<>();
                        one.put(e.getKey(), v);
                        Map<String, Double> p = paramsOf(id, one);
                        if (p.equals(v03Params(id)) || (e.getKey().equals("guard") && v < 0)) continue;
                        Map<String, Kpi> kk = runAll(specOf(id, V04, p), SEARCH);
                        String label = e.getKey().equals("guard") ? "dueGuard 1, margin " + (int) v : e.getKey() + " " + (v == Math.rint(v) ? String.valueOf((long) v) : String.valueOf(v));
                        detail.append(summary(id, label, "탐색", kk, fifo, Arrays.asList(SEARCH))).append("\n");
                    }
                }
                detail.append("\n");
            }
            detail.append(DETAIL_HEAD);
            for (String sc : all) {
                detailRow(detail, sc, "v0.3", k3.get(sc), fifo.get(sc), id);
                detailRow(detail, sc, "v0.4 후보", k4.get(sc), fifo.get(sc), id);
            }
            detail.append("\n");
        }
        md.append(sum).append("\n## 전략별 상세\n\n").append(detail);
    }

    /** v0.4 기본값(ruleSetVersion 0.4, params 비움)과 v0.3·FIFO 비교. */
    static void eval(StringBuilder md, boolean fin) {
        String[] all = fin ? concat(SEARCH, VALID, FINAL) : concat(SEARCH, VALID);
        Map<String, Kpi> fifo = runAll(StrategySpec.of("FIFO"), all);
        md.append("# FIFO · v0.3 · v0.4 비교 (자동 생성, TuneV04 --eval").append(fin ? " --final" : "").append(")\n\n");
        md.append("- 조건: AGV 12대, 버퍼 3칸, map_hong_factoryrun, 40 cm/s, 작업시간 편차 0. 세 버전 모두 같은 주문·같은 설비\n");
        md.append("- v0.3: ruleSetVersion 0.3.0-draft + docs/10 탐색값 / v0.4: ruleSetVersion 0.4.0-draft, params 비움(v0.4 기본값)\n");
        md.append("- 탐색: ").append(String.join(", ", SEARCH)).append("\n- 검증: ").append(String.join(", ", VALID)).append("\n");
        md.append("- 미사용: ").append(fin ? String.join(", ", FINAL) + " (v0.4 규칙·기본값을 커밋한 뒤 처음 실행)" : "이 실행에서는 제외").append("\n");
        md.append("- 하드 제약(전 차량 완료, 셀·버퍼·AGV·공정순서 위반 없음)은 모든 실행에서 확인한다. 위반이면 실행이 중단된다.\n\n");
        StringBuilder sum = new StringBuilder("## 요약\n\n").append(SUMMARY_HEAD);
        StringBuilder detail = new StringBuilder("## 시나리오별\n\n");
        StringBuilder time = new StringBuilder("## 계산 시간 (1회 실행 평균, ms)\n\n| 전략 | v0.3 | v0.4 |\n|---|---:|---:|\n");
        String[] sets = fin ? new String[] {"탐색", "검증", "미사용"} : new String[] {"탐색", "검증"};
        for (String id : IDS) {
            Map<String, Kpi> k3 = runAll(v03(id), all);
            Map<String, Kpi> k4 = runAll(specOf(id, V04, new LinkedHashMap<>()), all);
            for (String set : sets) {
                List<String> scs = new ArrayList<>();
                for (String sc : all) if (setOf(sc).equals(set)) scs.add(sc);
                sum.append(summary(id, "FIFO", set, fifo, fifo, scs)).append("\n");
                sum.append(summary(id, "v0.3", set, k3, fifo, scs)).append("\n");
                sum.append(summary(id, "v0.4", set, k4, fifo, scs)).append("\n");
            }
            detail.append("### ").append(id).append("\n\n").append(DETAIL_HEAD);
            for (String sc : all) {
                detailRow(detail, sc, "v0.3", k3.get(sc), fifo.get(sc), id);
                detailRow(detail, sc, "v0.4", k4.get(sc), fifo.get(sc), id);
            }
            detail.append("\n");
            double t3 = 0, t4 = 0;
            for (String sc : all) { t3 += k3.get(sc).computeMillis; t4 += k4.get(sc).computeMillis; }
            time.append(String.format(Locale.ROOT, "| %s | %.1f | %.1f |\n", id, t3 / all.length, t4 / all.length));
        }
        md.append(sum).append("\n").append(detail).append(time);
    }

    public static void main(String[] args) throws IOException {
        String out = null, csvOut = null;
        boolean doSearch = false, doEval = false, fin = false;
        for (int k = 0; k < args.length; k++) {
            switch (args[k]) {
                case "--out": out = args[++k]; break;
                case "--csv": csvOut = args[++k]; break;
                case "--search": doSearch = true; break;
                case "--eval": doEval = true; break;
                case "--final": fin = true; break;
                default: throw new IllegalArgumentException("모르는 인자: " + args[k]);
            }
        }
        if (!doSearch && !doEval) throw new IllegalArgumentException("--search 또는 --eval");
        if (fin && doSearch) throw new IllegalArgumentException("--final은 --eval에서만 쓴다(미사용 시나리오로 탐색하지 않는다)");
        long t0 = System.nanoTime();
        StringBuilder md = new StringBuilder();
        StringBuilder csv = new StringBuilder("strategy,params,cost\n");
        if (doSearch) search(md, csv);
        if (doEval) eval(md, fin);
        md.append(String.format(Locale.ROOT, "\n전체 소요 %.1f초, 실행 %d회\n", (System.nanoTime() - t0) / 1e9, Tune.RUNS.get()));
        if (out != null) Files.write(Paths.get(out), md.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
        if (csvOut != null) Files.write(Paths.get(csvOut), csv.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
        new PrintStream(new java.io.FileOutputStream(java.io.FileDescriptor.out), true, "UTF-8").print(md);
    }
}
