"""v0.6 강화 하한(실험). bounds.partition_lb에 '두 셀의 첫 차·마지막 차는 서로 다른 차'라는 조건을 더한다.
두 셀의 첫 차는 다른 차이므로 한 셀의 첫 차 head는 전체 최솟값 h(1) 이상, 다른 셀은 둘째 최솟값 h(2) 이상이다(꼬리도 같음).
그래서 셀 하한 = max(그 셀 차종의 최소 head, 바닥값) + 작업 + 셋업 경로 + max(최소 tail, 바닥값)이고, 바닥값 배정 (h1,h2)/(h2,h1) × (t1,t2)/(t2,t1) 네 가지 중 최솟값을 쓴다.
기존 하한 이상이고 유효하다(바닥값 조건은 모든 실행 가능한 일정이 만족)."""
import itertools
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from bounds import cells_of, closure, head_tail, makespan_lb  # noqa: E402


def _fixed_floor(P, S, hmin, tmin, cnt, hf, tf, memo):
    key = (P, hf, tf)
    if key in memo:
        return memo[key]
    n = len(P)
    INF = float("inf")
    H = {g: max(hmin[g], hf) for g in P}
    T = {g: max(tmin[g], tf) for g in P}
    best = INF
    if n == 1:
        best = H[P[0]] + T[P[0]]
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
                    best = min(best, H[P[ai]] + full[bi] + T[P[bi]])
            if cnt[P[ai]] >= 2:
                cyc = min(full[j] + S[P[j]][P[ai]] for j in range(n) if j != ai)
                best = min(best, H[P[ai]] + cyc + T[P[ai]])
    memo[key] = best
    return best


def partition_lb2(d, t):
    cs = cells_of(d, t)
    if len(cs) != 2 or d["cells"][cs[0]]["setup"] != d["cells"][cs[1]]["setup"]:
        return None
    S = closure(d["cells"][cs[0]]["setup"])
    V = d["vehicles"]
    grp = {}
    allh, allt = [], []
    for k, v in enumerate(V):
        if t not in v["flow"]:
            continue
        s = v["flow"].index(t)
        h, tl, _ = head_tail(d, k)
        grp.setdefault(d["mi"][v["model"]], []).append((int(h[s]), int(v["work"][s]), int(tl[s])))
        allh.append(int(h[s]))
        allt.append(int(tl[s]))
    if len(allh) < 2:
        return None
    allh.sort()
    allt.sort()
    h1, h2, t1, t2 = allh[0], allh[1], allt[0], allt[1]
    G = sorted(grp)
    unit = 0
    for g in G:
        for x in grp[g]:
            unit = math.gcd(unit, x[1])
    W = sum(x[1] for g in G for x in grp[g])
    hmin = {g: min(x[0] for x in grp[g]) for g in G}
    tmin = {g: min(x[2] for x in grp[g]) for g in G}
    subs, allsum = {}, {}
    for g in G:
        r = 1
        for x in grp[g]:
            r |= r << (x[1] // unit)
        subs[g] = r
        allsum[g] = sum(x[1] for x in grp[g]) // unit
    cnt = {g: len(grp[g]) for g in G}
    memo = {}
    combos = [((h1, t1), (h2, t2)), ((h1, t2), (h2, t1)), ((h2, t1), (h1, t2)), ((h2, t2), (h1, t1))]
    best = float("inf")
    for states in itertools.product((0, 1, 2), repeat=len(G)):
        if any(s == 2 and len(grp[g]) < 2 for g, s in zip(G, states)):
            continue
        p1 = tuple(g for g, s in zip(G, states) if s in (0, 2))
        p2 = tuple(g for g, s in zip(G, states) if s in (1, 2))
        if not p1 or not p2:
            continue
        fs = [(_fixed_floor(p1, S, hmin, tmin, cnt, a[0], a[1], memo), _fixed_floor(p2, S, hmin, tmin, cnt, b[0], b[1], memo)) for a, b in combos]
        if min(max(f1, f2) for f1, f2 in fs) >= best:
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
        w1, b = 0, reach
        while b:
            if b & 1:
                for f1, f2 in fs:
                    best = min(best, max(f1 + w1 * unit, f2 + W - w1 * unit))
            b >>= 1
            w1 += 1
    return best


def makespan_lb2(d):
    lb, parts = makespan_lb(d)
    types = sorted({t for v in d["vehicles"] for t in v["flow"]})
    for t in types:
        p = partition_lb2(d, t)
        if p is not None:
            parts["partition2_" + t] = p
    return math.ceil(max(parts.values()) - 1e-9), parts


if __name__ == "__main__":
    import json
    from cello_cp import load
    for f in sys.argv[1:]:
        d = load(f)
        a, _ = makespan_lb(d)
        b, p = makespan_lb2(d)
        print(json.dumps({"inst": os.path.basename(f), "lb_v05": a, "lb_v06": b}))
