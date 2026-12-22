package cello.plan;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * v0.5 MAKESPAN bnPlan: 병목 공정(셀 2개)의 차량 나눔·순서를 미리 정한다. opt/bounds.py plan_bottleneck_due와 같은 계산이다.
 *
 * 1) 분할 하한(partition LB): 차종마다 "셀1만 / 셀2만 / 둘 다"를 나열하고, 셀마다
 *    min head + Σ작업 + 최소 셋업 경로(첫 차종 a … 끝 차종 b) + min tail의 최댓값을 최소로 하는 나눔. 이 값은 완료시간의 유효한 하한이다.
 * 2) 하한의 (1 + slack) 이하인 나눔 중 값이 작은 top개를 보며, 셀마다 차종 덩어리 순서를 (예상 지연 합 → 예상 완료 → 병목 끝 → 셋업) 최소로 고른다
 *    (부분집합 DP). 덩어리 안은 납기 순. 차량 예상 완료 = 병목 끝 + 최소 tail, 지연 판정에는 margin을 더한다.
 *    나눔은 (예상 지연 합 → 두 셀 중 큰 예상 완료 → 분할 하한 값) 최소를 쓴다.
 * 3) 결과: 차량마다 병목 셀과 예상 병목 시작 시각(투입·셀 수락 순위로 쓴다).
 * 계획은 휴리스틱이다(최적 보장 없음). 셀 2개가 아니거나 두 셀의 셋업 표가 다르면 null(기존 규칙으로 돌아간다).
 */
final class BottleneckPlan {
    final int[] cellOf;
    final double[] pos;
    /** 계획에 쓴 나눔의 분할 하한 값, 예상 지연 합, 분할 하한(전체 최소). */
    double partitionValue;
    double estTardiness;
    double lowerBound;

    private BottleneckPlan(int n) {
        cellOf = new int[n];
        pos = new double[n];
        Arrays.fill(cellOf, -1);
        Arrays.fill(pos, 1e12);
    }

    static final class Job {
        int vehicle;
        int model;
        double head, work, tail, due;
    }

    private static final double INF = Double.MAX_VALUE / 4;

    /**
     * jobs: 병목 공정을 지나는 차량. setup[a][b]: 차종 a → b 셋업(두 셀 공통). cells: 병목 셀 번호 2개.
     * nVehicles: 전체 차량 수(결과 배열 크기).
     */
    static BottleneckPlan make(List<Job> jobs, double[][] setup, int[] cells, int nVehicles, double margin, double slack, int top) {
        return make(jobs, setup, cells, nVehicles, margin, slack, top, 0, 0);
    }

    /**
     * v0.6 실험: blockOrder=1이면 덩어리 안 순서를 꼬리(tail) 긴 차 먼저(같으면 납기 순)로 둔다(한 셀에서 max(끝+tail)를 줄이는 Jackson 규칙).
     * pick=k이면 나눔 선택 기준으로 k번째(0부터) 나눔을 쓴다. 둘 다 0이면 v0.5와 같다.
     */
    static BottleneckPlan make(List<Job> jobs, double[][] setup, int[] cells, int nVehicles, double margin, double slack, int top, int blockOrder, int pick) {
        if (cells.length != 2 || jobs.isEmpty()) return null;
        // 차종별 묶음(납기 → 차량 번호 순)
        Map<Integer, List<Job>> grp = new HashMap<>();
        for (Job j : jobs) grp.computeIfAbsent(j.model, x -> new ArrayList<>()).add(j);
        int[] G = grp.keySet().stream().mapToInt(Integer::intValue).sorted().toArray();
        int g = G.length;
        if (g > 12) return null;
        List<List<Job>> groups = new ArrayList<>();
        double[] hmin = new double[g], tmin = new double[g], sumW = new double[g];
        int[] cnt = new int[g];
        for (int i = 0; i < g; i++) {
            List<Job> xs = grp.get(G[i]);
            xs.sort((a, b) -> a.due != b.due ? Double.compare(a.due, b.due) : Integer.compare(a.vehicle, b.vehicle));
            groups.add(xs);
            hmin[i] = xs.stream().mapToDouble(x -> x.head).min().getAsDouble();
            tmin[i] = xs.stream().mapToDouble(x -> x.tail).min().getAsDouble();
            sumW[i] = xs.stream().mapToDouble(x -> x.work).sum();
            cnt[i] = xs.size();
        }
        double[][] S = new double[g][g];
        for (int a = 0; a < g; a++) for (int b = 0; b < g; b++) S[a][b] = setup[G[a]][G[b]];
        double[][] Sc = closure(S);
        double W = Arrays.stream(sumW).sum();
        double[] fixedCache = new double[1 << g];
        Arrays.fill(fixedCache, -1);

        // 1) 분할 하한: 셀1 작업 합의 가능한 값(부분합, 상위 집합 근사)
        long unit = 0;
        for (List<Job> xs : groups) for (Job x : xs) unit = gcd(unit, Math.round(x.work));
        if (unit <= 0) unit = 1;
        int Wu = (int) (Math.round(W) / unit);
        boolean[][] subs = new boolean[g][];
        for (int i = 0; i < g; i++) {
            boolean[] r = new boolean[Wu + 1];
            r[0] = true;
            for (Job x : groups.get(i)) {
                int p = (int) (Math.round(x.work) / unit);
                for (int w = Wu - p; w >= 0; w--) if (r[w]) r[w + p] = true;
            }
            subs[i] = r;
        }
        int nStates = (int) Math.pow(3, g);
        double lb = INF;
        double[] f1s = new double[nStates], f2s = new double[nStates];
        int[] st = new int[g];
        for (int code = 0; code < nStates; code++) {
            decode(code, st);
            f1s[code] = f2s[code] = INF;
            int m1 = 0, m2 = 0;
            boolean ok = true;
            for (int i = 0; i < g; i++) {
                if (st[i] == 2 && cnt[i] < 2) ok = false;
                if (st[i] == 0 || st[i] == 2) m1 |= 1 << i;
                if (st[i] == 1 || st[i] == 2) m2 |= 1 << i;
            }
            if (!ok || m1 == 0 || m2 == 0) continue;
            double f1 = fixed(m1, Sc, hmin, tmin, cnt, fixedCache), f2 = fixed(m2, Sc, hmin, tmin, cnt, fixedCache);
            f1s[code] = f1;
            f2s[code] = f2;
            if (Math.max(f1, f2) >= lb) continue;
            boolean[] reach = new boolean[Wu + 1];
            reach[0] = true;
            for (int i = 0; i < g; i++) {
                if (st[i] == 0) reach = shift(reach, (int) (Math.round(sumW[i]) / unit));
                else if (st[i] == 2) reach = convolve(reach, subs[i]);
            }
            for (int w1 = 0; w1 <= Wu; w1++) {
                if (reach[w1]) lb = Math.min(lb, Math.max(f1 + w1 * unit, f2 + W - w1 * unit));
            }
        }
        if (lb >= INF) return null;

        // 2) 하한 근처 나눔 후보(값 순)
        List<double[]> cands = new ArrayList<>(); // {값, 상태 코드, 나눔 번호}
        List<int[]> splits = new ArrayList<>();
        double[] fx = new double[2];
        for (int code = 0; code < nStates; code++) {
            if (f1s[code] >= INF) continue;
            decode(code, st);
            if (Math.max(f1s[code], f2s[code]) + W / 2 > lb * (1 + slack)) continue;
            // 나뉘는 차종마다 셀1 대수 1..cnt-1의 곱(앞 차종이 가장 느리게 바뀜)에서 앞의 2000개만(opt/bounds.py와 같은 순서)
            List<int[]> opts = new ArrayList<>();
            List<Integer> sp = new ArrayList<>();
            for (int i = 0; i < g; i++) if (st[i] == 2) sp.add(i);
            int[] odo = new int[g];
            for (int i : sp) odo[i] = 1;
            while (opts.size() < 2000) {
                opts.add(odo.clone());
                int q = sp.size() - 1;
                while (q >= 0) {
                    int i = sp.get(q);
                    if (++odo[i] < cnt[i]) break;
                    odo[i] = 1;
                    q--;
                }
                if (q < 0) break;
            }
            for (int oi = 0; oi < Math.min(2000, opts.size()); oi++) {
                int[] r = opts.get(oi);
                double w1 = 0;
                for (int i = 0; i < g; i++) {
                    if (st[i] == 0) w1 += sumW[i];
                    else if (st[i] == 2) for (int q = 0; q < r[i]; q++) w1 += groups.get(i).get(q).work;
                }
                double val = Math.max(f1s[code] + w1, f2s[code] + W - w1);
                if (val <= lb * (1 + slack)) {
                    splits.add(r);
                    cands.add(new double[] {val, code, splits.size() - 1});
                }
            }
        }
        cands.sort((a, b) -> a[0] != b[0] ? Double.compare(a[0], b[0]) : Double.compare(a[1], b[1]) != 0 ? Double.compare(a[1], b[1]) : Double.compare(a[2], b[2]));

        double[] bestKey = null;
        List<Object[]> ranked = new ArrayList<>();
        List<List<Job>> bestSeq = null;
        double bestVal = 0;
        for (int ci = 0; ci < Math.min(top, cands.size()); ci++) {
            double[] c = cands.get(ci);
            decode((int) c[1], st);
            int[] r = splits.get((int) c[2]);
            List<List<Job>> seqs = new ArrayList<>();
            double tard = 0, est = 0;
            for (int cell = 0; cell < 2; cell++) {
                List<Integer> bm = new ArrayList<>();
                List<List<Job>> blocks = new ArrayList<>();
                for (int i = 0; i < g; i++) {
                    List<Job> xs = groups.get(i);
                    List<Job> mine;
                    if (st[i] == 2) mine = cell == 0 ? xs.subList(0, r[i]) : xs.subList(r[i], xs.size());
                    else if (st[i] == cell) mine = xs;
                    else continue;
                    if (blockOrder == 1) {
                        mine = new ArrayList<>(mine);
                        mine.sort((a, b) -> a.tail != b.tail ? Double.compare(b.tail, a.tail) : a.due != b.due ? Double.compare(a.due, b.due) : Integer.compare(a.vehicle, b.vehicle));
                    }
                    bm.add(i);
                    blocks.add(mine);
                }
                Object[] best = orderCell(bm, blocks, S, margin);
                tard += (double) best[0];
                est = Math.max(est, (double) best[2]);
                seqs.add(flatten(bm, blocks, (int[]) best[1]));
            }
            // 나눔 선택: 예상 지연 합 → 예상 완료 → 분할 하한 값
            double[] key = {tard, est, c[0]};
            if (pick > 0) ranked.add(new Object[] {key, seqs});
            if (bestKey == null || less(key, bestKey)) {
                bestKey = key;
                bestSeq = seqs;
                bestVal = c[0];
            }
        }
        if (pick > 0) {
            ranked.sort((x, y) -> less((double[]) x[0], (double[]) y[0]) ? -1 : less((double[]) y[0], (double[]) x[0]) ? 1 : 0);
            if (pick >= ranked.size()) return null;
            bestKey = (double[]) ranked.get(pick)[0];
            @SuppressWarnings("unchecked") List<List<Job>> sq = (List<List<Job>>) ranked.get(pick)[1];
            bestSeq = sq;
            bestVal = bestKey[2];
        }
        if (bestSeq == null) return null;
        BottleneckPlan plan = new BottleneckPlan(nVehicles);
        plan.lowerBound = lb;
        plan.partitionValue = bestVal;
        plan.estTardiness = bestKey[0];
        for (int cell = 0; cell < 2; cell++) {
            List<Job> seqc = bestSeq.get(cell);
            double t = Double.MAX_VALUE;
            for (Job x : seqc) {
                if (x.model != seqc.get(0).model) break;
                t = Math.min(t, x.head);
            }
            int prev = -1;
            for (Job x : seqc) {
                if (prev >= 0) t += setup[prev][x.model];
                t = Math.max(t, x.head);
                plan.cellOf[x.vehicle] = cells[cell];
                plan.pos[x.vehicle] = t;
                t += x.work;
                prev = x.model;
            }
        }
        return plan;
    }

    /**
     * 셀 하나의 덩어리 순서: 부분집합 DP. 라벨 {예상 지연 합, 예상 완료(병목 끝 + tail의 최댓값), 병목 끝 시각, 셋업}을 사전식으로 비교한다.
     * 돌려줌 {지연 합, 순서(덩어리 위치), 예상 완료}.
     */
    private static Object[] orderCell(List<Integer> bm, List<List<Job>> blocks, double[][] S, double margin) {
        int n = bm.size();
        double[][][] lab = new double[1 << n][n][];
        int[][][] seq = new int[1 << n][n][];
        for (int i = 0; i < n; i++) {
            double t = Double.MAX_VALUE, tard = 0, cmax = 0;
            for (Job x : blocks.get(i)) t = Math.min(t, x.head);
            for (Job x : blocks.get(i)) {
                t = Math.max(t, x.head) + x.work;
                tard += Math.max(0, t + x.tail + margin - x.due);
                cmax = Math.max(cmax, t + x.tail);
            }
            lab[1 << i][i] = new double[] {tard, cmax, t, 0};
            seq[1 << i][i] = new int[] {i};
        }
        for (int mask = 1; mask < (1 << n); mask++) {
            for (int i = 0; i < n; i++) {
                double[] l = lab[mask][i];
                if (l == null) continue;
                for (int j = 0; j < n; j++) {
                    if ((mask >> j & 1) != 0) continue;
                    double sj = S[bm.get(i)][bm.get(j)];
                    double t = l[2] + sj, tard = l[0], cmax = l[1], su = l[3] + sj;
                    for (Job x : blocks.get(j)) {
                        t = Math.max(t, x.head) + x.work;
                        tard += Math.max(0, t + x.tail + margin - x.due);
                        cmax = Math.max(cmax, t + x.tail);
                    }
                    int nm = mask | 1 << j;
                    double[] cur = lab[nm][j];
                    double[] nl = {tard, cmax, t, su};
                    if (cur == null || less(nl, cur)) {
                        lab[nm][j] = nl;
                        int[] s = Arrays.copyOf(seq[mask][i], seq[mask][i].length + 1);
                        s[s.length - 1] = j;
                        seq[nm][j] = s;
                    }
                }
            }
        }
        int full = (1 << n) - 1;
        int bi = -1;
        for (int i = 0; i < n; i++) {
            double[] l = lab[full][i];
            if (l == null) continue;
            if (bi < 0) { bi = i; continue; }
            if (less(l, lab[full][bi])) bi = i;
        }
        return new Object[] {lab[full][bi][0], seq[full][bi], lab[full][bi][1]};
    }

    private static boolean less(double[] a, double[] b) {
        for (int i = 0; i < a.length; i++) if (a[i] != b[i]) return a[i] < b[i];
        return false;
    }

    private static List<Job> flatten(List<Integer> bm, List<List<Job>> blocks, int[] order) {
        List<Job> out = new ArrayList<>();
        for (int i : order) out.addAll(blocks.get(i));
        return out;
    }

    /** 차종 집합 mask를 한 셀이 맡을 때 작업 외 최소 시간(bounds.py _fixed). */
    private static double fixed(int mask, double[][] S, double[] hmin, double[] tmin, int[] cnt, double[] cache) {
        if (cache[mask] >= 0) return cache[mask];
        List<Integer> ps = new ArrayList<>();
        for (int i = 0; i < hmin.length; i++) if ((mask >> i & 1) != 0) ps.add(i);
        int n = ps.size();
        double best = INF;
        if (n == 1) {
            best = hmin[ps.get(0)] + tmin[ps.get(0)];
        } else {
            for (int ai = 0; ai < n; ai++) {
                double[][] dp = new double[1 << n][n];
                for (double[] row : dp) Arrays.fill(row, INF);
                dp[1 << ai][ai] = 0;
                for (int m = 0; m < (1 << n); m++) {
                    if ((m >> ai & 1) == 0) continue;
                    for (int i = 0; i < n; i++) {
                        if (dp[m][i] >= INF) continue;
                        for (int j = 0; j < n; j++) {
                            if ((m >> j & 1) != 0) continue;
                            double v = dp[m][i] + S[ps.get(i)][ps.get(j)];
                            if (v < dp[m | 1 << j][j]) dp[m | 1 << j][j] = v;
                        }
                    }
                }
                double[] full = dp[(1 << n) - 1];
                for (int bi = 0; bi < n; bi++) {
                    if (bi != ai && full[bi] < INF) best = Math.min(best, hmin[ps.get(ai)] + full[bi] + tmin[ps.get(bi)]);
                }
                if (cnt[ps.get(ai)] >= 2) {
                    double cyc = INF;
                    for (int j = 0; j < n; j++) if (j != ai) cyc = Math.min(cyc, full[j] + S[ps.get(j)][ps.get(ai)]);
                    best = Math.min(best, hmin[ps.get(ai)] + cyc + tmin[ps.get(ai)]);
                }
            }
        }
        cache[mask] = best;
        return best;
    }

    private static double[][] closure(double[][] S) {
        int n = S.length;
        double[][] D = new double[n][];
        for (int i = 0; i < n; i++) D[i] = S[i].clone();
        for (int k = 0; k < n; k++) for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
            if (D[i][k] + D[k][j] < D[i][j]) D[i][j] = D[i][k] + D[k][j];
        }
        return D;
    }

    /** 첫 차종이 가장 높은 자리(파이썬 itertools.product와 같은 나열 순서). */
    private static void decode(int code, int[] st) {
        for (int i = st.length - 1; i >= 0; i--) {
            st[i] = code % 3;
            code /= 3;
        }
    }

    private static boolean[] shift(boolean[] r, int by) {
        boolean[] out = new boolean[r.length];
        for (int w = 0; w + by < r.length; w++) if (r[w]) out[w + by] = true;
        return out;
    }

    private static boolean[] convolve(boolean[] a, boolean[] b) {
        boolean[] out = new boolean[a.length];
        for (int i = 0; i < a.length; i++) {
            if (!a[i]) continue;
            for (int j = 0; i + j < a.length; j++) if (b[j]) out[i + j] = true;
        }
        return out;
    }

    private static long gcd(long a, long b) {
        while (b != 0) {
            long t = a % b;
            a = b;
            b = t;
        }
        return Math.abs(a);
    }
}
