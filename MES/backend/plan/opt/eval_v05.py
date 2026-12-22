"""v0.5 MAKESPAN 평가: 시나리오마다 FIFO·v0.4 MAKESPAN·v0.5 MAKESPAN(Java PlanSim)과 완료시간 하한(bounds.py)을 비교해 JSONL로 남긴다.
사용: python3 eval_v05.py <출력 JSONL> <시나리오 폴더> <작업 폴더> <집합 이름> <시나리오,...>
Gap = (값 − 하한) / 하한. 하한은 bounds.makespan_lb(유효 하한). Java 예측 시뮬레이터 값이며 Unreal 실행 성과가 아니다."""
import datetime
import json
import os
import platform
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PLAN = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from bounds import makespan_lb  # noqa: E402
from cello_cp import load  # noqa: E402

SPECS = [("FIFO", "0.4.0-draft"), ("MAKESPAN", "0.4.0-draft"), ("MAKESPAN", "0.5.0-draft"), ("SETUP", "0.4.0-draft"), ("SLACK", "0.4.0-draft"), ("BALANCE", "0.4.0-draft")]
KEYS = ("makespanSec", "setupTotalSec", "setupCount", "lateCount", "totalTardinessSec", "minSlackSec", "cellUtilSpreadPct", "computeMillis")


def main():
    out, td, work, split, scs = sys.argv[1:6]
    scs = scs.split(",")
    cp = os.environ.get("CELLO_CP", os.path.join(PLAN, "out"))
    os.makedirs(work, exist_ok=True)
    commit = subprocess.run(["git", "-C", HERE, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    dirty = bool(subprocess.run(["git", "-C", HERE, "status", "--porcelain", "--", os.path.join(PLAN, "src")], capture_output=True, text=True).stdout.strip())
    cases = [{"tag": f"{sc}__{s}__{v[:3]}", "scenario": sc, "spec": {"strategyId": s, "ruleSetVersion": v, "params": {}}} for sc in scs for s, v in SPECS]
    cf = os.path.join(work, "cases.json")
    json.dump({"conditions": {"agv": 12, "buffer": 3, "map": "map_hong_factoryrun", "speedCmPerSec": 40}, "cases": cases}, open(cf, "w"))
    r = subprocess.run(["java", "-cp", cp, "cello.plan.ExportPlans", cf, td, os.path.join(work, "plans")], cwd=PLAN, capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stderr[-2000:])
    env = f"container-{os.cpu_count()}vcpu-py{platform.python_version()}"
    f = open(out, "a", encoding="utf-8")
    for sc in scs:
        inst = os.path.join(work, sc + ".inst.json")
        subprocess.run(["java", "-cp", cp, "cello.plan.ExportInstance", os.path.join(td, sc), inst, "--agv", "12", "--buffer", "3",
                        "--map", os.path.join(td, "map_hong_factoryrun"), "--speed", "40"], capture_output=True, check=True)
        d = load(inst)
        lb, parts = makespan_lb(d)
        row_lb = dict(measured_at=datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"), git_commit=commit + ("-dirty" if dirty else ""),
                      algorithm_version="v0.5-opt", engine="bounds", method="combinatorial-lb", strategy="LB-MAKESPAN", rule_set_version="",
                      config_id="bounds-makespan", scenario_id=sc, vehicles=len(d["vehicles"]), dataset_split=split, environment_id=env,
                      solver_status="BOUND", optimality_proven=False, objective="makespan", lower_bound=lb, lb_parts=parts,
                      evidence_type="재현", note="유효 하한(증명 가능한 완화). 해가 아님.")
        f.write(json.dumps(row_lb, ensure_ascii=False) + "\n")
        for s, v in SPECS:
            k = json.load(open(os.path.join(work, "plans", f"{sc}__{s}__{v[:3]}.kpi.json"), encoding="utf-8"))
            row = dict(measured_at=row_lb["measured_at"], git_commit=row_lb["git_commit"], algorithm_version="v" + v[:3], engine="java-plansim",
                       method="rule", strategy=s, rule_set_version=v, config_id="default", scenario_id=sc, vehicles=len(d["vehicles"]),
                       dataset_split=split, environment_id=env, execution_status="OK" if k["finished"] else "UNFINISHED",
                       metrics={x: k[x] for x in KEYS}, makespan_lb=lb, makespan_gap_pct=round(100 * (k["makespanSec"] - lb) / lb, 3),
                       evidence_type="재현", validation_status="Validator 통과(ExportPlans가 위반 시 중단)")
            f.write(json.dumps(row, ensure_ascii=False) + "\n")
        f.flush()
        print(sc, lb, *[f"{s}{v[:3]}={json.load(open(os.path.join(work, 'plans', f'{sc}__{s}__{v[:3]}.kpi.json')))['makespanSec']:.0f}" for s, v in SPECS[:3]], flush=True)


if __name__ == "__main__":
    main()
