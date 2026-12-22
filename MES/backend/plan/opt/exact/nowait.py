"""일부러 기다리는 결정의 가치 측정(소형 전용): 정확 모델에 '의도적 대기 금지'를 단계별로 더해 최적값을 비교한다.

Java PlanSim이 하지 않는 대기는 세 가지다.
  idle     도착한 차가 있는데 셀을 비워 둔다
  hold     목표 셀에 자리가 있는데 출발을 미룬다(목표 셀은 작업이 끝날 때 정한다)
  release  AGV와 첫 공정 자리가 있는데 투입을 미룬다
hold 금지는 필요조건(출발 시각 = 작업 끝이거나, 그 시각에 목표 셀에서 누군가 떠남)만 넣은 완화라서,
금지 모델의 최적값은 '대기 없는 일정'의 최적값 이하다. release 금지는 차량 수가 첫 공정 자리와 AGV 이하일 때만 쓴다(전부 0초 투입).
hold0은 막힌 출발까지 금지해 더 엄격하다. 이 해가 금지 전 최적값과 같으면 대기 없이도 전역 최적에 닿는다는 증명이 된다.
사용: python3 nowait.py <정규화 입력> <금지 목록 idle,hold(또는 hold0),release 또는 none> <제한 초> <workers> [고정할 규칙 사건 JSON]
"""
import json
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from ortools.sat.python import cp_model  # noqa: E402

from cello_cp import Model, load, mv, parse_events  # noqa: E402


def forbid(M, bans):
    d, m, V, C = M.d, M.m, M.d["vehicles"], M.d["cells"]
    on = {c: [(k, s) for (k, s, cc) in M.x if cc == c] for c in range(len(C))}
    if "release" in bans:
        first = V[0]["flow"][0]
        assert all(v["flow"][0] == first for v in V)
        assert len(V) <= min(d["agvCount"], sum(c["capacity"] for c in C if c["type"] == first))
        for k in range(len(V)):
            m.Add(M.dep[k, 0] == 0)
    if "hold0" in bans:  # 출발을 전혀 미루지 않음. PlanSim보다 엄격해서 이 모델의 해는 항상 '대기 없는 일정'이다
        for k, v in enumerate(V):
            for s in range(1, len(v["flow"])):
                m.Add(M.dep[k, s] == M.we[k, s - 1])
    if "hold" in bans:
        for k, v in enumerate(V):
            for s in range(1, len(v["flow"])):
                now = m.NewBoolVar("")
                m.Add(M.dep[k, s] == M.we[k, s - 1]).OnlyEnforceIf(now)
                reasons = [now]
                for c in on:
                    for o in on[c]:
                        if (k, s, c) in M.x and o != (k, s):
                            b = m.NewBoolVar("")
                            m.AddImplication(b, M.x[k, s, c])
                            m.AddImplication(b, M.x[o[0], o[1], c])
                            m.Add(M.lv[o] == M.dep[k, s]).OnlyEnforceIf(b)
                            reasons.append(b)
                m.AddBoolOr(reasons)
    if "idle" in bans:
        arr = {}
        for (k, s) in M.dep:
            arr[k, s] = m.NewIntVar(0, M.H, "")
            cs = [c for c in on if (k, s, c) in M.x]
            for c in cs:
                for p in [-1] if s == 0 else [p for p in on if (k, s - 1, p) in M.x]:
                    t = mv(d, p, c)
                    if t >= 0:
                        m.Add(arr[k, s] == M.dep[k, s] + t).OnlyEnforceIf([M.x[k, s, c]] + ([] if p < 0 else [M.x[k, s - 1, p]]))
        for c in on:
            for j in on[c]:
                gap = m.NewBoolVar("")  # 셀이 빈 뒤 바로 시작하지 않음
                m.AddImplication(M.first[c, j], gap)
                for i in on[c]:
                    if i != j:
                        m.Add(M.st[j] == M.lv[i]).OnlyEnforceIf([M.arc[c, i, j], gap.Not()])
                xj = M.x[j[0], j[1], c]
                m.Add(M.st[j] == arr[j]).OnlyEnforceIf([xj, gap])
                for k in on[c]:
                    if k == j:
                        continue
                    earlier = m.NewBoolVar("")
                    m.Add(M.st[k] <= M.st[j]).OnlyEnforceIf(earlier)
                    m.Add(arr[k] >= M.st[j]).OnlyEnforceIf([xj, M.x[k[0], k[1], c], gap, earlier.Not()])


def main():
    inst, bans, limit, workers = sys.argv[1], sys.argv[2].split(","), float(sys.argv[3]), int(sys.argv[4])
    d = load(inst)
    M = Model(d)
    forbid(M, bans)
    M.objective("makespan")
    if len(sys.argv) > 5:
        M.hint(parse_events(d, sys.argv[5]), fix=True)
    sv = cp_model.CpSolver()
    sv.parameters.max_time_in_seconds = limit
    sv.parameters.num_workers = workers
    t0 = time.time()
    st = sv.Solve(M.m)
    ok = st in (cp_model.OPTIMAL, cp_model.FEASIBLE)
    print(json.dumps({"case": os.path.basename(inst)[:-5], "problem": "M", "ban": ",".join(bans), "fixed": len(sys.argv) > 5, "status": sv.StatusName(st),
                      "obj": sv.ObjectiveValue() if ok else None, "bound": sv.BestObjectiveBound(), "wall_s": round(time.time() - t0, 1), "workers": workers}), flush=True)


if __name__ == "__main__":
    main()
