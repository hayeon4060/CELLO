"""병목 셀별 경로를 반영한 완료시간 하한(문제 M의 완화, 문제 D에도 유효).

bounds.partition_lb는 이동시간의 최솟값을 공정마다 따로 더한다. 실제 차량은 한 경로로 이어서 움직이므로
여기서는 병목 셀 c마다 '입고 → ... → c'와 'c → ... → 마지막 공정'의 최단 연결 경로를 쓴다.
셀 c의 하한 = 첫 차의 head(c) + 셀 c 작업 합 + 차종 셋업 경로 + 마지막 차의 tail(c).
차종을 두 셀로 나누는 모든 방법(한쪽만, 다른 쪽만, 둘 다)과 작업 합의 모든 부분합에서 max(두 셀)의 최솟값을 구한다.
이동 대기, 버퍼, AGV, 다른 공정의 겹침은 모두 뺀 완화라서 유효하다.
사용: python3 cell_bound.py <정규화 입력> [병목 종류]
"""
import itertools
import json
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from bounds import cells_of, closure  # noqa: E402

INF = float("inf")


def path_head_tail(d, k, t):
    """차량 k의 공정 종류 t 셀마다 (셀 도착까지 최소 시간, 작업 끝부터 완료까지 최소 시간)."""
    v = d["vehicles"][k]
    f, w = v["flow"], v["work"]
    s = f.index(t)

    def leg(p, c):
        m = d["move"][p + 1][c + 1]
        return INF if m < 0 else m

    reach = {-1: 0}
    for i in range(s + 1):
        reach = {c: min(r + leg(p, c) for p, r in reach.items()) + (w[i] if i < s else 0) for c in cells_of(d, f[i])}
    tail = {c: 0 for c in cells_of(d, f[-1])}
    for i in range(len(f) - 1, s, -1):
        tail = {p: min(leg(p, c) + w[i] + r for c, r in tail.items()) for p in cells_of(d, f[i - 1])}
    return reach, tail


def fixed_cost(P, S, h, t, cnt):
    """차종 집합 P를 맡은 셀의 작업 외 최소 시간. 첫 차종과 끝 차종이 같으려면 그 차종이 2대 이상."""
    n = len(P)
    if n == 1:
        return h[P[0]] + t[P[0]]
    best = INF
    for ai in range(n):
        dp = [[INF] * n for _ in range(1 << n)]
        dp[1 << ai][ai] = 0
        for mask in range(1 << n):
            for i in range(n):
                if dp[mask][i] == INF:
                    continue
                for j in range(n):
                    if not mask >> j & 1:
                        dp[mask | 1 << j][j] = min(dp[mask | 1 << j][j], dp[mask][i] + S[P[i]][P[j]])
        full = dp[-1]
        for b in range(n):
            if b != ai:
                best = min(best, h[P[ai]] + full[b] + t[P[b]])
                if cnt[P[ai]] >= 2:
                    best = min(best, h[P[ai]] + full[b] + S[P[b]][P[ai]] + t[P[ai]])
    return best


def cell_partition_lb(d, t, below=None):
    """(하한, 그 값을 만드는 (차종 상태, 셀1 작업 합) 목록). 셀이 2개가 아니면 None.
    below를 주면 하한이 below보다 작은 분할을 모두 (하한, 차종 상태, 셀1 작업 합)으로 돌려준다. 상태는 d["models"] 순서."""
    cs = cells_of(d, t)
    if len(cs) != 2 or d["cells"][cs[0]]["setup"] != d["cells"][cs[1]]["setup"]:
        return None
    S = closure(d["cells"][cs[0]]["setup"])
    grp = {}
    for k, v in enumerate(d["vehicles"]):
        if t in v["flow"]:
            h, tl = path_head_tail(d, k, t)
            grp.setdefault(d["mi"][v["model"]], []).append((v["work"][v["flow"].index(t)], [h[c] for c in cs], [tl[c] for c in cs]))
    G = sorted(grp)
    unit = math.gcd(*[int(x[0]) for g in G for x in grp[g]])
    total = sum(x[0] for g in G for x in grp[g])
    H = [{g: min(x[1][i] for x in grp[g]) for g in G} for i in (0, 1)]
    T = [{g: min(x[2][i] for x in grp[g]) for g in G} for i in (0, 1)]
    cnt = {g: len(grp[g]) for g in G}
    memo = {}

    def fx(i, P):
        if (i, P) not in memo:
            memo[i, P] = fixed_cost(P, S, H[i], T[i], cnt)
        return memo[i, P]

    best, arg = INF if below is None else below - 1, []
    for st in itertools.product((0, 1, 2), repeat=len(G)):
        if any(s == 2 and cnt[g] < 2 for g, s in zip(G, st)):
            continue
        P1 = tuple(g for g, s in zip(G, st) if s != 1)
        P2 = tuple(g for g, s in zip(G, st) if s != 0)
        f1 = fx(0, P1) if P1 else 0
        f2 = fx(1, P2) if P2 else 0
        if max(f1, f2, (f1 + f2 + total) / 2) > best:
            continue
        reach = 1
        for g, s in zip(G, st):
            ws = [int(x[0]) // unit for x in grp[g]]
            if s == 0:
                reach <<= sum(ws)
            elif s == 2:
                part = 0  # 한 대 이상, 전부는 아님
                sub = [1] + [0] * len(ws)
                for w in ws:
                    for n in range(len(ws), 0, -1):
                        sub[n] |= sub[n - 1] << w
                for n in range(1, len(ws)):
                    part |= sub[n]
                r, sh = 0, 0
                while part:
                    if part & 1:
                        r |= reach << sh
                    part >>= 1
                    sh += 1
                reach = r
        w1 = 0
        while reach:
            if reach & 1:
                z = max(f1 + w1 * unit if P1 else 0, f2 + total - w1 * unit if P2 else 0)
                if below is not None:
                    if z < below:
                        full = [-1] * len(d["models"])
                        for g, s in zip(G, st):
                            full[g] = s
                        arg.append((z, tuple(full), w1 * unit))
                elif z < best:
                    best, arg = z, [(st, w1 * unit)]
                elif z == best:
                    arg.append((st, w1 * unit))
            reach >>= 1
            w1 += 1
    return (best, arg) if below is None else sorted(arg)


if __name__ == "__main__":
    from cello_cp import load
    from bounds import makespan_lb
    for f in sys.argv[1:]:
        inst = load(f)
        old, _ = makespan_lb(inst)
        new, arg = cell_partition_lb(inst, "MRG")
        print(json.dumps({"case": os.path.basename(f)[:-5], "old": old, "cell": new, "best": max(old, new), "ties": len(arg)}), flush=True)
