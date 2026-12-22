"""원래 완료시간 문제의 하한(검증 전용): 공정 종류 몇 개(기본 MRG와 FINAL)만 셀 용량·셋업을 남기고,
나머지 공정은 용량 무한(작업 + 최소 이동만 걸리는 지연), AGV·버퍼·블로킹·이동 경로 선택은 뺀 완화 문제를 CP-SAT로 푼다.
제약을 빼기만 했으므로 완화 문제의 최적값(또는 CP-SAT가 증명한 bound)은 원래 문제 makespan의 유효한 하한이다.
사용: relax2.py <inst> <제한 초> <workers> [공정,공정] [ub]"""
import json
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from ortools.sat.python import cp_model  # noqa: E402
from bounds import cells_of, makespan_lb, min_move_into  # noqa: E402
from cello_cp import load  # noqa: E402


NOSETUP = os.environ.get("RELAX_NOSETUP") == "1"  # 1이면 셋업을 0으로(더 약하지만 풀기 쉬운 완화, 여전히 유효)


def relax(d, keep, limit, workers, ub=None, lb=None):
    V = d["vehicles"]
    m = cp_model.CpModel()
    H = int(ub) if ub else 10**7
    ends = []
    per_cell = {}
    for k, v in enumerate(V):
        f = v["flow"]
        t_prev = None  # 직전에 남긴 공정의 끝 변수
        acc = 0  # 직전 남긴 공정 끝(또는 시작 0)부터 쌓인 고정 지연
        for s, typ in enumerate(f):
            inm = int(min_move_into(d, typ, None if s == 0 else f[s - 1]))
            w = int(v["work"][s])
            if typ not in keep:
                acc += inm + w
                continue
            acc += inm
            st = m.NewIntVar(0, H, "")
            su = m.NewIntVar(0, 10**5, "")
            en = m.NewIntVar(0, H, "")
            m.Add(st >= (acc if t_prev is None else 0))
            if t_prev is not None:
                m.Add(st >= t_prev + acc)
            m.Add(en == st + su + w)
            lits = []
            for c in cells_of(d, typ):
                x = m.NewBoolVar("")
                lits.append(x)
                per_cell.setdefault(c, []).append((st, su, en, x, d["mi"][v["model"]]))
            m.AddExactlyOne(lits)
            t_prev, acc = en, 0
        e = m.NewIntVar(0, H + 10**5, "")
        m.Add(e == (t_prev if t_prev is not None else 0) + acc)
        ends.append(e)
    for c, jobs in per_cell.items():
        S = d["cells"][c]["setup"]
        m.AddNoOverlap([m.NewOptionalIntervalVar(st, m.NewIntVar(0, H, ""), en, x, "") for st, su, en, x, _ in jobs])
        if NOSETUP or not any(x for r in S for x in r):
            for st, su, en, x, _ in jobs:
                m.Add(su == 0)
            continue
        arcs = [(0, 0, m.NewBoolVar(""))]
        for i, (sti, sui, eni, xi, mi_) in enumerate(jobs):
            arcs.append((i + 1, i + 1, xi.Not()))
            f0 = m.NewBoolVar("")
            arcs.append((0, i + 1, f0))
            m.Add(sui == 0).OnlyEnforceIf(f0)
            arcs.append((i + 1, 0, m.NewBoolVar("")))
            for j, (stj, suj, enj, xj, mj) in enumerate(jobs):
                if i == j:
                    continue
                l = m.NewBoolVar("")
                arcs.append((i + 1, j + 1, l))
                m.Add(stj >= eni).OnlyEnforceIf(l)
                m.Add(suj == int(S[mi_][mj])).OnlyEnforceIf(l)
        m.AddCircuit(arcs)
    z = m.NewIntVar(0, H + 10**5, "")
    m.AddMaxEquality(z, ends)
    if lb is not None:
        m.Add(z >= int(lb))
    m.Minimize(z)
    sv = cp_model.CpSolver()
    sv.parameters.max_time_in_seconds = limit
    sv.parameters.num_workers = workers
    t0 = time.time()
    st = sv.Solve(m)
    return sv.StatusName(st), (sv.ObjectiveValue() if st in (2, 4) else None), sv.BestObjectiveBound(), round(time.time() - t0, 1)


if __name__ == "__main__":
    inst, limit, workers = sys.argv[1], float(sys.argv[2]), int(sys.argv[3])
    keep = set(sys.argv[4].split(",")) if len(sys.argv) > 4 else {"MRG", "FINAL"}
    ub = float(sys.argv[5]) if len(sys.argv) > 5 else None
    d = load(inst)
    lb0, _ = makespan_lb(d)
    stt, obj, bd, wall = relax(d, keep, limit, workers, ub=ub, lb=lb0)
    print(json.dumps(dict(inst=os.path.basename(inst), keep=sorted(keep), lb_comb=lb0, status=stt, relax_obj=obj, relax_bound=bd,
                          lb_new=max(lb0, int(-(-bd // 1))), wall=wall)))
