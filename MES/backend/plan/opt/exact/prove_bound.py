"""'완료시간이 value초보다 작은 해는 없다'는 판정을 분할별로 다시 확인하고 원시 기록을 남긴다(문제 D).

1. 하한이 value 미만인 병목 분할을 모두 나열한다(cell_bound). 여기 없는 분할은 정수 계산만으로 하한이 value 이상이다.
2. 남은 분할마다 완료시간 상한을 value - 1로 둔 창 완화가 불가능(INFEASIBLE)인지 본다. 모두 불가능하면 value는 유효한 하한이다.
모든 입력과 변수가 정수(초)이고 판정이 INFEASIBLE이므로 반올림이나 허용 오차가 끼지 않는다.
사용: python3 prove_bound.py <정규화 입력> <v0.5 kpi> <value> <workers> <출력 JSON>
"""
import hashlib
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ortools  # noqa: E402
from guided import T, cell_partition_lb, cp_model, load, run  # noqa: E402
from window_bound import Window  # noqa: E402

CONFIGS = [(2, 6, 1), (2, 6, 7), (3, 6, 1)]  # (처음 p대, 마지막 q대, 시드)


def integers(d):
    nums = [x for v in d["vehicles"] for x in list(v["work"]) + [v["due"]]] + [x for r in d["move"] for x in r]
    nums += [x for c in d["cells"] for r in c["setup"] for x in r]
    return all(float(x) == int(x) for x in nums)


def main():
    inst, kpi, value, workers, out = sys.argv[1:6]
    d, late, value = load(inst), int(json.load(open(kpi))["lateCount"]), int(value)
    t0, rows = time.time(), []
    parts = cell_partition_lb(d, T, below=value)
    for z, state, work1 in parts:
        row = dict(cell_bound=int(z), state=list(state), work1=int(work1), runs=[])
        for p, q, seed in CONFIGS:
            W = Window(d, p, q, value - 1, lb=0, state=state, work1=work1, late=late)
            r, sv = run(W.m, 120, int(workers), seed)
            row["runs"].append(dict(p=p, q=q, seed=seed, status=sv.StatusName(r), wall_s=round(sv.WallTime(), 2)))
        rows.append(row)
    ok = all(any(r["status"] == "INFEASIBLE" for r in x["runs"]) for x in rows) and all(r["status"] in ("INFEASIBLE", "UNKNOWN") for x in rows for r in x["runs"])
    res = dict(case=os.path.basename(inst), problem="D", instance_sha256=hashlib.sha256(open(inst, "rb").read()).hexdigest(), allowed_late=late,
               value=value, all_input_integers=integers(d), models=d["models"], partitions_below_value=len(parts), proven=ok, ortools=ortools.__version__,
               wall_s=round(time.time() - t0, 1), partitions=rows)
    json.dump(res, open(out, "w"), ensure_ascii=False, indent=1)
    print({k: v for k, v in res.items() if k != "partitions"})


if __name__ == "__main__":
    main()
