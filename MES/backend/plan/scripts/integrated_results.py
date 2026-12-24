"""통합 비교의 원시 JSONL을 읽어 시나리오별 비교표와 요약을 계산한다. 표준 라이브러리만 쓴다.

형식은 results/integrated/FORMAT.md에 있다. 파생값은 모두 여기서 계산하고, 하한이나 해가 서로 모순이면 멈춘다.
문제 M은 완료시간만 줄이는 문제, 문제 D는 지연 대수와 총 지연을 v0.5 이하로 묶은 문제다. 둘의 Gap은 섞지 않는다.
"""
import json
import os
import statistics
from collections import defaultdict
from pathlib import Path

CELLO = os.environ.get("CELLO_VERSION", "v0.6")  # 비교할 알고리즘 버전
GAPS = {"exact": "Exact Gap", "best": "Best-Known Gap", "bound": "Lower-Bound Gap"}


def read(paths):
    scenarios, runs = {}, []
    for path in paths:
        for number, line in enumerate(Path(path).read_text(encoding="utf-8").splitlines(), 1):
            if not line.strip():
                continue
            row = json.loads(line)
            if "method" in row:
                runs.append({**row, "source": f"{Path(path).name}:{number}"})
            else:
                scenarios[row["scenario_id"]] = row
    return scenarios, runs


def median(value):
    return statistics.median(value) if isinstance(value, list) else value


def ratio(value, base):
    return None if value is None or not base else (value / base - 1) * 100


def usable(run):
    """해로 셀 수 있는 실행: 모든 차를 완료했고 위반과 검사 오류가 없다."""
    return bool(run and run.get("makespan_sec") is not None and run.get("completed", run.get("vehicles")) == run.get("vehicles")
                and not run.get("violations") and not run.get("verifier_errors"))


def late(run):
    return run.get("late_count"), run.get("total_tardiness_sec")


def keeps_due(run, base):
    values = (*late(run), *late(base)) if run and base else (None,)
    return None if None in values else late(run)[0] <= late(base)[0] and late(run)[1] <= late(base)[1]


def optimality(cello, base, exact, bounds, problem):
    """한 문제의 하한, 최선 해, 증명 상태와 세 가지 Gap. D의 하한은 M에 쓰지 않는다."""
    allowed = {"M"} if problem == "M" else {"M", "D"}
    lower = [run["lower_bound_sec"] for run in bounds + exact if run["problem"] in allowed and run.get("lower_bound_sec") is not None]
    solved = [run for run in exact if usable(run) and (problem == "M" or run["problem"] == "D" or keeps_due(run, base))]
    own = [run for run in exact if run["problem"] == problem]
    fits = usable(cello) and (problem == "M" or keeps_due(cello, base) is True)
    out = {"lower": max(lower) if lower else None, "solver_best": min((run["makespan_sec"] for run in solved), default=None),
           "runs": own, "cello_fits": fits}
    known = [run["makespan_sec"] for run in solved] + ([cello["makespan_sec"]] if fits else [])
    known += [base["makespan_sec"]] if usable(base) else []
    out["best"] = min(known) if known else None
    if out["best"] is not None and out["lower"] is not None and out["lower"] > out["best"]:
        raise SystemExit(f"하한 {out['lower']}이 실행 가능한 해 {out['best']}보다 큽니다: {(cello or base)['scenario_id']} 문제 {problem}")
    optimal = [run["makespan_sec"] for run in own if run.get("solver_status") == "OPTIMAL" and usable(run)]
    if optimal and min(optimal) != out["best"]:
        raise SystemExit(f"OPTIMAL {min(optimal)}보다 좋은 해 {out['best']}가 있습니다: {(cello or base)['scenario_id']} 문제 {problem}")
    matched = out["best"] is not None and out["best"] == out["lower"]
    out["proof"] = "OPTIMAL" if optimal else "하한 일치" if matched else "미증명" if own else "실행 안 함"
    out["optimum"] = out["best"] if optimal or matched else None
    if optimal:
        out["lower"] = out["best"]
    value = cello["makespan_sec"] if fits else None
    out["exact"], out["best_gap"], out["bound"] = ratio(value, out["optimum"]), ratio(value, out["solver_best"]), ratio(value, out["lower"])
    first = min((run for run in own if usable(run)), key=lambda run: run["makespan_sec"], default=None)
    out["found_sec"] = first.get("best_found_sec") if first else None
    out["wall_sec"] = max((run["wall_sec"] for run in own if run.get("wall_sec") is not None), default=None)
    out["status"] = ", ".join(sorted({run.get("solver_status") or "미기록" for run in own}))
    return out


def table(scenarios, runs):
    """시나리오마다 한 행. 결과가 없는 시나리오도 남긴다."""
    groups = defaultdict(list)
    for run in runs:
        groups[run["scenario_id"]].append(run)
    unknown = set(groups) - set(scenarios)
    if unknown:
        raise SystemExit(f"목록에 없는 시나리오: {sorted(unknown)[:5]}")
    rows = []
    for name, info in scenarios.items():
        group = groups[name]
        for run in group:
            if run.get("input_hash") != info["input_hash"]:
                raise SystemExit(f"입력 해시가 다릅니다: {run['source']}")
        pick = {}
        for run in group:
            if run["method"] in ("CP-SAT", "LB"):
                continue
            key = run["method"], run["strategy"]
            if key in pick:
                raise SystemExit(f"같은 실행이 두 번 있습니다: {name} {key} {run['source']}")
            pick[key] = run
        exact = [run for run in group if run["method"] == "CP-SAT"]
        bounds = [run for run in group if run["method"] == "LB"]
        fifo, base, cello = pick.get(("FIFO", "FIFO")), pick.get(("v0.5", "MAKESPAN")), pick.get((CELLO, "MAKESPAN"))
        rows.append({"id": name, "info": info, "fifo": fifo, "base": base, "cello": cello, "pick": pick, "keeps_due": keeps_due(cello, base),
                     "gain": -ratio(cello["makespan_sec"], fifo["makespan_sec"]) if usable(fifo) and usable(cello) else None,
                     **{problem: optimality(cello, base, exact, bounds, problem) for problem in "MD"}})
    return rows


def uph(run):
    return run["completed"] / run["makespan_sec"] * 3600 if usable(run) else None


def stats(values):
    values = [value for value in values if value is not None]
    if not values:
        return None
    return {"n": len(values), "mean": statistics.mean(values), "median": statistics.median(values), "min": min(values), "max": max(values)}
