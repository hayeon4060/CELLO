"""하한 도구의 유효성 시험. 실행: python3 -m unittest discover -s opt/exact (ortools 필요)

1. 병목 분할 나열(cell_bound)을 순열 전수·집합 부분합으로 따로 짠 코드와 대조한다.
2. 실제 일정의 병목 자리와 시각을 창 완화(window_bound)에 고정하면 반드시 가능해야 한다. 불가능하면 완화가 해를 잘라 내는 것이다.
"""
import itertools
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from guided import T, cells_of, run  # noqa: E402
from cell_bound import cell_partition_lb  # noqa: E402
from cello_cp import cp_model, load, parse_events  # noqa: E402
from window_bound import Window  # noqa: E402

RAW = os.path.join(HERE, "..", "..", "results", "exact", "raw")
INST = os.path.join(RAW, "guided", "common_60.instance.json")
BIG = 10**9


def brute_partitions(d, limit):
    V, C, n = d["vehicles"], d["cells"], len(d["models"])
    by = lambda t: [i for i, x in enumerate(C) if x["type"] == t]  # noqa: E731
    mv = lambda a, c: d["move"][a + 1][c + 1] if d["move"][a + 1][c + 1] >= 0 else BIG  # noqa: E731
    f, B = V[0]["flow"], by(T)
    S = C[B[0]]["setup"]
    g = {r: [v for v in V if d["mi"][v["model"]] == r] for r in range(n)}
    head = [[min(mv(-1, a) + v["work"][0] + mv(a, c) for a in by(f[0]) for v in g[r]) for r in range(n)] for c in B]
    tail = [[min(mv(c, a) + mv(a, b) + mv(b, e) + sum(v["work"][2:]) for a in by(f[2]) for b in by(f[3]) for e in by(f[4]) for v in g[r])
             for r in range(n)] for c in B]
    cost = [{}, {}]
    for z in range(1, n + 1):
        for P in itertools.combinations(range(n), z):
            for i in (0, 1):
                cost[i][P] = min(head[i][p[0]] + sum(S[a][b] for a, b in zip(p, p[1:]))
                                 + min(tail[i][p[-1]], S[p[-1]][p[0]] + tail[i][p[0]] if z > 1 and len(g[p[0]]) > 1 else BIG)
                                 for p in itertools.permutations(P))
    work = {r: [v["work"][1] for v in g[r]] for r in range(n)}
    total, sub = sum(map(sum, work.values())), {}
    for r in range(n):
        s = {(0, 0)}
        for w in work[r]:
            s |= {(a + w, c + 1) for a, c in s}
        sub[r] = {a for a, c in s if 0 < c < len(work[r])}
    out = set()
    for st in itertools.product((0, 1, 2), repeat=n):
        P, Q = tuple(r for r in range(n) if st[r] != 1), tuple(r for r in range(n) if st[r] != 0)
        if not P or not Q or cost[0][P] + cost[1][Q] + total > 2 * limit:
            continue
        sums = {0}
        for r in range(n):
            sums = {x + sum(work[r]) for x in sums} if st[r] == 0 else {x + y for x in sums for y in sub[r]} if st[r] == 2 else sums
        for w in sums:
            z = max(cost[0][P] + w, cost[1][Q] + total - w)
            if z <= limit:
                out.add((z, st, w))
    return out


class BoundTest(unittest.TestCase):
    def setUp(self):
        self.d = load(INST)

    def test_partitions_match_brute_force(self):
        ref = brute_partitions(self.d, 59416)
        self.assertEqual(ref, set(cell_partition_lb(self.d, T, below=59417)))
        self.assertEqual(74, len(ref))

    def test_real_schedules_fit_the_relaxation(self):
        d, V, cs = self.d, self.d["vehicles"], cells_of(self.d, T)
        for path in ("guided/common_60.D.events.json", "cp300_events/common_60.lean.events.json"):
            s = parse_events(d, os.path.join(RAW, path))
            cm = int(max(v["we"] for v in s.values()))
            seq = [[k for _, k in sorted((v["st"], k) for (k, q), v in s.items() if v["cell"] == c)] for c in cs]
            state = [-1] * len(d["models"])
            for i in (0, 1):
                for k in seq[i]:
                    r = d["mi"][V[k]["model"]]
                    state[r] = i if state[r] in (-1, i) else 2
            work1 = sum(V[k]["work"][1] for k in seq[0])
            z = [x[0] for x in cell_partition_lb(d, T, below=cm + 1) if x[1:] == (tuple(state), work1)]
            self.assertEqual(1, len(z), path)
            for p, q in ((1, 3), (2, 6), (3, 6)):
                W = Window(d, p, q, cm, lb=z[0], state=tuple(state), work1=work1, late=0)
                cls = {k: a for a, ks in enumerate(W.members) for k in ks}
                for i, c in enumerate(cs):
                    for sl, k in [(("F", c, j), seq[i][j]) for j in range(p)] + [(("L", c, j), seq[i][j - q]) for j in range(q)]:
                        W.m.Add(W.y[sl, cls[k]] == 1)
                        W.m.Add(W.bst[sl] == int(s[k, 1]["st"] + s[k, 1]["su"]))
                self.assertIn(run(W.m, 20, 1)[0], (cp_model.OPTIMAL, cp_model.FEASIBLE), (path, p, q))


if __name__ == "__main__":
    unittest.main()
