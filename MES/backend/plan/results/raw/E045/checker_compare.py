"""같은 일정과 시간을 고의로 틀리게 바꾼 일정을 두 검사기에 넣어 오류 수를 비교한다(E045).

기존 검사기는 Java CheckPlan(Validator), 새 검사기는 opt/exact/verify_schedule.py다. 둘 다 exp/exact-engine 0a5b7b2의 것을 쓴다.
사용: python3 checker_compare.py <0a5b7b2의 plan 폴더(out에 컴파일)> <시나리오와 map_hong_factoryrun을 모은 폴더> <작업 폴더> <결과 JSONL>
"""
import copy
import glob
import json
import os
import subprocess
import sys

STRATEGIES = ["FIFO", "MAKESPAN", "SLACK", "SETUP", "BALANCE"]


def halve(events):
    for e in events:
        e["t"] /= 2
        if "durationSec" in e:
            e["durationSec"] /= 2


def setup_one(events):
    for e in events:
        if e["kind"] == "vehicle.setup":
            e["durationSec"] = 1


def last_work_short(events):
    """마지막 차의 최종 작업만 60초 일찍 끝낸다."""
    end = max(e["t"] for e in events if e["kind"] == "vehicle.completed")
    for e in events:
        if e["t"] >= end:
            e["t"] -= 60


CHANGES = {"원본": None, "모든 시각 절반": halve, "셋업 1초": setup_one, "마지막 작업 60초 단축": last_work_short}


def main(plan, data, work, result):
    sys.path.insert(0, os.path.join(plan, "opt", "exact"))
    from verify_schedule import verify

    options = ["--agv", "12", "--buffer", "3", "--map", os.path.join(data, "map_hong_factoryrun"), "--speed", "40"]
    java = lambda name, *args: subprocess.run(["java", "-cp", os.path.join(plan, "out"), "cello.plan." + name, *args],
                                              check=False, capture_output=True, text=True)
    scenarios = sorted(d for d in os.listdir(data) if os.path.exists(os.path.join(data, d, "workorder.json")))
    os.makedirs(work, exist_ok=True)
    cases = [{"tag": f"{s}__{k}", "scenario": s, "spec": {"strategyId": k, "ruleSetVersion": "0.5.0-draft"}}
             for s in scenarios for k in STRATEGIES]
    with open(os.path.join(work, "cases.json"), "w", encoding="utf-8") as f:
        json.dump({"conditions": {"agv": 12, "buffer": 3, "map": "map_hong_factoryrun", "speedCmPerSec": 40}, "cases": cases}, f)
    done = java("ExportPlans", os.path.join(work, "cases.json"), data, work)
    if done.returncode:
        raise SystemExit(done.stderr)
    todo = [(c["scenario"], c["spec"]["strategyId"], os.path.join(work, f"plan_{c['tag']}.json"), ["원본"]) for c in cases]
    for path in sorted(glob.glob(os.path.join(plan, "results/v0.6/raw/cp_due_1800_dev4/*.events.json"))):
        todo.append((os.path.basename(path).split(".")[0], "CP-1800", path, list(CHANGES)))
    for path in sorted(glob.glob(os.path.join(plan, "results/exact/raw/cp300_events/*.events.json"))):
        name, model = os.path.basename(path).split(".")[:2]
        todo.append((name, "CP-300-" + model, path, list(CHANGES)))

    with open(result, "w", encoding="utf-8") as out:
        for scenario, source, path, changes in todo:
            instance = os.path.join(work, scenario + ".instance.json")
            if not os.path.exists(instance):
                java("ExportInstance", os.path.join(data, scenario), instance, *options)
            with open(instance, encoding="utf-8") as f:
                inst = json.load(f)
            with open(path, encoding="utf-8") as f:
                doc = json.load(f)
            for change in changes:
                changed = copy.deepcopy(doc)
                if CHANGES[change]:
                    CHANGES[change](changed["events"])
                target = os.path.join(work, "changed.json")
                with open(target, "w", encoding="utf-8") as f:
                    json.dump(changed, f, ensure_ascii=False)
                old = json.loads(java("CheckPlan", os.path.join(data, scenario), target, *options).stdout)
                new = verify(inst, changed["events"])
                out.write(json.dumps({"scenario_id": scenario, "source": source, "change": change,
                                      "java_errors": len(old["violations"]), "time_checker_errors": len(new["errors"]),
                                      "makespan": new["makespan"], "java_makespan": old["kpi"]["makespanSec"],
                                      "first_java": old["violations"][:1], "first_time_checker": new["errors"][:1]}, ensure_ascii=False) + "\n")


if __name__ == "__main__":
    main(*sys.argv[1:])
