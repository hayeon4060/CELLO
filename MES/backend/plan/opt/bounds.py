"""조합적 하한(빠름, 증명 가능). 모든 값은 PlanSim 규칙(=cello_cp 모델)의 완화다.

완료시간(makespan) 하한:
  LB_stage(t): 종류 t의 셀 m개. 각 차량의 t 공정 앞 최소 소요(head), 뒤 최소 소요(tail)를 쓰는 병렬기계 하한
      = ( 가장 작은 head m개의 합 + Σ 작업 + 셋업 하한 + 가장 작은 tail m개의 합 ) / m
  LB_job: 어떤 차량이든 혼자 걸리는 최소 시간(작업 합 + 최소 이동)
  LB_agv: AGV 대수 A. 차량마다 AGV를 [투입, 복귀) 동안 쓰고 그 최소 길이 o_v. 완료 뒤 복귀 r_v도 AGV를 쓴다.
      Σ o_v <= A·(Cmax + r_max) 이므로 Cmax >= Σ o_v / A − r_max
  LB_partition(t): 셀 2개인 종류에서 차량을 두 셀로 나누는 모든 방법의 max(셀 하한) 최솟값(partition_lb)
셋업 하한(종류 t): 차종 K개, 셀 m개면 셀마다 첫 차는 셋업 0이므로 전환은 최소 K − m번. 각 전환은 해당 종류의 0 아닌 최소 셋업 이상.
"""
import json
import math
import sys

sys.path.insert(0, __file__.rsplit("/", 1)[0])
from cello_cp import load, mv  # noqa: E402


def cells_of(d, t):
    return [i for i, c in enumerate(d["cells"]) if c["type"] == t]


def min_move_into(d, t, prev_t):
    a = cells_of(d, t)
    b = [-1] if prev_t is None else cells_of(d, prev_t)
    return min(mv(d, p, c) for p in b for c in a if mv(d, p, c) >= 0)


def head_tail(d, k):
    v = d["vehicles"][k]
    f = v["flow"]
    L = len(f)
    inm = [min_move_into(d, f[s], None if s == 0 else f[s - 1]) for s in range(L)]
    ret = min(mv(d, c, -1) for c in cells_of(d, f[-1]))
    head = [sum(inm[: s + 1]) + sum(v["work"][:s]) for s in range(L)]
    tail = [sum(v["work"][s + 1:]) + sum(inm[s + 1:]) for s in range(L)]
    return head, tail, ret


def setup_lb(d, t):
    cs = cells_of(d, t)
    models = sorted({v["model"] for v in d["vehicles"] if t in v["flow"]})
    nz = [x for c in cs for r in d["cells"][c]["setup"] for x in r if x > 0]
    if not nz:
        return 0
    return max(0, len(models) - len(cs)) * min(nz)


def makespan_lb(d):
    V = d["vehicles"]
    types = sorted({t for v in V for t in v["flow"]})
    ht = [head_tail(d, k) for k in range(len(V))]
    out = {}
    for t in types:
        m = len(cells_of(d, t))
        hs, ps, ts = [], 0, []
        for k, v in enumerate(V):
            if t not in v["flow"]:
                continue
            s = v["flow"].index(t)
            hs.append(ht[k][0][s])
            ts.append(ht[k][1][s])
            ps += v["work"][s]
        hs.sort()
        ts.sort()
        out["stage_" + t] = (sum(hs[:m]) + ps + setup_lb(d, t) + sum(ts[:m])) / m
    out["job"] = max(ht[k][0][-1] + V[k]["work"][-1] for k in range(len(V)))
    occ = sum(ht[k][0][-1] + V[k]["work"][-1] + ht[k][2] for k in range(len(V)))
    out["agv"] = occ / d["agvCount"] - max(h[2] for h in ht)
    for t in types:
        pl = partition_lb(d, t)
        if pl is not None:
            out["partition_" + t] = pl
    best = max(out.values())
    return math.ceil(best - 1e-9), out


def setup_total_lb(d):
    types = sorted({t for v in d["vehicles"] for t in v["flow"]})
    return sum(setup_lb(d, t) for t in types)




def stage_relax(d, t, limit=60.0, workers=4, ub=None, lb=None):
    """종류 t만 남긴 완화: 병렬 셀 m개, 차량마다 투입 가능 head·작업·차종 의존 셋업·뒤 꼬리 tail.
    min max(완료 + tail)의 하한(CP-SAT가 증명한 bound)은 원래 문제 makespan의 유효한 하한이다.
    (블로킹·버퍼·AGV·이동 선택을 모두 빼고, head·tail은 최소값을 쓴 완화라서)"""
    from ortools.sat.python import cp_model
    V = d["vehicles"]
    cs = cells_of(d, t)
    jobs = []
    for k, v in enumerate(V):
        if t in v["flow"]:
            s = v["flow"].index(t)
            h, tl, _ = head_tail(d, k)
            jobs.append((k, int(h[s]), int(v["work"][s]), int(tl[s]), d["mi"][v["model"]]))
    H = max(j[1] for j in jobs) + sum(j[2] for j in jobs) + len(jobs) * max(x for c in cs for r in d["cells"][c]["setup"] for x in r) + 1
    if ub is not None:
        H = int(ub)  # 원래 문제의 알려진 해 값: 완화 최적값도 이 이하이므로 자르지 않는다
    m = cp_model.CpModel()
    st, su, en = {}, {}, {}
    ends = []
    for i, (k, h, p, tl, mo) in enumerate(jobs):
        st[i] = m.NewIntVar(h, max(h, H - p - tl), "")
        su[i] = m.NewIntVar(0, 10**6, "")
        en[i] = m.NewIntVar(0, H, "")
        m.Add(en[i] == st[i] + su[i] + p)
        e2 = m.NewIntVar(0, H + 10**6, "")
        m.Add(e2 == en[i] + tl)
        ends.append(e2)
    x = {}
    for i in range(len(jobs)):
        lits = []
        for c in cs:
            x[i, c] = m.NewBoolVar("")
            lits.append(x[i, c])
        m.AddExactlyOne(lits)
    for c in cs:
        S = d["cells"][c]["setup"]
        ivs = [m.NewOptionalIntervalVar(st[i], m.NewIntVar(0, H, ""), en[i], x[i, c], "") for i in range(len(jobs))]
        m.AddNoOverlap(ivs)
        arcs = [(0, 0, m.NewBoolVar(""))]
        for i in range(len(jobs)):
            arcs.append((i + 1, i + 1, x[i, c].Not()))
            f = m.NewBoolVar("")
            arcs.append((0, i + 1, f))
            m.Add(su[i] == 0).OnlyEnforceIf(f)
            arcs.append((i + 1, 0, m.NewBoolVar("")))
            for j in range(len(jobs)):
                if i == j:
                    continue
                l = m.NewBoolVar("")
                arcs.append((i + 1, j + 1, l))
                m.Add(st[j] >= en[i]).OnlyEnforceIf(l)
                m.Add(su[j] == int(S[jobs[i][4]][jobs[j][4]])).OnlyEnforceIf(l)
        m.AddCircuit(arcs)
    z = m.NewIntVar(0, H + 10**6, "")
    m.AddMaxEquality(z, ends)
    if lb is not None:
        m.Add(z >= int(lb))
    m.Minimize(z)
    sv = cp_model.CpSolver()
    sv.parameters.max_time_in_seconds = limit
    sv.parameters.num_workers = workers
    r = sv.Solve(m)
    return sv.StatusName(r), sv.ObjectiveValue(), sv.BestObjectiveBound()


def _min_path(models, S):
    """models(차종 번호 집합)를 모두 한 번씩 지나는 최소 셋업 경로(시작 셋업 0). 같은 차종 연속은 0이므로 차종당 한 덩어리가 최소."""
    ms = sorted(models)
    if len(ms) <= 1:
        return 0
    idx = {m: i for i, m in enumerate(ms)}
    n = len(ms)
    INF = float("inf")
    dp = [[INF] * n for _ in range(1 << n)]
    for i in range(n):
        dp[1 << i][i] = 0
    for mask in range(1 << n):
        for i in range(n):
            if dp[mask][i] == INF:
                continue
            for j in range(n):
                if mask >> j & 1:
                    continue
                v = dp[mask][i] + S[ms[i]][ms[j]]
                if v < dp[mask | 1 << j][j]:
                    dp[mask | 1 << j][j] = v
    return min(dp[(1 << n) - 1])


_FIX = {}


def _fixed(P, S, hmin, tmin, cnt):
    """셀 하나가 차종 집합 P를 맡을 때 작업 외 최소 시간: min over 첫 차종 a, 끝 차종 b의 head_a + 셋업 경로(a…b, P 전부) + tail_b.
    a == b이면(차종이 둘 이상일 때) a로 돌아오는 순환이 필요하고 그 차종이 2대 이상이어야 한다."""
    if P in _FIX:
        return _FIX[P]
    n = len(P)
    INF = float("inf")
    best = INF
    if n == 1:
        best = hmin[P[0]] + tmin[P[0]]
    else:
        for ai in range(n):
            dp = [[INF] * n for _ in range(1 << n)]
            dp[1 << ai][ai] = 0
            for mask in range(1 << n):
                if not mask >> ai & 1:
                    continue
                row = dp[mask]
                for i in range(n):
                    if row[i] == INF:
                        continue
                    for j in range(n):
                        if mask >> j & 1:
                            continue
                        v = row[i] + S[P[i]][P[j]]
                        if v < dp[mask | 1 << j][j]:
                            dp[mask | 1 << j][j] = v
            full = dp[(1 << n) - 1]
            for bi in range(n):
                if bi != ai and full[bi] < INF:
                    best = min(best, hmin[P[ai]] + full[bi] + tmin[P[bi]])
            if cnt[P[ai]] >= 2:
                cyc = min(full[j] + S[P[j]][P[ai]] for j in range(n) if j != ai)
                best = min(best, hmin[P[ai]] + cyc + tmin[P[ai]])
    _FIX[P] = best
    return best


def closure(S):
    """셋업 행렬의 최단 경로 폐포. 차종을 여러 번 오가는 순서의 비용은 폐포 위 해밀턴 경로 비용 이상이므로
    삼각 부등식이 깨진 행렬에서도 하한이 유효하다(지금 입력은 이미 만족: 폐포 = 원래 행렬)."""
    n = len(S)
    D = [list(r) for r in S]
    for k in range(n):
        for i in range(n):
            for j in range(n):
                if D[i][k] + D[k][j] < D[i][j]:
                    D[i][j] = D[i][k] + D[k][j]
    return D


def partition_lb(d, t):
    """종류 t의 셀이 2개일 때: 차량을 두 셀로 나누는 모든 방법에 대해 max(셀1 하한, 셀2 하한)의 최솟값(유효 하한).
    셀 하한(J) = min head(J) + Σ작업(J) + 최소 셋업 경로(차종(J)) + min tail(J).
    차종마다 '셀1만/셀2만/둘 다'를 모두 나열하고, 셀1 작업 합의 가능한 값은 부분합(상위 집합으로 근사, 그래도 유효)으로 본다.
    head·tail은 차종 안 최솟값을 쓴다(완화). 두 셀의 셋업 행렬이 같아야 한다."""
    import itertools
    cs = cells_of(d, t)
    if len(cs) != 2 or d["cells"][cs[0]]["setup"] != d["cells"][cs[1]]["setup"]:
        return None
    S = closure(d["cells"][cs[0]]["setup"])
    V = d["vehicles"]
    grp = {}
    for k, v in enumerate(V):
        if t not in v["flow"]:
            continue
        s = v["flow"].index(t)
        h, tl, _ = head_tail(d, k)
        grp.setdefault(d["mi"][v["model"]], []).append((int(h[s]), int(v["work"][s]), int(tl[s])))
    G = sorted(grp)
    import math as _m
    unit = 0
    for g in G:
        for x in grp[g]:
            unit = _m.gcd(unit, x[1])
    W = sum(x[1] for g in G for x in grp[g])
    Wu = W // unit
    hmin = {g: min(x[0] for x in grp[g]) for g in G}
    tmin = {g: min(x[2] for x in grp[g]) for g in G}
    allsum, subs = {}, {}
    for g in G:
        r = 1
        for x in grp[g]:
            r |= r << (x[1] // unit)
        subs[g] = r
        allsum[g] = sum(x[1] for x in grp[g]) // unit
    cnt = {g: len(grp[g]) for g in G}
    _FIX.clear()
    best = float("inf")
    for states in itertools.product((0, 1, 2), repeat=len(G)):
        if any(s == 2 and len(grp[g]) < 2 for g, s in zip(G, states)):
            continue
        p1 = [g for g, s in zip(G, states) if s in (0, 2)]
        p2 = [g for g, s in zip(G, states) if s in (1, 2)]
        if not p1 or not p2:
            continue
        f1 = _fixed(tuple(p1), S, hmin, tmin, cnt)
        f2 = _fixed(tuple(p2), S, hmin, tmin, cnt)
        if max(f1, f2) >= best:
            continue
        reach = 1
        for g, s in zip(G, states):
            if s == 0:
                reach <<= allsum[g]
            elif s == 2:
                r, b, sh = 0, subs[g], 0
                while b:
                    if b & 1:
                        r |= reach << sh
                    b >>= 1
                    sh += 1
                reach = r
        cand = float("inf")
        w1 = 0
        b = reach
        while b:
            if b & 1:
                cand = min(cand, max(f1 + w1 * unit, f2 + W - w1 * unit))
            b >>= 1
            w1 += 1
        best = min(best, cand)
    return best


if __name__ == "__main__":
    d = load(sys.argv[1])
    lb, parts = makespan_lb(d)
    print(json.dumps({"makespanLB": lb, "parts": {k: round(v, 1) for k, v in parts.items()}, "setupLB": setup_total_lb(d)}))


def _best_path(P, S, hmin, tmin, cnt):
    """_fixed와 같은 값을 주는 차종 순서(첫 차종 … 끝 차종). a == b 순환이면 a를 앞뒤로 나눠 쓴다."""
    n = len(P)
    if n == 1:
        return [P[0]], False
    INF = float("inf")
    best, arg = INF, None
    for ai in range(n):
        dp = [[INF] * n for _ in range(1 << n)]
        par = [[None] * n for _ in range(1 << n)]
        dp[1 << ai][ai] = 0
        for mask in range(1 << n):
            if not mask >> ai & 1:
                continue
            for i in range(n):
                if dp[mask][i] == INF:
                    continue
                for j in range(n):
                    if mask >> j & 1:
                        continue
                    v = dp[mask][i] + S[P[i]][P[j]]
                    if v < dp[mask | 1 << j][j]:
                        dp[mask | 1 << j][j] = v
                        par[mask | 1 << j][j] = i
        full = (1 << n) - 1

        def walk(j):
            seq, mask = [], full
            while j is not None:
                seq.append(P[j])
                pj = par[mask][j]
                mask ^= 1 << j
                j = pj
            return seq[::-1]
        for bi in range(n):
            if bi != ai and dp[full][bi] < INF:
                v = hmin[P[ai]] + dp[full][bi] + tmin[P[bi]]
                if v < best:
                    best, arg = v, (walk(bi), False)
        if cnt[P[ai]] >= 2:
            for j in range(n):
                if j != ai:
                    v = hmin[P[ai]] + dp[full][j] + S[P[j]][P[ai]] + tmin[P[ai]]
                    if v < best:
                        best, arg = v, (walk(j), True)
    return arg


def plan_bottleneck(d, t):
    """partition_lb의 최소를 주는 나눔을 실제 배정으로 바꾼다(v0.5 bnPlan 시제품 입력).
    돌려줌: {차량 번호: (셀 번호, 예상 병목 시작 순위값)}. 같은 차종 안에서는 계획 순서(번호) 순."""
    import itertools
    import math as _m
    cs = cells_of(d, t)
    S = d["cells"][cs[0]]["setup"]
    V = d["vehicles"]
    grp = {}
    for k, v in enumerate(V):
        s = v["flow"].index(t)
        h, tl, _ = head_tail(d, k)
        grp.setdefault(d["mi"][v["model"]], []).append((int(h[s]), int(v["work"][s]), int(tl[s]), k))
    G = sorted(grp)
    hmin = {g: min(x[0] for x in grp[g]) for g in G}
    tmin = {g: min(x[2] for x in grp[g]) for g in G}
    cnt = {g: len(grp[g]) for g in G}
    W = sum(x[1] for g in G for x in grp[g])
    _FIX.clear()
    best, arg = float("inf"), None
    for states in itertools.product((0, 1, 2), repeat=len(G)):
        if any(s == 2 and cnt[g] < 2 for g, s in zip(G, states)):
            continue
        p1 = tuple(g for g, s in zip(G, states) if s in (0, 2))
        p2 = tuple(g for g, s in zip(G, states) if s in (1, 2))
        if not p1 or not p2:
            continue
        f1, f2 = _fixed(p1, S, hmin, tmin, cnt), _fixed(p2, S, hmin, tmin, cnt)
        if max(f1, f2) >= best:
            continue
        # 나뉘는 차종은 대수 단위로 나눠 W1 후보를 만든다(차종 안 작업시간이 같다고 보고 앞에서부터)
        opts = [[]]
        for g, s in zip(G, states):
            if s == 2:
                opts = [o + [(g, r)] for o in opts for r in range(1, cnt[g])]
        for o in opts:
            r = dict(o)
            w1 = sum(sum(x[1] for x in grp[g]) for g, s in zip(G, states) if s == 0)
            w1 += sum(sum(x[1] for x in sorted(grp[g], key=lambda y: y[3])[: r[g]]) for g in r)
            val = max(f1 + w1, f2 + W - w1)
            if val < best:
                best, arg = val, (states, r, p1, p2)
            if len(opts) > 2000:
                break
    states, r, p1, p2 = arg
    plan = {}
    for ci, P in ((0, p1), (1, p2)):
        seq, cyc = _best_path(P, S, hmin, tmin, cnt)
        # 셀에 올 차량 목록(차종별)
        mine = {}
        for g in P:
            xs = sorted(grp[g], key=lambda y: y[3])
            st = dict(zip(G, states))[g]
            if st == 2:
                xs = xs[: r[g]] if ci == 0 else xs[r[g]:]
            mine[g] = xs
        order = []
        if cyc:
            a = seq[0]
            half = (len(mine[a]) + 1) // 2
            order += mine[a][:half]
            for g in seq[1:]:
                order += mine[g]
            order += mine[a][half:]
        else:
            for g in seq:
                order += mine[g]
        tcur = hmin[seq[0]]
        prev = None
        for x in order:
            mo = d["mi"][V[x[3]]["model"]]
            tcur += 0 if prev is None else S[prev][mo]
            plan[x[3]] = (cs[ci], tcur)
            tcur += x[1]
            prev = mo
    return best, plan


def plan_bottleneck_due(d, t, margin=3600, top=300, slack=0.03):
    """v0.5 시제품(납기 반영): 분할 하한 값이 작은 나눔 top개 중에서, 셀마다 차종 덩어리 순서를
    (예상 지연 합 → 셋업) 순으로 고르고(부분집합 DP), 덩어리 안은 납기 순. 예상 완료 = 병목 시작 + 작업 + 최소 tail + margin.
    (예상 지연 합, 예상 완료시간) 사전식 최소인 계획을 쓴다. 하한이 아니라 휴리스틱이다."""
    import itertools
    cs = cells_of(d, t)
    S = d["cells"][cs[0]]["setup"]
    V = d["vehicles"]
    grp = {}
    for k, v in enumerate(V):
        s = v["flow"].index(t)
        h, tl, _ = head_tail(d, k)
        due = v["due"] if v["due"] >= 0 else 10**12
        grp.setdefault(d["mi"][v["model"]], []).append((int(h[s]), int(v["work"][s]), int(tl[s]), k, due))
    G = sorted(grp)
    for g in G:
        grp[g].sort(key=lambda y: (y[4], y[3]))
    hmin = {g: min(x[0] for x in grp[g]) for g in G}
    tmin = {g: min(x[2] for x in grp[g]) for g in G}
    cnt = {g: len(grp[g]) for g in G}
    W = sum(x[1] for g in G for x in grp[g])
    lb0 = partition_lb(d, t)
    _FIX.clear()
    cands = []
    for states in itertools.product((0, 1, 2), repeat=len(G)):
        if any(s == 2 and cnt[g] < 2 for g, s in zip(G, states)):
            continue
        p1 = tuple(g for g, s in zip(G, states) if s in (0, 2))
        p2 = tuple(g for g, s in zip(G, states) if s in (1, 2))
        if not p1 or not p2:
            continue
        f1, f2 = _fixed(p1, S, hmin, tmin, cnt), _fixed(p2, S, hmin, tmin, cnt)
        if max(f1, f2) + W / 2 > lb0 * (1 + slack):
            continue
        spg = [g for g, s in zip(G, states) if s == 2]
        opts = (list(zip(spg, rs)) for rs in itertools.product(*[range(1, cnt[g]) for g in spg]))
        for o in itertools.islice(opts, 2000):
            r = dict(o)
            w1 = sum(sum(x[1] for x in grp[g]) for g, s in zip(G, states) if s == 0)
            w1 += sum(sum(x[1] for x in grp[g][: r[g]]) for g in r)
            val = max(f1 + w1, f2 + W - w1)
            if val <= lb0 * (1 + slack):
                cands.append((val, states, r))
    cands.sort(key=lambda c: c[0])

    def order_cell(blocks):
        """blocks: {차종: [차량…]} → (예상 지연 합, 예상 완료, 병목 끝, 셋업, 순서). BottleneckPlan.orderCell과 같은 라벨 비교."""
        B = list(blocks)
        n = len(B)
        best = {}
        for i, g in enumerate(B):
            tcur = min(x[0] for x in blocks[g])
            tard, cmax = 0, 0
            for x in blocks[g]:
                tcur = max(tcur, x[0]) + x[1]
                tard += max(0, tcur + x[2] + margin - x[4])
                cmax = max(cmax, tcur + x[2])
            best[(1 << i, i)] = (tard, cmax, tcur, 0, [g])
        for mask in range(1, 1 << n):
            for i in range(n):
                lab = best.get((mask, i))
                if lab is None:
                    continue
                for j in range(n):
                    if mask >> j & 1:
                        continue
                    tard, cmax, tcur, su, seq = lab
                    sj = S[B[i]][B[j]]
                    tcur += sj
                    su += sj
                    for x in blocks[B[j]]:
                        tcur = max(tcur, x[0]) + x[1]
                        tard += max(0, tcur + x[2] + margin - x[4])
                        cmax = max(cmax, tcur + x[2])
                    key = (mask | 1 << j, j)
                    nl = (tard, cmax, tcur, su, seq + [B[j]])
                    if key not in best or nl[:4] < best[key][:4]:
                        best[key] = nl
        full = (1 << n) - 1
        labs = [best[(full, i)] for i in range(n) if (full, i) in best]
        out = labs[0]
        for l in labs[1:]:
            if l[:4] < out[:4]:
                out = l
        return out

    choice = None
    for val, states, r in cands[:top]:
        cells = []
        for ci in (0, 1):
            blocks = {}
            for g, s in zip(G, states):
                if s == 2:
                    xs = grp[g][: r[g]] if ci == 0 else grp[g][r[g]:]
                elif s == ci:
                    xs = grp[g]
                else:
                    continue
                blocks[g] = xs
            cells.append(order_cell(blocks))
        tard = cells[0][0] + cells[1][0]
        est = max(cells[0][1], cells[1][1])
        key = (tard, est, val)
        if choice is None or key < choice[0]:
            choice = (key, states, r, cells)
    (tard, est, val), states, r, cells = choice
    plan = {}
    for ci, (_, _, _, _, seq) in enumerate(cells):
        tcur = None
        prev = None
        for g in seq:
            xs = [x for x in grp[g] if (dict(zip(G, states))[g] == ci) or (dict(zip(G, states))[g] == 2 and ((x in grp[g][: r[g]]) == (ci == 0)))]
            if tcur is None:
                tcur = min(x[0] for x in xs)
            else:
                tcur += S[prev][g]
            for x in xs:
                tcur = max(tcur, x[0])
                plan[x[3]] = (cs[ci], tcur)
                tcur += x[1]
            prev = g
    return {"lbValueOfPartition": val, "estTardiness": tard, "estMakespan": est}, plan
