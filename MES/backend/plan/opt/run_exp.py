"""v0.5 최적성 실험 실행기. 한 줄 = 실행 하나인 JSONL을 쓴다(성과 관리 record_experiment.py import 형식 + 하한·상한 필드).

사용: python3 run_exp.py <출력 JSONL> <원시 폴더> <규칙 결과 폴더> <시나리오 폴더> <정규화 입력 폴더> <목적,...> <시나리오,...>
 - 규칙 결과 폴더: ExportPlans 출력(<tag>.kpi.json, plan_<tag>.json, tag = <시나리오>__<0.3|0.4>__<전략>)
 - 목적: makespan, setup
"""
import datetime
import json
import os
import platform
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ortools  # noqa: E402
from ortools.sat.python import cp_model  # noqa: E402

from bounds import makespan_lb, setup_total_lb  # noqa: E402
from cello_cp import Model, horizon, load, parse_events, to_events  # noqa: E402

STRATS = ["FIFO", "MAKESPAN", "SLACK", "SETUP", "BALANCE"]
KPI_OF = {"makespan": "makespanSec", "setup": "setupTotalSec"}
COND = ["--agv", "12", "--buffer", "3"]
WORKERS = 8


def limit_for(n):
    return 60 if n <= 10 else 90 if n <= 16 else 120 if n <= 30 else 300


def git_commit():
    here = os.path.dirname(os.path.abspath(__file__))
    try:
        return subprocess.run(["git", "-C", here, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    except Exception:
        return ""


def main():
    out, raw, rules, td, inst_dir, objs, scs = sys.argv[1:8]
    os.makedirs(raw, exist_ok=True)
    cp = os.environ.get("CELLO_CP", "/tmp/oo")
    env = f"container-{os.cpu_count()}vcpu-ortools{ortools.__version__}-py{platform.python_version()}-w{WORKERS}"
    commit = git_commit()
    f = open(out, "a", encoding="utf-8")

    def emit(row):
        row.setdefault("measured_at", datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"))
        row.setdefault("git_commit", commit)
        row.setdefault("environment_id", env)
        f.write(json.dumps(row, ensure_ascii=False) + "\n")
        f.flush()

    for sc in scs.split(","):
        inst = os.path.join(inst_dir, sc + ".json")
        d = load(inst)
        n = len(d["vehicles"])
        rk = {}
        for v in ("0.3", "0.4"):
            for s in STRATS:
                tag = f"{sc}__{v}__{s}"
                k = json.load(open(os.path.join(rules, tag + ".kpi.json"), encoding="utf-8"))
                rk[v, s] = k
                emit(dict(algorithm_version="v" + v, engine="java-plansim", method="rule", strategy=s,
                          rule_set_version=v + ".0-draft", config_id="default", scenario_id=sc, vehicles=n,
                          dataset_split="opt-study", execution_status="OK", evidence_type="재현",
                          metrics={key: k[key] for key in ("makespanSec", "setupTotalSec", "setupCount", "lateCount",
                                                             "totalTardinessSec", "minSlackSec", "cellUtilSpreadPct", "computeMillis")}))
        mlb, parts = makespan_lb(d)
        slb = setup_total_lb(d)
        for obj in objs.split(","):
            key = KPI_OF[obj]
            best_v, best_s = min(rk, key=lambda vs: (rk[vs][key], vs))
            ub_rule = rk[best_v, best_s][key]
            lb = mlb if obj == "makespan" else slb
            # makespan: 수평선 = 가장 좋은 규칙 해의 완료시간(최적해를 자르지 않음). setup: 안전 수평선(완료시간 제한 없음)
            H = int(ub_rule) if obj == "makespan" else horizon(d)
            t0 = time.time()
            M = Model(d, H=H)
            M.objective(obj, lb=lb)
            M.hint(parse_events(d, os.path.join(rules, f"plan_{sc}__{best_v}__{best_s}.json")))
            sv = cp_model.CpSolver()
            lim = limit_for(n)
            sv.parameters.max_time_in_seconds = lim
            sv.parameters.num_workers = WORKERS
            st = sv.Solve(M.m)
            wall = time.time() - t0
            status = sv.StatusName(st)
            row = dict(algorithm_version="v0.5-opt", engine="cp-sat", method="exact-cp", strategy="OPT-" + obj.upper(),
                       rule_set_version="", config_id=f"cp-{obj}-H{'ub' if obj == 'makespan' else 'safe'}", scenario_id=sc,
                       vehicles=n, dataset_split="opt-study", solver_status=status, optimality_proven=status == "OPTIMAL",
                       objective=obj, time_limit_sec=lim, wall_sec=round(wall, 2), num_workers=WORKERS,
                       lower_bound=sv.BestObjectiveBound(), combinatorial_lb=lb, lb_parts=parts if obj == "makespan" else {"setup": slb},
                       hint=f"{best_v}/{best_s}", best_rule_value=ub_rule, horizon=H,
                       relaxed_constraints=["releaseAt(전략 모드 PlanSim도 무시)"],
                       note="모델 하한은 PlanSim 규칙 일정 전체의 완화 하한. 수평선이 규칙 해 값이면 그보다 나쁜 해만 자른다.")
            if st in (cp_model.OPTIMAL, cp_model.FEASIBLE):
                row["upper_bound"] = sv.ObjectiveValue()
                evp = os.path.join(raw, f"cp_{sc}__{obj}.events.json")
                json.dump(to_events(M, sv), open(evp, "w", encoding="utf-8"))
                chk = subprocess.run(["java", "-cp", cp, "cello.plan.CheckPlan", os.path.join(td, sc), evp, *COND,
                                      "--map", os.path.join(td, "map_hong_factoryrun"), "--speed", "40"],
                                     capture_output=True, text=True)
                line = [x for x in chk.stdout.splitlines() if x.startswith("{")]
                if line:
                    c = json.loads(line[-1])
                    row["violations"] = len(c["violations"])
                    row["metrics"] = {k2: c["kpi"][k2] for k2 in ("makespanSec", "setupTotalSec", "setupCount", "lateCount",
                                                                  "totalTardinessSec", "minSlackSec", "cellUtilSpreadPct")}
                    row["metrics"]["computeMillis"] = round(wall * 1000)
                    row["validation_status"] = "Validator 통과" if not c["violations"] else "위반 있음"
                    row["evidence_type"] = "재현"
                row["events_file"] = os.path.basename(evp)
            emit(row)
            print(sc, obj, status, row.get("upper_bound"), row["lower_bound"], ub_rule, round(wall, 1), flush=True)


if __name__ == "__main__":
    main()
