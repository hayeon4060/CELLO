"""오프라인 장시간 정확 모델(검증 전용): cp_due_makespan.py와 같은 모델·제약·초기해·workers에 제한시간만 늘리고,
해가 좋아질 때마다(시각, 완료시간, 지연 대수, 총 지연)와 로그의 증명 하한 변화를 남겨 체크포인트 시각별 값을 만든다.
사용: cp_due_long.py <inst> <v0.5 사건> <v0.5 kpi> <제한 초> <workers> <출력 접두어> [lean]
lean을 주면 cello_cp의 축소 모델(최적값 동일)을 쓴다."""
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from ortools.sat.python import cp_model  # noqa: E402
from bounds import makespan_lb  # noqa: E402
from cello_cp import Model, load, parse_events, to_events  # noqa: E402

inst, ev, kpi, limit, workers, out = sys.argv[1:7]
lean = "lean" in sys.argv[7:]
d = load(inst)
V = d["vehicles"]
k = json.load(open(kpi))
L05, T05, C05 = int(k["lateCount"]), float(k["totalTardinessSec"]), int(k["makespanSec"])
lb, _ = makespan_lb(d)
M = Model(d, H=C05, lean=lean)
M.objective("makespan", lb=lb, ub=C05)
m = M.m
tv, lv = [], []
for i, v in enumerate(V):
    if v["due"] < 0:
        continue
    t = m.NewIntVar(0, M.H, "")
    m.Add(t >= M.comp[i] - int(v["due"]))
    tv.append(t)
    b = m.NewBoolVar("")
    m.Add(M.comp[i] <= int(v["due"])).OnlyEnforceIf(b.Not())
    lv.append(b)
if tv:
    m.Add(sum(tv) <= int(T05))
    m.Add(sum(lv) <= L05)
M.hint(parse_events(d, ev))

sols, bounds = [], []
t0 = time.time()


class CB(cp_model.CpSolverSolutionCallback):
    def __init__(self):
        super().__init__()

    def on_solution_callback(self):
        late = sum(1 for i, x in enumerate(V) if x["due"] >= 0 and self.Value(M.comp[i]) > x["due"])
        tard = sum(max(0, self.Value(M.comp[i]) - x["due"]) for x_i, x in enumerate(V) for i in [x_i] if x["due"] >= 0)
        sols.append(dict(t=round(time.time() - t0, 1), makespan=self.ObjectiveValue(), bound=self.BestObjectiveBound(), late=late, tard=tard))


pat = re.compile(r"next:\[(\d+),")


def logcb(line):
    mm = pat.search(line)
    if mm:
        bounds.append((round(time.time() - t0, 1), int(mm.group(1))))


sv = cp_model.CpSolver()
sv.parameters.max_time_in_seconds = float(limit)
sv.parameters.num_workers = int(workers)
sv.parameters.log_search_progress = True
sv.parameters.log_to_stdout = False
sv.log_callback = logcb
st = sv.Solve(m, CB())
wall = round(time.time() - t0, 1)
res = dict(case=os.path.basename(inst).replace(".json", ""), status=sv.StatusName(st), wall_s=wall, limit_s=float(limit), workers=int(workers), lean=lean,
           v05=dict(makespan=C05, late=L05, tard=T05), lb_comb=lb, best=sv.ObjectiveValue() if st in (2, 4) else None, bound=sv.BestObjectiveBound(),
           branches=sv.NumBranches(), conflicts=sv.NumConflicts(), solutions=sols, bound_trace=bounds)
json.dump(res, open(out + ".json", "w"), ensure_ascii=False)
if st in (2, 4):
    json.dump(to_events(M, sv), open(out + ".events.json", "w"), ensure_ascii=False)
print(json.dumps({x: res[x] for x in ("case", "status", "wall_s", "best", "bound")}), flush=True)
