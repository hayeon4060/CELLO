package cello.plan;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.Random;

/**
 * v0.7 후보(실험, 계획 생성 규칙): 병목 두 셀의 차량 순서를 조금씩 바꿔 PlanSim으로 끝까지 계산해 보고,
 * 기준 계획(v0.5)보다 지연 대수·총 지연이 늘지 않고 완료 대수가 같은 안에서 완료시간이 짧아지면 받아들인다.
 * 바꾸기: 한 셀 안 두 차 맞바꾸기, 한 셀 안 한 차 옮기기, 다른 셀로 한 차 옮기기. 끝부분(뒤 1/3)과 앞부분을 더 자주 고른다.
 * 평가 횟수(budget)로만 멈춘다(시계 사용 안 함 → 같은 입력이면 같은 결과). 난수 시드 고정.
 */
final class BnSearch {
    interface Eval {
        Kpi run(BottleneckPlan p);
    }

    static final class Result {
        BottleneckPlan plan;
        Kpi kpi;
        int evals;
        /** 평가 e번째 뒤의 최선 완료시간(e = 1..evals). */
        List<Double> trace = new ArrayList<>();
    }

    /** 담금질 온도 시작값(초). 0이면 개선·같음만 받는다. 시스템 속성 bnTemp(검증 전용 실험값). */
    static double temp0 = Double.parseDouble(System.getProperty("bnTemp", "0"));
    /** 미완료·지연 초과 벌점: 완료시간 + 지연 대수 초과 1대당 3600초 + 총지연 초과분 + 미완료 1대당 10^6초. */
    static double score(Kpi k, Kpi base) {
        return k.makespanSec + 3600.0 * Math.max(0, k.lateCount - base.lateCount) + Math.max(0, k.totalTardinessSec - base.totalTardinessSec)
            + 1e6 * Math.max(0, base.completed - k.completed);
    }

    /** 계획 예상(셋업·head 반영 병목 일정 + tail): {예상 완료, 예상 지연 대수, 예상 총 지연}. */
    static double[] estimate(List<List<BottleneckPlan.Job>> seq, double[][] setup) {
        double ms = 0, late = 0, tard = 0;
        for (List<BottleneckPlan.Job> l : seq) {
            double t = 0;
            int prev = -1;
            for (BottleneckPlan.Job x : l) {
                if (prev >= 0) t += setup[prev][x.model];
                t = Math.max(t, x.head);
                t += x.work;
                double f = t + x.tail;
                ms = Math.max(ms, f);
                if (x.due >= 0 && f > x.due) { late++; tard += f - x.due; }
                prev = x.model;
            }
        }
        return new double[] {ms, late, tard};
    }

    static List<List<BottleneckPlan.Job>> seqOf(BottleneckPlan p, List<BottleneckPlan.Job> jobs, int[] cells) {
        List<List<BottleneckPlan.Job>> seq = new ArrayList<>();
        for (int c = 0; c < 2; c++) {
            List<BottleneckPlan.Job> l = new ArrayList<>();
            for (BottleneckPlan.Job j : jobs) if ((int) p.cellOf[j.vehicle] == cells[c]) l.add(j);
            l.sort(Comparator.comparingDouble((BottleneckPlan.Job j) -> p.pos[j.vehicle]).thenComparingInt(j -> j.vehicle));
            seq.add(l);
        }
        return seq;
    }

    static boolean ok(Kpi a, Kpi base) {
        return a.completed == base.completed && a.lateCount <= base.lateCount && a.totalTardinessSec <= base.totalTardinessSec + 1e-9;
    }

    static Result run(BottleneckPlan start, Kpi startKpi, Kpi base, List<BottleneckPlan.Job> jobs, double[][] setup, int[] cells, int nVehicles,
                      int budget, long seed, Eval ev) {
        List<List<BottleneckPlan.Job>> seq = new ArrayList<>();
        for (int c = 0; c < 2; c++) {
            List<BottleneckPlan.Job> l = new ArrayList<>();
            for (BottleneckPlan.Job j : jobs) if ((int) start.cellOf[j.vehicle] == cells[c]) l.add(j);
            l.sort(Comparator.comparingDouble((BottleneckPlan.Job j) -> start.pos[j.vehicle]).thenComparingInt(j -> j.vehicle));
            seq.add(l);
        }
        Result r = new Result();
        r.plan = start;
        r.kpi = startKpi;
        Random rnd = new Random(seed);
        double[] key0 = {start.estTardiness, 0, start.partitionValue};
        Kpi curKpi = startKpi;
        double curScore = score(startKpi, base);
        for (int e = 0; e < budget; e++) {
            List<List<BottleneckPlan.Job>> cand = new ArrayList<>();
            for (List<BottleneckPlan.Job> l : seq) cand.add(new ArrayList<>(l));
            if (!mutate(cand, rnd)) {
                r.trace.add(r.kpi.makespanSec);
                continue;
            }
            BottleneckPlan p = BottleneckPlan.toPlan(cand, setup, cells, nVehicles, start.lowerBound, key0);
            Kpi k = ev.run(p);
            r.evals++;
            if (ok(k, base) && k.makespanSec < r.kpi.makespanSec - 1e-9) {
                r.plan = p;
                r.kpi = k;
            }
            double sc = score(k, base), sCur = curScore;
            boolean acc;
            if (temp0 <= 0) acc = ok(k, base) && (k.makespanSec < curKpi.makespanSec - 1e-9 || (k.makespanSec <= curKpi.makespanSec + 1e-9 && k.totalTardinessSec <= curKpi.totalTardinessSec + 1e-9));
            else {
                double T = temp0 * (1 - (double) e / budget);
                acc = sc <= sCur || (T > 0 && rnd.nextDouble() < Math.exp(-(sc - sCur) / T));
            }
            if (acc) {
                seq = cand;
                curKpi = k;
                curScore = sc;
            }
            r.trace.add(r.kpi.makespanSec);
        }
        return r;
    }

    /** 위치 고르기: 1/2 확률로 뒤 1/3, 1/6 확률로 앞 1/6, 나머지는 아무 곳. */
    private static int pickPos(int n, Random rnd) {
        if (n <= 1) return 0;
        double u = rnd.nextDouble();
        if (u < 0.5) return n - 1 - rnd.nextInt(Math.max(1, (n + 2) / 3));
        if (u < 0.67) return rnd.nextInt(Math.max(1, (n + 5) / 6));
        return rnd.nextInt(n);
    }

    private static boolean mutate(List<List<BottleneckPlan.Job>> s, Random rnd) {
        int m = rnd.nextInt(4);
        int c = rnd.nextInt(2);
        List<BottleneckPlan.Job> a = s.get(c), b = s.get(1 - c);
        if (m == 0) {
            if (a.size() < 2) return false;
            int i = pickPos(a.size(), rnd);
            int j = rnd.nextBoolean() ? Math.min(a.size() - 1, i + 1) : pickPos(a.size(), rnd);
            if (i == j) j = i > 0 ? i - 1 : i + 1;
            if (a.get(i).model == a.get(j).model && a.get(i).tail == a.get(j).tail && a.get(i).due == a.get(j).due) return false;
            BottleneckPlan.Job t = a.get(i);
            a.set(i, a.get(j));
            a.set(j, t);
            return true;
        }
        if (m == 1) {
            if (a.size() < 2) return false;
            int i = pickPos(a.size(), rnd);
            BottleneckPlan.Job x = a.remove(i);
            int j = pickPos(a.size() + 1, rnd);
            a.add(j, x);
            if (j == i) return false;
            return true;
        }
        if (m == 3) {
            // 끝 1/3에서 병목 뒤 남은 시간(tail)이 가장 긴 차를 앞 2/3의 아무 곳으로
            int n = a.size();
            if (n < 3) return false;
            int from = n - Math.max(1, n / 3), bi = from;
            for (int q = from; q < n; q++) if (a.get(q).tail > a.get(bi).tail) bi = q;
            BottleneckPlan.Job x = a.remove(bi);
            a.add(rnd.nextInt(from), x);
            return true;
        }
        if (a.size() < 2) return false;
        int i = pickPos(a.size(), rnd);
        BottleneckPlan.Job x = a.remove(i);
        // 다른 셀에서는 같은 차종 옆(없으면 끝)에 넣는다
        int j = -1;
        for (int k = b.size() - 1; k >= 0; k--) if (b.get(k).model == x.model) { j = k + 1; break; }
        if (j < 0 || rnd.nextInt(3) == 0) j = pickPos(b.size() + 1, rnd);
        b.add(j, x);
        return true;
    }

    /** 예상 점수: 예상 완료 + 예상 지연이 기준(L0 대, T0 초)을 넘는 만큼 벌점 + 작은 가중치의 (완료+tail) 합(같은 완료끼리 앞당김). */
    static double surScore(List<List<BottleneckPlan.Job>> seq, double[][] setup, double L0, double T0) {
        double ms = 0, late = 0, tard = 0, sum = 0;
        for (List<BottleneckPlan.Job> l : seq) {
            double t = 0;
            int prev = -1;
            for (BottleneckPlan.Job x : l) {
                if (prev >= 0) t += setup[prev][x.model];
                t = Math.max(t, x.head);
                t += x.work;
                double f = t + x.tail;
                ms = Math.max(ms, f);
                sum += f;
                if (x.due >= 0 && f > x.due) { late++; tard += f - x.due; }
                prev = x.model;
            }
        }
        return ms + 3600.0 * Math.max(0, late - L0) + Math.max(0, tard - T0) + 1e-4 * sum;
    }

    private static List<List<BottleneckPlan.Job>> copy(List<List<BottleneckPlan.Job>> s) {
        List<List<BottleneckPlan.Job>> c = new ArrayList<>();
        for (List<BottleneckPlan.Job> l : s) c.add(new ArrayList<>(l));
        return c;
    }

    /** 예상 점수로 내려가기(한 차 옮기기: 같은 셀·다른 셀 모든 자리, 두 차 맞바꾸기: 같은 셀). 처음 좋아지는 것을 받는다. */
    static double descend(List<List<BottleneckPlan.Job>> s, double[][] setup, double L0, double T0) {
        double cur = surScore(s, setup, L0, T0);
        boolean imp = true;
        int guard = 0;
        while (imp && guard++ < 200) {
            imp = false;
            for (int c = 0; c < 2 && !imp; c++) {
                List<BottleneckPlan.Job> a = s.get(c);
                for (int i = 0; i < a.size() && !imp; i++) {
                    for (int j = i + 1; j < a.size() && !imp; j++) {
                        BottleneckPlan.Job t = a.get(i); a.set(i, a.get(j)); a.set(j, t);
                        double v = surScore(s, setup, L0, T0);
                        if (v < cur - 1e-6) { cur = v; imp = true; } else { t = a.get(i); a.set(i, a.get(j)); a.set(j, t); }
                    }
                }
                for (int i = 0; i < a.size() && !imp; i++) {
                    BottleneckPlan.Job x = a.remove(i);
                    for (int d = 0; d < 2 && !imp; d++) {
                        List<BottleneckPlan.Job> b = s.get(d == 0 ? c : 1 - c);
                        if (d == 1 && a.isEmpty()) continue;
                        for (int j = 0; j <= b.size() && !imp; j++) {
                            if (d == 0 && j == i) continue;
                            b.add(j, x);
                            double v = surScore(s, setup, L0, T0);
                            if (v < cur - 1e-6) { cur = v; imp = true; } else b.remove(j);
                        }
                    }
                    if (!imp) a.add(i, x);
                }
            }
        }
        return cur;
    }

    /**
     * 예상 점수 반복 지역 탐색: 시작 순서마다 내려간 뒤, (무작위 옮기기 2~3번 → 내려가기)를 iters번. 서로 다른 순서 중 예상 점수가 낮은 m개를 돌려준다.
     */
    static List<List<List<BottleneckPlan.Job>>> surrogate(List<List<List<BottleneckPlan.Job>>> starts, double[][] setup, double L0, double T0, int iters, int m, long seed) {
        Random rnd = new Random(seed);
        java.util.TreeMap<Double, List<List<BottleneckPlan.Job>>> pool = new java.util.TreeMap<>();
        java.util.Set<String> seen = new java.util.HashSet<>();
        for (List<List<BottleneckPlan.Job>> st0 : starts) {
            List<List<BottleneckPlan.Job>> cur = copy(st0);
            double cv = descend(cur, setup, L0, T0);
            add(pool, seen, cur, cv, m);
            for (int it = 0; it < iters; it++) {
                List<List<BottleneckPlan.Job>> nx = copy(cur);
                int kicks = 2 + rnd.nextInt(2);
                for (int q = 0; q < kicks; q++) mutate(nx, rnd);
                double v = descend(nx, setup, L0, T0);
                add(pool, seen, nx, v, m);
                if (v <= cv) { cur = nx; cv = v; }
            }
        }
        return new ArrayList<>(pool.values());
    }

    private static void add(java.util.TreeMap<Double, List<List<BottleneckPlan.Job>>> pool, java.util.Set<String> seen, List<List<BottleneckPlan.Job>> s, double v, int m) {
        StringBuilder k = new StringBuilder();
        for (List<BottleneckPlan.Job> l : s) { for (BottleneckPlan.Job x : l) k.append(x.vehicle).append(','); k.append('|'); }
        if (!seen.add(k.toString())) return;
        double key = v;
        while (pool.containsKey(key)) key += 1e-9;
        pool.put(key, copy(s));
        while (pool.size() > m) pool.pollLastEntry();
    }
}
