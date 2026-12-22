"""오프라인 상한 측정: 정확 모델(cello_cp)에서 '지연 대수 <= v0.5, 총 지연 <= v0.5'를 제약으로 두고 완료시간을 최소화한다(v0.5 해를 초기해로).
결과 해는 사건 파일로 바꿔 Java CheckPlan으로 다시 확인한다. 사용: cp_due_makespan.py <inst> <v0.5 사건> <v0.5 kpi> <제한 초> <workers> <사건 출력>"""
import json
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from ortools.sat.python import cp_model  # noqa: E402
from bounds import makespan_lb  # noqa: E402
from cello_cp import Model, load, parse_events, to_events  # noqa: E402

inst, ev, kpi, limit, workers, out = sys.argv[1:7]
d = load(inst)
V = d["vehicles"]
k = json.load(open(kpi))
L05, T05, C05 = int(k["lateCount"]), float(k["totalTardinessSec"]), int(k["makespanSec"])
lb, _ = makespan_lb(d)
M = Model(d, H=C05)
M.objective("makespan", lb=lb, ub=C05)
m = M.m
ts, ls = [], []
for i, v in enumerate(V):
    if v["due"] < 0:
        continue
    t = m.NewIntVar(0, M.H, "")
    m.Add(t >= M.comp[i] - int(v["due"]))
    ts.append(t)
    b = m.NewBoolVar("")
    m.Add(M.comp[i] <= int(v["due"])).OnlyEnforceIf(b.Not())
    ls.append(b)
if ts:
    m.Add(sum(ts) <= int(T05))
    m.Add(sum(ls) <= L05)
M.hint(parse_events(d, ev))
sv = cp_model.CpSolver()
sv.parameters.max_time_in_seconds = float(limit)
sv.parameters.num_workers = int(workers)
t0 = time.time()
st = sv.Solve(m)
r = dict(case=os.path.basename(inst).replace(".json", ""), status=sv.StatusName(st), v05=C05, late05=L05, tard05=T05, lb=lb,
         obj=sv.ObjectiveValue() if st in (cp_model.OPTIMAL, cp_model.FEASIBLE) else None, bound=sv.BestObjectiveBound(), wall=round(time.time() - t0, 1))
if r["obj"] is not None:
    json.dump(to_events(M, sv), open(out, "w", encoding="utf-8"))
print(json.dumps(r), flush=True)
