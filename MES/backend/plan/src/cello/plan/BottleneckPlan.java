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
    /** v0.7 후보 이름(검증 도구 기록용, 규칙 동작 없음). */
    String tag = "";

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
        /** v0.6 실험: 병목 뒤 공정 {공정 번호, 들어가는 최소 이동, 작업, 셀 수}. */
        List<double[]> down;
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
        return make(jobs, setup, cells, nVehicles, margin, slack, top, blockOrder, pick, 0);
    }

    /** refine=1(v0.6 실험): 고른 순서에서 셀마다 첫 덩어리·마지막 덩어리 안 순서만 다시 정한다(refineEnds). */
    static BottleneckPlan make(List<Job> jobs, double[][] setup, int[] cells, int nVehicles, double margin, double slack, int top, int blockOrder, int pick, int refine) {
        Ranked rk = rank(jobs, setup, cells, margin, slack, top, blockOrder);
        if (rk == null || rk.list.isEmpty()) return null;
        if (pick >= rk.list.size()) return null;
        Object[] e = rk.list.get(pick);
        double[] bestKey = (double[]) e[0];
        @SuppressWarnings("unchecked") List<List<Job>> bestSeq = (List<List<Job>>) e[1];
        return toPlan(refined(bestSeq, setup, margin, refine), setup, cells, nVehicles, rk.lb, bestKey);
    }

    /**
     * v0.7 후보용: 병목 계획을 한 번 계산해 나눔 순위 0..k-1 각각의 계획(끝부분 재배치 없음, refineEnds) 목록을 돌려준다.
     * 순위마다 [재배치 없음, refineEnds] 각각과, inside면 그 둘에 insideVariants 3종(두 셀에 같은 변형)을 더한다. 첫 원소 = make 기본 계획(v0.5).
     * 같은 계획은 하나만 남긴다. 만들 수 없으면 빈 목록.
     */
    static List<BottleneckPlan> makeAll(List<Job> jobs, double[][] setup, int[] cells, int nVehicles, double margin, double slack, int top, int blockOrder, int k, boolean inside) {
        List<BottleneckPlan> out = new ArrayList<>();
        Ranked rk = rank(jobs, setup, cells, margin, slack, top, blockOrder);
        if (rk == null) return out;
        for (int i = 0; i < Math.min(k, rk.list.size()); i++) {
            double[] key = (double[]) rk.list.get(i)[0];
            @SuppressWarnings("unchecked") List<List<Job>> sq = (List<List<Job>>) rk.list.get(i)[1];
            List<List<List<Job>>> bases = List.of(sq, refined(sq, setup, margin, 1));
            for (int r = 0; r < 2; r++) {
                List<List<Job>> base = bases.get(r);
                BottleneckPlan p0 = toPlan(base, setup, cells, nVehicles, rk.lb, key);
                p0.tag = "k" + i + ".r" + r;
                out.add(p0);
                if (!inside) continue;
                List<List<List<Job>>> per = new ArrayList<>();
                for (List<Job> c : base) per.add(insideVariants(c));
                for (int v = 0; v < 3; v++) {
                    BottleneckPlan pv = toPlan(List.of(per.get(0).get(v), per.get(1).get(v)), setup, cells, nVehicles, rk.lb, key);
                    pv.tag = "k" + i + ".r" + r + ".v" + v;
                    out.add(pv);
                }
            }
        }
        // 같은 계획은 하나만(처음 것) 남긴다
        List<BottleneckPlan> uniq = new ArrayList<>();
        for (BottleneckPlan p : out) {
            boolean dup = false;
            for (BottleneckPlan q : uniq) if (Arrays.equals(p.cellOf, q.cellOf) && Arrays.equals(p.pos, q.pos)) { dup = true; break; }
            if (!dup) uniq.add(p);
        }
        return uniq;
    }

    private static final class Ranked {
        double lb;
        /** {key = {예상 지연 합, 예상 완료, 분할 하한 값}, 셀별 순서}, key 순(같으면 나열 순). */
        List<Object[]> list;
    }

    private static List<List<Job>> refined(List<List<Job>> seq, double[][] setup, double margin, int refine) {
        if (refine == 1) {
            List<List<Job>> rs = new ArrayList<>();
            for (List<Job> sq : seq) rs.add(refineEnds(sq, setup, margin));
            return rs;
        }
        if (refine == 2) return refineJoint(seq, setup, margin);
        return seq;
    }

    static BottleneckPlan toPlan(List<List<Job>> bestSeq, double[][] setup, int[] cells, int nVehicles, double lb, double[] bestKey) {
        BottleneckPlan plan = new BottleneckPlan(nVehicles);
        plan.lowerBound = lb;
        plan.partitionValue = bestKey[2];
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

    private static Ranked rank(List<Job> jobs, double[][] setup, int[] cells, double margin, double slack, int top, int blockOrder) {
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

        List<Object[]> ranked = new ArrayList<>();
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
            ranked.add(new Object[] {key, seqs});
        }
        // 안정 정렬: key가 같으면 나열 순(이전 make의 "처음 나온 최소"와 같다)
        ranked.sort((x, y) -> less((double[]) x[0], (double[]) y[0]) ? -1 : less((double[]) y[0], (double[]) x[0]) ? 1 : 0);
        Ranked rk = new Ranked();
        rk.lb = lb;
        rk.list = ranked;
        return rk;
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

    /** 셀 하나의 예상 {지연 합, 예상 완료 max(병목 끝 + tail)}. 계획 시각 계산(make 끝부분)과 같은 식. */
    static double[] estimate(List<Job> seq, double[][] setup, double margin) {
        double t = Double.MAX_VALUE, tard = 0, cmax = 0;
        for (Job x : seq) {
            if (x.model != seq.get(0).model) break;
            t = Math.min(t, x.head);
        }
        int prev = -1;
        for (Job x : seq) {
            if (prev >= 0) t += setup[prev][x.model];
            t = Math.max(t, x.head) + x.work;
            tard += Math.max(0, t + x.tail + margin - x.due);
            cmax = Math.max(cmax, t + x.tail);
            prev = x.model;
        }
        return new double[] {tard, cmax};
    }

    /**
     * v0.6 실험: 병목 끝부분 직접 최적화. 차종 덩어리 순서는 그대로 두고(셋업 불변)
     *  - 마지막 덩어리: 꼬리(tail) 긴 차 먼저(Jackson 규칙: 한 기계에서 max(끝 + tail)를 최소로 하는 순서)
     *  - 첫 덩어리: head 짧은 차를 맨 앞
     * 예상 지연 합이 늘지 않고 예상 완료가 줄 때만 바꾼다. 같은 차종 안 순서만 바꾸므로 셋업 시간은 같다.
     */
    static List<Job> refineEnds(List<Job> seq, double[][] setup, double margin) {
        if (seq.size() < 2) return seq;
        // 1) 덩어리 하나를 맨 끝으로 옮겨 보기(마지막 차종 선택). 예상 지연이 늘지 않고 예상 완료가 줄면 채택
        List<List<Job>> blocks = new ArrayList<>();
        for (Job x : seq) {
            if (blocks.isEmpty() || blocks.get(blocks.size() - 1).get(0).model != x.model) blocks.add(new ArrayList<>());
            blocks.get(blocks.size() - 1).add(x);
        }
        List<Job> cur = seq;
        double[] ck = estimate(seq, setup, margin);
        for (int b = 0; b + 1 < blocks.size(); b++) {
            List<List<Job>> bs = new ArrayList<>(blocks);
            List<Job> mv = bs.remove(b);
            bs.add(mv);
            List<Job> c = new ArrayList<>();
            for (List<Job> x : bs) c.addAll(x);
            c = refineInside(c, setup, margin);
            double[] k = estimate(c, setup, margin);
            if (k[0] <= ck[0] + 1e-9 && k[1] < ck[1] - 1e-9) { cur = c; ck = k; }
        }
        List<Job> inside = refineInside(seq, setup, margin);
        double[] ik = estimate(inside, setup, margin);
        if (ik[0] <= ck[0] + 1e-9 && ik[1] < ck[1] - 1e-9) { cur = inside; ck = ik; }
        return cur;
    }

    /**
     * v0.6 실험(refine=2): 두 셀을 함께 보는 예상. 셀마다 병목 끝 시각을 계산한 뒤, 병목 뒤 공정을 병목 끝 순서대로
     * 공정별 셀 수만큼의 병렬 기계에 바로 넣는 목록 일정으로 흘려 본다(셋업·블로킹·AGV·셀 자격은 뺌). {지연 합, 예상 완료}.
     */
    static double[] jointEstimate(List<List<Job>> seqs, double[][] setup, double margin) {
        List<double[]> ends = new ArrayList<>(); // {병목 끝, job 번호}
        List<Job> all = new ArrayList<>();
        for (List<Job> seq : seqs) {
            if (seq.isEmpty()) continue;
            double t = Double.MAX_VALUE;
            for (Job x : seq) {
                if (x.model != seq.get(0).model) break;
                t = Math.min(t, x.head);
            }
            int prev = -1;
            for (Job x : seq) {
                if (prev >= 0) t += setup[prev][x.model];
                t = Math.max(t, x.head) + x.work;
                ends.add(new double[] {t, all.size()});
                all.add(x);
                prev = x.model;
            }
        }
        ends.sort((a, b) -> Double.compare(a[0], b[0]));
        java.util.Map<Integer, double[]> free = new java.util.HashMap<>();
        double tard = 0, cmax = 0;
        for (double[] e : ends) {
            Job x = all.get((int) e[1]);
            double t = e[0];
            if (x.down == null) { t += x.tail; } else {
                for (double[] d : x.down) {
                    int st = (int) d[0], cap = Math.max(1, (int) d[3]);
                    double[] f = free.computeIfAbsent(st, k -> new double[cap]);
                    int bi = 0;
                    for (int i = 1; i < f.length; i++) if (f[i] < f[bi]) bi = i;
                    t = Math.max(t + d[1], f[bi]) + d[2];
                    f[bi] = t;
                }
            }
            tard += Math.max(0, t + margin - x.due);
            cmax = Math.max(cmax, t);
        }
        return new double[] {tard, cmax};
    }

    /** refine=2: 셀마다 refineEnds와 같은 후보(마지막 덩어리 바꾸기, 덩어리 안 순서, 첫 차)를 jointEstimate로 평가해 좋아질 때만 채택. 두 바퀴. */
    static List<List<Job>> refineJoint(List<List<Job>> seqs, double[][] setup, double margin) {
        List<List<Job>> cur = new ArrayList<>(seqs);
        double[] ck = jointEstimate(cur, setup, margin);
        for (int round = 0; round < 2; round++) {
            for (int cell = 0; cell < cur.size(); cell++) {
                List<Job> seq = cur.get(cell);
                if (seq.size() < 2) continue;
                List<List<Job>> blocks = new ArrayList<>();
                for (Job x : seq) {
                    if (blocks.isEmpty() || blocks.get(blocks.size() - 1).get(0).model != x.model) blocks.add(new ArrayList<>());
                    blocks.get(blocks.size() - 1).add(x);
                }
                List<List<Job>> cands = new ArrayList<>();
                for (int b = 0; b + 1 < blocks.size(); b++) {
                    List<List<Job>> bs = new ArrayList<>(blocks);
                    bs.add(bs.remove(b));
                    List<Job> c = new ArrayList<>();
                    for (List<Job> x : bs) c.addAll(x);
                    cands.add(c);
                    cands.addAll(insideVariants(c));
                }
                cands.addAll(insideVariants(seq));
                for (List<Job> c : cands) {
                    List<List<Job>> t = new ArrayList<>(cur);
                    t.set(cell, c);
                    double[] k = jointEstimate(t, setup, margin);
                    if (k[0] <= ck[0] + 1e-9 && k[1] < ck[1] - 1e-9) { cur = t; ck = k; }
                }
            }
        }
        return cur;
    }

    /** 마지막 덩어리 안 꼬리 긴 차 먼저 / 첫 덩어리 head 최소 차 맨 앞 / 둘 다. */
    static List<List<Job>> insideVariants(List<Job> seq) {
        List<List<Job>> out = new ArrayList<>();
        int n = seq.size();
        int lastStart = n - 1;
        while (lastStart > 0 && seq.get(lastStart - 1).model == seq.get(n - 1).model) lastStart--;
        int firstEnd = 1;
        while (firstEnd < n && seq.get(firstEnd).model == seq.get(0).model) firstEnd++;
        for (int variant = 0; variant < 3; variant++) {
            List<Job> c = new ArrayList<>(seq);
            if (variant != 1) {
                List<Job> tp = new ArrayList<>(c.subList(lastStart, n));
                tp.sort((a, b) -> a.tail != b.tail ? Double.compare(b.tail, a.tail) : a.due != b.due ? Double.compare(a.due, b.due) : Integer.compare(a.vehicle, b.vehicle));
                for (int i = 0; i < tp.size(); i++) c.set(lastStart + i, tp.get(i));
            }
            if (variant != 0 && firstEnd <= lastStart) {
                int bi = 0;
                for (int i = 1; i < firstEnd; i++) if (c.get(i).head < c.get(bi).head) bi = i;
                c.add(0, c.remove(bi));
            }
            out.add(c);
        }
        return out;
    }

    /** 첫·마지막 덩어리 안 순서만 바꾸기(셋업 불변). */
    static List<Job> refineInside(List<Job> seq, double[][] setup, double margin) {
        if (seq.size() < 2) return seq;
        double[] base = estimate(seq, setup, margin);
        List<Job> best = seq;
        double[] bk = base;
        int n = seq.size();
        int lastStart = n - 1;
        while (lastStart > 0 && seq.get(lastStart - 1).model == seq.get(n - 1).model) lastStart--;
        int firstEnd = 1;
        while (firstEnd < n && seq.get(firstEnd).model == seq.get(0).model) firstEnd++;
        for (int variant = 0; variant < 3; variant++) {
            List<Job> c = new ArrayList<>(seq);
            if (variant == 0 || variant == 2) {
                List<Job> tailPart = new ArrayList<>(c.subList(lastStart, n));
                tailPart.sort((a, b) -> a.tail != b.tail ? Double.compare(b.tail, a.tail) : a.due != b.due ? Double.compare(a.due, b.due) : Integer.compare(a.vehicle, b.vehicle));
                for (int i = 0; i < tailPart.size(); i++) c.set(lastStart + i, tailPart.get(i));
            }
            if ((variant == 1 || variant == 2) && firstEnd <= lastStart) {
                int bi = 0;
                for (int i = 1; i < firstEnd; i++) if (c.get(i).head < c.get(bi).head) bi = i;
                Job x = c.remove(bi);
                c.add(0, x);
            }
            double[] k = estimate(c, setup, margin);
            if (k[0] <= bk[0] + 1e-9 && k[1] < bk[1] - 1e-9) {
                best = c;
                bk = k;
            }
        }
        return best;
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
