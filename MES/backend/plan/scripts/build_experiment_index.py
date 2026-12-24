#!/usr/bin/env python3
"""Experiment Master에서 실험 색인과 개선 전후 비교표를 만든다.

사용: python3 scripts/build_experiment_index.py [--check]
만드는 파일: docs/experiment_index.md
비교할 실험은 results/experiment_comparisons.json에 적고, 값은 모두 experiment_master.csv에서 계산한다.
--check는 파일을 쓰지 않고, 만든 결과와 다르면 1로 끝난다.
"""
import csv
import json
import statistics
import sys
from collections import defaultdict
from datetime import datetime, timedelta, timezone
from pathlib import Path

PLAN = Path(__file__).resolve().parents[1]
RESULTS = PLAN / "results"
OUTPUT = PLAN.parents[2] / "docs" / "experiment_index.md"
KIND = {
    "Java": "Java 예측", "Exact Solver": "정확 모델", "하한 계산": "하한 계산", "Unreal 코어": "코어 독립 시험",
    "Unreal FactoryRun": "실제 Unreal 실행", "모의 Unreal": "모의 서버 시험", "일정 검사기": "검사기 시험",
}
AGG = {"mean": "평균", "max": "최대", "p95": "p95", "median": "중앙값", "detected": "오류를 보고한 일정", "proven": "최적을 증명한 수"}

INTRO = """# 실험 색인과 개선 전후 비교

`MES/backend/plan/scripts/build_experiment_index.py`가 `results/experiment_master.csv`에서 만든다. 직접 고치지 않는다. 비교 대상은 `results/experiment_comparisons.json`에서 정한다.

- **검증 종류**를 섞어 비교하지 않는다. 정확 모델, Java 예측, 코어 독립 시험, 모의 서버 시험, 실제 Unreal 실행은 서로 다른 근거다.
- **검증 상태:** 검증 완료(정한 범위의 시험을 마침), 부분 검증(일부 환경이나 조건만 확인), 미검증(실제 환경에서 재지 않음), 목표 미달(정한 목표에 이르지 못함).
- 변화율은 (개선 후 - 개선 전) ÷ 개선 전이다. 짝이 있는 비교는 짝마다 구한 변화율의 평균이다.
- 전후 값은 같은 조건에서 비교할 수 있는 것만 짝을 지었다. 나빠진 경우의 수도 함께 적는다.
"""


def load():
    with open(RESULTS / "experiment_master.csv", encoding="utf-8", newline="") as file:
        rows = list(csv.DictReader(file))
    void = {row["run_id"] for row in rows if row["metric_id"] == "run_void"}
    configs = json.loads((RESULTS / "experiment_configs.json").read_text(encoding="utf-8"))
    schema = json.loads((RESULTS / "experiment_schema.json").read_text(encoding="utf-8"))["metrics"]
    compare = json.loads((RESULTS / "experiment_comparisons.json").read_text(encoding="utf-8"))
    runs = {}
    for row in rows:
        run = runs.setdefault(row["run_id"], {**row, "values": {}, "void": row["run_id"] in void})
        run["condition"] = configs["configs"].get(row["config_id"], {}).get("condition", "")
        if row["metric_id"] != "run_void" and row["metric_value"]:
            run["values"][row["metric_id"]] = float(row["metric_value"])
    return runs, configs, schema, compare


def number(value):
    if value == int(value):
        return f"{int(value):,}"
    return f"{value:,.0f}" if abs(value) >= 1000 else f"{value:,.2f}"


def span(values):
    low, high = min(values), max(values)
    return number(low) if low == high else f"{number(low)}~{number(high)}"


def short(values, limit=4):
    values = sorted(value for value in values if value)
    return ", ".join(values[:limit]) + (f" 외 {len(values) - limit}개" if len(values) > limit else "")


def limits(condition, configs):
    """조건을 기본 조건까지 따라가 제약을 한 줄로 쓴다."""
    info = {}
    while condition:
        current = configs["conditions"][condition]
        info = {**current, **info}
        condition = current.get("base", "")
    resources = f"AGV {info['agv']}, 버퍼 {info['buffer']}" if "agv" in info and "buffer" in info else ""
    extra = info.get("constraint") or info.get("injected") or info.get("change") or ""
    return resources, extra.split(". ")[0]


def proof(group):
    """최적성을 Solver가 OPTIMAL로 낸 수와, 찾은 해가 전체 문제의 증명 하한과 정확히 같은 수로 나눠 적는다."""
    solver = sum(run["optimality_proven"] == "true" for run in group)
    matched = sum(run["optimality_proven"] != "true" and run["values"].get("makespan_sec") is not None
                  and run["values"].get("makespan_sec") == run["values"].get("objective_lower_bound") for run in group)
    return f"최적 증명 {solver + matched}/{len(group)}" + (f"(OPTIMAL {solver}, 하한 일치 {matched})" if matched else "")


def index(runs, configs, compare):
    groups = defaultdict(list)
    for run in runs.values():
        groups[run["experiment_id"]].append(run)
    out = ["| 실험 | 날짜(KST) | 내용 | 검증 종류 | 버전 | 브랜치·커밋 | 주문·시나리오 | 대수 | 제약조건 | 실행 | 환경 | Solver·최적 증명 | 원시 자료 |",
           "|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
    for experiment, group in sorted(groups.items()):
        commits = {run["git_commit"][:7] for run in group}
        code = [f"{compare['branches'].get(commit, '브랜치 미기록')} {commit}" for commit in sorted(commits) if commit]
        resources, extras = set(), set()
        for condition in {run["condition"] for run in group}:
            base, extra = limits(condition, configs)
            resources.add(base)
            extras.add(extra)
        exact = [run for run in group if run["engine"] == "Exact Solver"]
        solver = "해당 없음"
        if exact:
            states = defaultdict(int)
            for run in exact:
                states[run["solver_status"]] += 1
            solver = ", ".join(f"{key} {count}" for key, count in sorted(states.items())) + f". {proof(exact)}"
        void = sum(run["void"] for run in group)
        source = sorted({run["evidence_ref"].split("#")[0].replace("MES/backend/plan/", "") for run in group})
        out.append("| " + " | ".join([
            experiment, min(day(run["measured_at"]) for run in group), configs["experiments"][experiment]["title"],
            short({KIND[run["engine"]] for run in group}), short({run["algorithm_version"] for run in group}, 6),
            "<br>".join(code) or "미기록", short({run["scenario_id"] for run in group}, 3),
            span([float(run["vehicle_count"]) for run in group]),
            "; ".join(filter(None, [short(resources, 3), short(extras, 2)])) or "미기록",
            f"{len(group):,}" + (f"(무효 {void})" if void else ""), short({run["environment_id"] for run in group}, 2),
            solver, source[0] + (f" 외 {len(source) - 1}개" if len(source) > 1 else "")]) + " |")
    return out


def day(text):
    """기록 시각(UTC)을 한국 날짜로 바꾼다. 날짜만 있으면 그대로 쓴다."""
    if "T" not in text:
        return text
    moment = datetime.fromisoformat(text.replace("Z", "+00:00"))
    return (moment.astimezone(timezone(timedelta(hours=9))) if moment.tzinfo else moment).strftime("%Y-%m-%d")


def select(runs, side):
    def match(run):
        return all((value in run[key]) if key == "config_id" else run[key] == value for key, value in side["where"].items())

    return [run for run in runs.values() if run["experiment_id"] == side["experiment"] and not run["void"]
            and match(run) and "예열, 집계에서 제외" not in run["note"]]


def aggregate(values, kind):
    values = sorted(values)
    if kind == "p95":
        return values[max(0, -(-len(values) * 95 // 100) - 1)]
    return {"mean": statistics.mean, "max": max, "median": statistics.median, "detected": sum, "proven": sum}[kind](values)


def values_of(run, metric, kind):
    if kind == "proven":
        return float(run["optimality_proven"] == "true")
    value = run["values"].get(metric)
    return float(value > 0) if kind == "detected" and value is not None else value


def pairs(before, after, keys):
    """같은 조건끼리 짝을 짓는다. 한쪽에만 있는 조건은 뺀다."""
    if not keys:
        return None
    left, right = ({tuple(run[key] for key in keys): run for run in reversed(group)} for group in (before, after))
    return [(left[key], right[key]) for key in left if key in right]


def result(runs, item, schema):
    before, after = select(runs, item["before"]), select(runs, item["after"])
    matched = pairs(before, after, item["pair_by"])
    if matched is not None:
        assert matched, item["id"]
        before, after = [a for a, _ in matched], [b for _, b in matched]
    out = []
    for spec in item["metrics"]:
        metric, kind = spec["metric"], spec["agg"]
        left = [values_of(run, metric, kind) for run in before]
        right = [values_of(run, metric, kind) for run in after]
        if matched is not None:
            both = [(a, b) for a, b in zip(left, right) if a is not None and b is not None]
        else:
            both = []
        left, right = [value for value in left if value is not None], [value for value in right if value is not None]
        if not left or not right:
            continue
        a, b = aggregate(left, kind), aggregate(right, kind)
        rate = (b - a) / a * 100 if a and spec.get("rate", True) else None
        if rate is not None and both and kind == "mean" and all(x for x, _ in both):
            rate = statistics.mean((y - x) / x * 100 for x, y in both)
        worse = ""
        if both and kind in ("mean", "max"):
            sign = 1 if spec["better"] == "min" else -1
            good = sum(sign * (y - x) < 0 for x, y in both)
            bad = sum(sign * (y - x) > 0 for x, y in both)
            worse = f"{good} / {bad} / {len(both) - good - bad}"
        unit = "개" if kind in ("detected", "proven") else schema[metric]["unit"]
        total = f" / {len(left)}개", f" / {len(right)}개"
        show = lambda value, whole: number(value) + (whole if kind in ("detected", "proven") else f" {unit}")
        spread = lambda group: f" ({span(group)})" if kind in ("mean", "median") and min(group) != max(group) else ""
        label = AGG[kind] if kind == "proven" else f"`{metric}` {AGG[kind]}"
        out.append({"label": label, "before": show(a, total[0]) + spread(left), "after": show(b, total[1]) + spread(right),
                    "change": "" if rate is None else f"{rate:+.2f}%", "worse": worse})
    return before, after, out


def comparison(runs, item, schema):
    before, after, rows = result(runs, item, schema)
    state = sorted({run["solver_status"] for run in after} - {"해당없음"})
    commit = lambda group: short({run["git_commit"][:7] for run in group}) or "미기록"
    out = [f"### {item['id']}. {item['title']}", "",
           f"- **사례:** {item['case']} / **검증 종류:** {item['kind']} / **검증 상태:** {item['status']}",
           f"- **개선 전:** {item['before']['label']} ({item['before']['experiment']}, {commit(before)}) / **개선 후:** {item['after']['label']} ({item['after']['experiment']}, {commit(after)})",
           f"- **범위:** {item['scope']}. 개선 전 {len(before)}회, 개선 후 {len(after)}회",
           f"- **환경:** 개선 전 {short({run['environment_id'] for run in before})}, 개선 후 {short({run['environment_id'] for run in after})}"]
    if state:
        out.append(f"- **Solver 상태(개선 후):** {', '.join(state)}, {proof(after)}")
    out += [f"- **한계:** {item['limits']}", f"- **문서:** {', '.join(f'`{path}`' for path in item['docs'])}", "",
            "| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |", "|---|---|---|---|---|"]
    out += [f"| {row['label']} | {row['before']} | {row['after']} | {row['change'] or '계산 안 함'} | {row['worse'] or '짝 비교 아님'} |" for row in rows]
    return out + [""]


def dataset_quality():
    """데이터셋 품질 점검 요약. 실행 결과가 아니라서 Experiment Master와 다른 파일에 둔다."""
    with open(RESULTS / "dataset_quality.csv", encoding="utf-8", newline="") as file:
        rows = list(csv.DictReader(file))
    lines = ["## 데이터셋 품질 점검", "", "알고리즘 성능이 아니라 주문서 데이터의 점검이다. 항목별 값은 `results/dataset_quality.csv`, 과정과 한계는 `docs/portfolio_p26.md`에 있다.", "",
             "| 데이터셋 | 생성본 | 상태 | 항목 | 통과 | 조건부 | 미달 |", "|---|---|---|---|---|---|---|"]
    builds = list(dict.fromkeys((row["dataset_version"], row["build"], row["state"]) for row in rows))
    for key in builds:
        results = [row["result"] for row in rows if (row["dataset_version"], row["build"], row["state"]) == key]
        counts = " | ".join(str(results.count(name)) for name in ("통과", "조건부", "미달"))
        lines.append(f"| {' | '.join(key)} | {len(results)} | {counts} |")
    return lines + [""]


def build():
    runs, configs, schema, compare = load()
    lines = [INTRO, "## 개선 전후 비교", ""]
    for item in compare["comparisons"]:
        lines += comparison(runs, item, schema)
    lines += dataset_quality()
    lines += ["## 전체 실험", "", "`브랜치 미기록`은 커밋이 어느 브랜치에서 나왔는지 적어 두지 않은 실험이고, `미기록`은 당시 기록에 없는 항목이다. 지표의 뜻과 단위는 `results/experiment_schema.json`에 있다.", ""]
    lines += index(runs, configs, compare)
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    text = build()
    if "--check" in sys.argv[1:]:
        same = OUTPUT.exists() and OUTPUT.read_text(encoding="utf-8") == text
        print("실험 색인이 원본과 같습니다." if same else "다시 만들어야 합니다: experiment_index.md")
        sys.exit(0 if same else 1)
    OUTPUT.write_text(text, encoding="utf-8")
