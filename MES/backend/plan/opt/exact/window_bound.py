"""병목 중심 창(window) 완화: 완료시간 하한을 증명하고, 전체 문제 탐색을 이끌 병목 구조를 만든다.

병목(셀 2개)의 작업 순서를 셀마다 [처음 p대] + [가운데] + [마지막 q대]로 나눈다.
  처음 p대    앞 공정(셀·겹침·이동)을 실제로 배치한다
  가운데      차량 종류별 대수만 정한다. 시간 = 작업 합 + 차종을 한 번씩 지나는 최소 셋업 경로
  마지막 q대  뒤 공정(셀·겹침·이동)을 실제로 배치한다
빼 버린 것: 가운데 차량의 앞뒤 공정, 버퍼, 블로킹, AGV, 병목 밖 셋업, 납기(late를 주지 않을 때). 빼기만 했으므로 전체 문제(M과 D 모두)의 완화다.
따라서 이 모델의 증명 하한은 전체 문제의 하한이다. 이 모델의 해 자체는 전체 문제의 실행 가능 해가 아니다.
사용: python3 window_bound.py <정규화 입력> <p> <q> <제한 초> <workers> <알려진 해의 완료시간> [구조 출력 JSON]
"""
import json
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from ortools.sat.python import cp_model  # noqa: E402

from bounds import cells_of, closure, makespan_lb  # noqa: E402
from cell_bound import cell_partition_lb, path_head_tail  # noqa: E402
from cello_cp import load  # noqa: E402


def set_paths(S, n):
    """{(차종 집합 비트, 첫 차종, 끝 차종): 집합을 모두 지나는 최소 셋업}. S는 최단 폐포."""
    INF = 10**9
    out = {}
    for a in range(n):
        dp = {(1 << a, a): 0}
        for mask in range(1 << n):
            for i in range(n):
                v = dp.get((mask, i))
                if v is None:
                    continue
                for j in range(n):
                    if not mask >> j & 1 and v + S[i][j] < dp.get((mask | 1 << j, j), INF):
                        dp[mask | 1 << j, j] = v + S[i][j]
        for (mask, i), v in dp.items():
            if i != a or mask == 1 << a:
                out[mask, a, i] = int(v)
            if i != a:  # 첫 차종으로 되돌아와 끝나는 경우
                k = (mask, a, a)
                out[k] = min(out.get(k, INF), int(v + S[i][a]))
    return out


class Window:
    def __init__(self, d, p, q, ub, t="MRG", lb=None, state=None, work1=None, order=None, split=None, late=None):
        """state: 차종마다 0(셀1만) 1(셀2만) 2(둘 다), work1: 셀1 작업 합. 주면 그 병목 분할만 본다(그 분할에 대한 하한).
        late: 문제 D에서 허용하는 지연 대수. 주면 납기 조건의 완화를 더한다. 이때의 하한은 문제 D에만 유효하고 문제 M에는 쓰지 않는다.
        order·split: 해를 만들 때만 쓴다. 차종 덩어리 순서와 대수를 고정하므로 하한으로 쓰지 않는다."""
        self.d, self.p, self.q = d, p, q
        V = d["vehicles"]
        flow = V[0]["flow"]
        assert all(v["flow"] == flow for v in V), "모든 차량의 공정 순서가 같아야 한다"
        self.cs = cs = cells_of(d, t)
        assert len(cs) == 2 and d["cells"][cs[0]]["setup"] == d["cells"][cs[1]]["setup"]
        S = closure(d["cells"][cs[0]]["setup"])
        b = flow.index(t)
        g = {}
        for k, v in enumerate(V):
            g.setdefault((d["mi"][v["model"]], tuple(int(x) for x in v["work"])), []).append(k)
        self.cls = cls = sorted(g)
        self.members = [g[c] for c in cls]
        NG, NM = len(cls), len(d["models"])
        # 어느 셀이든 p+q대 이상을 맡는다: 아니면 나머지 셀의 작업 합만으로 ub를 넘는다
        w = sorted(c[1][b] for c, ks in zip(cls, self.members) for _ in ks)
        assert sum(w[: len(w) - (p + q - 1)]) > ub, "p+q가 너무 커서 완화가 유효하지 않다"
        m = self.m = cp_model.CpModel()
        H = int(ub)
        T = lambda: m.NewIntVar(0, H, "")  # noqa: E731
        z = self.z = m.NewIntVar(int(lb or 0), H, "Cmax")
        self.y, self.mid = {}, {}
        slots = [("F", c, i) for c in cs for i in range(p)] + [("L", c, i) for c in cs for i in range(q)]
        mo = {}
        for sl in slots:
            for a in range(NG):
                self.y[sl, a] = m.NewBoolVar("")
            m.AddExactlyOne(self.y[sl, a] for a in range(NG))
            for r in range(NM):  # 차종 표시
                mo[sl, r] = m.NewBoolVar("")
                m.Add(mo[sl, r] == sum(self.y[sl, a] for a in range(NG) if cls[a][0] == r))
        # 가운데는 병목에서 구별되는 (차종, 병목 작업시간) 묶음의 대수만 센다. 종류별 대수는 자리 변수의 상한으로만 쓴다
        self.kinds = kinds = sorted({(a[0], a[1][b]) for a in cls})
        in_kind = [[a for a in range(NG) if (cls[a][0], cls[a][1][b]) == k] for k in kinds]
        for a in range(NG):
            m.Add(sum(self.y[sl, a] for sl in slots) <= len(self.members[a]))
        for j, _ in enumerate(kinds):
            tot = sum(len(self.members[a]) for a in in_kind[j])
            for c in cs:
                self.mid[c, j] = m.NewIntVar(0, tot, "")
            m.Add(sum(self.mid[c, j] for c in cs) + sum(self.y[sl, a] for sl in slots for a in in_kind[j]) == tot)

        def work(sl, s):
            return sum(cls[a][1][s] * self.y[sl, a] for a in range(NG))

        def change(x, u):  # 두 자리 사이 셋업(차종 쌍마다 변수 하나, 값은 선형식)
            tr = {(r, r2): m.NewBoolVar("") for r in range(NM) for r2 in range(NM)}
            m.AddExactlyOne(tr.values())
            for r in range(NM):
                m.Add(sum(tr[r, r2] for r2 in range(NM)) == mo[x, r])
                m.Add(sum(tr[r2, r] for r2 in range(NM)) == mo[u, r])
            return sum(int(S[r][r2]) * v for (r, r2), v in tr.items())

        self.bst = {}
        occ = {i: [] for i in range(len(d["cells"]))}

        def stage(sl, s, ready_from, fixed_cell=None):
            """공정 s 하나를 놓는다. ready_from = [(이전 셀, 켜짐, 끝 시각)]. 돌려주는 값도 같은 모양."""
            cells = cells_of(d, flow[s]) if fixed_cell is None else [fixed_cell]
            st, en = T(), T()
            m.Add(en == st + work(sl, s))
            if ready_from:
                mm = [d["move"][pc + 1][c + 1] for pc, _, _ in ready_from for c in cells]
                m.Add(st >= ready_from[0][2] + int(min(x for x in mm if x >= 0)))  # 이전 끝 시각은 셀과 무관하게 하나다
            out = []
            for c in cells:
                x = m.NewBoolVar("") if len(cells) > 1 else True
                for pc, px, pe in ready_from:
                    mt = d["move"][pc + 1][c + 1]
                    lits = [l for l in (x, px) if l is not True]
                    if mt < 0:
                        m.AddBoolOr([l.Not() for l in lits])
                    else:
                        m.Add(st >= pe + int(mt)).OnlyEnforceIf(lits)
                dur = m.NewIntVar(0, H, "")
                m.Add(dur == en - st)
                if x is not True:
                    occ[c].append(m.NewOptionalIntervalVar(st, dur, en, x, ""))
                out.append((c, x, en))
            if len(cells) > 1:
                m.AddExactlyOne(x for _, x, _ in out)
            return st, out

        paths = set_paths(S, NM)
        ht = [path_head_tail(d, ks[0], t) for ks in self.members]
        hmin = [min(h[c] for h, _ in ht) for c in cs]
        tmin = [min(x[c] for _, x in ht) for c in cs]
        # 두 셀의 (처음 도착 + 셋업 + 마지막 꼬리) 합은 2*ub - 전체 작업을 넘을 수 없다
        budget = 2 * ub - sum(w) - sum(hmin) - sum(tmin)
        for c in cs:
            prev = None
            for i in range(p):
                sl = ("F", c, i)
                r = [(-1, True, 0)]
                for s in range(b):
                    _, r = stage(sl, s, r)
                st, r = stage(sl, b, r, c)
                self.bst[sl] = st
                m.Add(st >= sum(int(ht[a][0][c]) * self.y[sl, a] for a in range(NG)))
                if prev is not None:
                    m.Add(st >= prev[1] + change(prev[0], sl))
                prev = (sl, r[0][2])
            # 마지막 F ~ 첫 L 구간: (지나는 차종 집합, 첫 차종, 끝 차종)을 하나 고른다. 비용은 그 집합을 지나는 최소 셋업 경로
            f, l = ("F", c, p - 1), ("L", c, 0)
            ci = cs.index(c)
            allow = (1 << NM) - 1 if state is None else sum(1 << r for r in range(NM) if state[r] in (ci, 2))
            u = {k: m.NewBoolVar("") for k, v in paths.items() if v <= budget and not k[0] & ~allow}
            m.AddExactlyOne(u.values())
            for r in range(NM):
                m.Add(sum(v for (P, x, y), v in u.items() if x == r) == mo[f, r])
                m.Add(sum(v for (P, x, y), v in u.items() if y == r) == mo[l, r])
                has = sum(v for (P, x, y), v in u.items() if P >> r & 1)
                n = sum(self.mid[c, j] for j, k in enumerate(kinds) if k[0] == r)
                m.Add(n + mo[f, r] + mo[l, r] >= has)
                m.Add(n <= sum(len(ks) for a, ks in enumerate(self.members) if cls[a][0] == r) * has)
            su = sum(paths[k] * v for k, v in u.items())
            midw = sum(k[1] * self.mid[c, j] for j, k in enumerate(kinds))
            gap = prev[1] + midw + su
            prev = None
            for i in range(q):
                sl = ("L", c, i)
                st, r = stage(sl, b, [], c)
                self.bst[sl] = st
                m.Add(st >= (gap if prev is None else prev[1] + change(prev[0], sl)))
                prev = (sl, r[0][2])
                m.Add(z >= prev[1] + sum(int(ht[a][1][c]) * self.y[sl, a] for a in range(NG)))
                for s in range(b + 1, len(flow)):
                    _, r = stage(sl, s, r)
                m.Add(z >= r[0][2])
        for c, iv in occ.items():
            if iv:
                m.AddNoOverlap(iv)
        if state is not None:
            for r in range(NM):
                js = [j for j, k in enumerate(kinds) if k[0] == r]
                for ci, c in enumerate(cs):
                    n = sum(self.mid[c, j] for j in js) + sum(mo[sl, r] for sl in slots if sl[1] == c)
                    m.Add(n >= 1) if state[r] in (ci, 2) else m.Add(n == 0)
        if work1 is not None:
            m.Add(sum(k[1] * self.mid[cs[0], j] for j, k in enumerate(kinds)) + sum(work(sl, b) for sl in slots if sl[1] == cs[0]) == int(work1))
        if order is not None:
            for i, c in enumerate(cs):
                seq = [r for r in order[i] for _ in range(split[r][i])]
                for j in range(p):
                    m.Add(mo[("F", c, j), seq[j]] == 1)
                for j in range(q):
                    m.Add(mo[("L", c, j), seq[len(seq) - q + j]] == 1)
        if late is not None:
            for a, ks in enumerate(self.members):
                ds = [V[k]["due"] if V[k]["due"] >= 0 else 10**9 for k in ks]
                tl = min(ht[a][1].values())
                for x in {v for v in ds if v < ub}:  # x를 넘겨 끝나는 자리에는 납기가 x보다 늦은 차와 허용된 지연 대수만큼만 올 수 있다
                    over = []
                    for sl in slots:
                        if sl[0] == "L":
                            o = m.NewBoolVar("")
                            m.Add(self.bst[sl] + cls[a][1][b] + int(tl) <= x).OnlyEnforceIf([self.y[sl, a], o.Not()])
                            m.AddImplication(o, self.y[sl, a])
                            over.append(o)
                    m.Add(sum(over) <= sum(1 for v in ds if v > x) + int(late))
        m.Minimize(z)

    def structure(self, val):
        """해의 병목 구조: 셀마다 처음·가운데(종류별 대수)·마지막."""
        name = lambda a: [self.d["models"][self.cls[a][0]], list(self.cls[a][1])]  # noqa: E731
        out = {}
        for c in self.cs:
            pick = lambda sl: next(a for a in range(len(self.cls)) if val(self.y[sl, a]))  # noqa: E731
            out[self.d["cells"][c]["id"]] = {
                "first": [dict(cls=pick(("F", c, i)), what=name(pick(("F", c, i))), start=val(self.bst["F", c, i])) for i in range(self.p)],
                "middle": {self.d["models"][k[0]]: val(self.mid[c, j]) for j, k in enumerate(self.kinds) if val(self.mid[c, j])},
                "last": [dict(cls=pick(("L", c, i)), what=name(pick(("L", c, i))), start=val(self.bst["L", c, i])) for i in range(self.q)]}
        return out


def main():
    inst, p, q, limit, workers, ub = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), float(sys.argv[4]), int(sys.argv[5]), int(sys.argv[6])
    d = load(inst)
    lb = max(makespan_lb(d)[0], cell_partition_lb(d, "MRG")[0])
    W = Window(d, p, q, ub, lb=lb)
    sv = cp_model.CpSolver()
    sv.parameters.max_time_in_seconds = limit
    sv.parameters.num_workers = workers
    t0 = time.time()
    st = sv.Solve(W.m)
    ok = st in (cp_model.OPTIMAL, cp_model.FEASIBLE)
    print(json.dumps(dict(case=os.path.basename(inst)[:-5], p=p, q=q, ub=ub, lb_old=lb, status=sv.StatusName(st), relax_obj=sv.ObjectiveValue() if ok else None,
                          bound=sv.BestObjectiveBound(), wall_s=round(time.time() - t0, 1), workers=workers)), flush=True)
    if ok and len(sys.argv) > 7:
        json.dump(W.structure(sv.Value), open(sys.argv[7], "w"), ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main()
