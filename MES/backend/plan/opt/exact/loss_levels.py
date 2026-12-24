"""v0.5 일정의 손실을 결정 종류별로 나눈다(문제 D, 검증 전용).

v0.5의 결정을 일부 고정한 전체 모델을 단계별로 풀어 완료시간 차이를 본다. 아래로 갈수록 고정을 푼다.
  timing : 모든 공정의 셀과 순서를 고정, 시각만 자유
  other  : 병목(MRG)의 셀과 순서만 고정, 투입과 다른 공정은 자유
  order  : 병목 셀마다 맡는 차 종류와 대수만 고정, 순서는 자유
전체 모델의 최적값은 cp_due_long.py 결과를 쓴다. 고정한 문제의 OPTIMAL은 그 고정 안에서의 최적이지 전역 최적이 아니다.
고정을 푸는 차례에 따라 몫이 달라질 수 있으므로 "이 차례로 풀었을 때의 몫"으로만 읽는다.
사용: python3 loss_levels.py <정규화 입력> <기준 일정 사건> <v0.5 kpi> <제한 초> <workers> <출력 JSON>
"""
import collections
import json
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from ortools.sat.python import cp_model  # noqa: E402

from bounds import makespan_lb  # noqa: E402
from cello_cp import Model, load, parse_events, to_events  # noqa: E402
from guided import due_limits  # noqa: E402

T = "MRG"


def solve(d, sched, kpi, level, ub, lb, limit, workers):
    V, C = d["vehicles"], d["cells"]
    M = Model(d, H=ub, lean=True)
    m = M.m
    M.objective("makespan", lb=lb, ub=ub)
    due_limits(d, M, kpi)
    s = M.relabel(sched)  # 똑같은 차량끼리 이름만 바꾼다(일정은 그대로)
    if level == "order":
        cls = {k: i for i, g in enumerate(M.twins()) for k in g}
        n, xs = collections.Counter(), collections.defaultdict(list)
        for (k, q), v in s.items():
            if C[v["cell"]]["type"] == T:
                key = cls.get(k, ("혼자", k))
                n[key, v["cell"]] += 1
                for c in range(len(C)):
                    if (k, q, c) in M.x:
                        xs[key, c].append(M.x[k, q, c])
        for key, x in xs.items():
            m.Add(sum(x) == n[key])
    else:
        for c in range(len(C)):
            if level == "other" and C[c]["type"] != T:
                continue
            ops = sorted((v["st"], k, q) for (k, q), v in s.items() if v["cell"] == c)
            for _, k, q in ops:
                m.Add(M.x[k, q, c] == 1)
            for (_, *a), (_, *b) in zip(ops, ops[1:]):
                m.Add(M.st[tuple(b)] >= M.lv[tuple(a)])
    M.hint(sched)
    sv = cp_model.CpSolver()
    sv.parameters.max_time_in_seconds = limit
    sv.parameters.num_workers = workers
    st = sv.Solve(m)
    ok = st in (cp_model.OPTIMAL, cp_model.FEASIBLE)
    return dict(status=sv.StatusName(st), best=int(sv.ObjectiveValue()) if ok else None, bound=int(sv.BestObjectiveBound()),
                wall_s=round(sv.WallTime(), 1)), to_events(M, sv) if ok else None


def main():
    inst, ev, kpi, limit, workers, out = sys.argv[1:7]
    d, kpi = load(inst), json.load(open(kpi))
    sched, lb, ub = parse_events(d, ev), int(makespan_lb(d)[0]), int(kpi["makespanSec"])
    res = dict(case=os.path.basename(inst)[:-5], problem="D", base=ub, late=kpi["lateCount"], tard=kpi["totalTardinessSec"], levels={})
    for lv in ("timing", "other", "order"):
        r, e = solve(d, sched, kpi, lv, ub, lb, float(limit), int(workers))
        res["levels"][lv] = r
        if e:
            json.dump(e, open(out.replace(".json", f".{lv}.events.json"), "w"), ensure_ascii=False)
    json.dump(res, open(out, "w"), ensure_ascii=False)
    print(json.dumps(res, ensure_ascii=False), flush=True)


if __name__ == "__main__":
    main()
