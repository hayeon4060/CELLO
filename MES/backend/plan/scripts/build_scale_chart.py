#!/usr/bin/env python3
"""Experiment Master에서 주문 규모별 계산시간과 해 품질 그래프를 만든다.

사용: python3 scripts/build_scale_chart.py [--check]
만드는 파일: docs/images/portfolio/scale.svg, docs/portfolio_scale.md
같은 주문서 세 개(v2_due50, v2_mixed8, v2_group10)의 앞 6~60대만 비교한다. 정확 모델 실험을 더하면 EXACT에 ID를 넣는다.
--check는 파일을 쓰지 않고, 만든 결과와 다르면 1로 끝난다.
"""
import csv
import math
import sys
from pathlib import Path

PLAN = Path(__file__).resolve().parents[1]
DOCS = PLAN.parents[2] / "docs"
CHART = DOCS / "images" / "portfolio" / "scale.svg"
TABLE = DOCS / "portfolio_scale.md"
BASES = ["v2_due50", "v2_mixed8", "v2_group10"]
SIZES = [6, 8, 10, 12, 16, 20, 30, 60]
RULE = ["E015", "E012"]  # v0.5 최종 규칙(1f63f61). E015는 30대까지, E012는 60대
EXACT = ["E013"]  # 초기해 없이 푼 CP-SAT 완료시간 모델
ORDER = ["E025"]  # 투입 순서 완전탐색
BLUE, ORANGE, VIOLET = "#257de0", "#f47230", "#6a4ce2"
INK, SOFT, GRID = "#191919", "#666666", "#e3e3e3"
FONT = "'Noto Sans KR','Malgun Gothic','Apple SD Gothic Neo',sans-serif"


def scenario(base, size):
    return base if size == 60 else f"{base}_n{size}"


def load():
    with open(PLAN / "results" / "experiment_master.csv", encoding="utf-8", newline="") as file:
        rows = list(csv.DictReader(file))
    void = {row["run_id"] for row in rows if row["metric_id"] == "run_void"}
    names = {scenario(base, size) for base in BASES for size in SIZES}
    runs = {}
    for row in rows:
        if row["scenario_id"] in names and row["run_id"] not in void and row["metric_value"]:
            run = runs.setdefault(row["run_id"], {**row, "values": {}})
            run["values"][row["metric_id"]] = float(row["metric_value"])
    points = {"rule": {}, "exact": {}, "order": {}}
    for run in runs.values():
        key, experiment = run["scenario_id"], run["experiment_id"]
        if experiment in RULE and run["algorithm_version"] == "v0.5" and run["strategy"] == "MAKESPAN":
            points["rule"][key] = run
        elif experiment in EXACT and run["config_id"].startswith("cp-makespan"):
            points["exact"][key] = run
        elif experiment in ORDER and run["method"] == "투입 순서 완전탐색":
            points["order"][key] = run
    return points


def mean(values):
    return sum(values) / len(values)


def summary(points):
    """규모마다 세 주문의 계산시간(초)과 하한 대비 격차(%)를 모은다."""
    out = []
    for size in SIZES:
        names = [scenario(base, size) for base in BASES]
        rule, exact = [points["rule"][n] for n in names], [points["exact"][n] for n in names]
        bound = [run["values"]["objective_lower_bound"] for run in exact]
        gap = lambda values: [(value / low - 1) * 100 for value, low in zip(values, bound)]
        out.append({
            "size": size,
            "rule_time": [run["values"]["runtime_ms"] / 1000 for run in rule],
            "exact_time": [run["values"]["runtime_ms"] / 1000 for run in exact],
            "order_time": [points["order"][n]["values"]["runtime_ms"] / 1000 for n in names if n in points["order"]],
            "proven": sum(run["optimality_proven"] == "true" for run in exact),
            "rule_gap": gap([run["values"]["makespan_sec"] for run in rule]),
            "exact_gap": gap([run["values"]["objective_upper_bound"] for run in exact]),
        })
    return out


def chart(data):
    out = []
    width, height, top, bottom, panel = 1000, 470, 96, 400, 390
    lefts = [62, 562]

    def text(x, y, value, size=13, color=SOFT, anchor="start", weight=400):
        out.append(f'<text x="{x:g}" y="{y:g}" font-size="{size}" fill="{color}" text-anchor="{anchor}" font-weight="{weight}">{value}</text>')

    def x_of(left, index):
        return left + 24 + index * (panel - 48) / (len(SIZES) - 1)

    def log_y(value):
        return bottom - (math.log10(value) + 2.5) / 5.5 * (bottom - top)

    def gap_y(value):
        return bottom - value / 15 * (bottom - top)

    def series(left, y_of, field, color, hollow):
        rows = [(i, row) for i, row in enumerate(data) if row[field]]
        path = " ".join(f"{x_of(left, i):.1f},{y_of(mean(row[field])):.1f}" for i, row in rows)
        out.append(f'<polyline points="{path}" fill="none" stroke="{color}" stroke-width="2"/>')
        for i, row in rows:
            for value in row[field]:
                out.append(f'<circle cx="{x_of(left, i):.1f}" cy="{y_of(value):.1f}" r="2.5" fill="{color}" fill-opacity="0.45"/>')
            fill = "#ffffff" if hollow(row) else color
            out.append(f'<circle cx="{x_of(left, i):.1f}" cy="{y_of(mean(row[field])):.1f}" r="5" fill="{fill}" stroke="{color}" stroke-width="2"/>')

    text(0, 20, "주문이 늘 때의 계산시간", 17, INK, weight=700)
    text(0, 42, "로그 눈금. 빈 원은 제한시간까지 최적을 증명하지 못했거나 탐색을 끝내지 못한 경우")
    text(500, 20, "하한 대비 완료시간 격차", 17, INK, weight=700)
    text(500, 42, "낮을수록 좋음. 빈 원은 하한 기준이라 실제 격차의 최댓값")
    for value, label in [(0.01, "0.01초"), (0.1, "0.1초"), (1, "1초"), (10, "10초"), (100, "100초")]:
        out.append(f'<path d="M{lefts[0]} {log_y(value):.1f}h{panel}" stroke="{GRID}"/>')
        text(lefts[0] - 8, log_y(value) + 4, label, anchor="end")
    for value in (0, 5, 10, 15):
        out.append(f'<path d="M{lefts[1]} {gap_y(value):.1f}h{panel}" stroke="{GRID}"/>')
        text(lefts[1] - 8, gap_y(value) + 4, f"{value}%", anchor="end")
    for left in lefts:
        for i, size in enumerate(SIZES):
            text(x_of(left, i), bottom + 22, f"{size}대", anchor="middle")
    unproven = lambda row: row["proven"] < 3
    series(lefts[0], log_y, "order_time", VIOLET, lambda row: row["size"] == 10)
    series(lefts[0], log_y, "exact_time", ORANGE, unproven)
    series(lefts[0], log_y, "rule_time", BLUE, lambda row: False)
    series(lefts[1], gap_y, "exact_gap", ORANGE, unproven)
    series(lefts[1], gap_y, "rule_gap", BLUE, unproven)
    for left, items in [(0, [(BLUE, "v0.5 규칙"), (ORANGE, "CP-SAT 정확 모델"), (VIOLET, "투입 순서 완전탐색")]),
                        (500, [(BLUE, "v0.5 규칙"), (ORANGE, "CP-SAT가 찾은 해")])]:
        x = left
        for color, label in items:
            out.append(f'<circle cx="{x + 6}" cy="66" r="5" fill="{color}"/>')
            text(x + 17, 71, label, color=INK)
            x += 44 + 12 * len(label)
    text(0, 452, "주문서 3개의 앞부분을 잘라 만든 같은 입력. 큰 원과 선은 평균, 작은 점은 주문 하나. Java 예측, 완료시간 기준. E012, E013, E015, E025", 12)
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-14 -6 {width + 14} {height + 6}" width="{width + 14}" height="{height + 6}" role="img" '
            f'aria-label="주문 6대부터 60대까지 v0.5 규칙과 정확 모델의 계산시간과 완료시간 격차" font-family="{FONT}">\n'
            f'<rect x="-14" y="-6" width="{width + 14}" height="{height + 6}" fill="#ffffff"/>\n' + "\n".join(out) + "\n</svg>\n")


def table(data):
    def span(values, digits):
        low, high = f"{min(values):.{digits}f}", f"{max(values):.{digits}f}"
        return low if low == high else f"{low}~{high}"

    lines = ["# 주문 규모별 계산시간과 해 품질", "",
             "`MES/backend/plan/scripts/build_scale_chart.py`가 Experiment Master에서 만든다. 직접 고치지 않는다.", "",
             "![주문 규모별 계산시간과 완료시간 격차](images/portfolio/scale.svg)", "",
             "| 주문 | v0.5 계산(초) | CP-SAT 계산(초) | 최적 증명 | v0.5 격차 평균(범위) | CP-SAT 해의 격차 평균 |", "|---|---|---|---|---|---|"]
    for row in data:
        lines.append(f"| {row['size']}대 | {span(row['rule_time'], 2)} | {span(row['exact_time'], 1)} | 3개 중 {row['proven']}개 | "
                     f"{mean(row['rule_gap']):.2f}% ({span(row['rule_gap'], 2)}) | {mean(row['exact_gap']):.2f}% |")
    lines += ["", "- 최적을 증명한 줄의 격차는 최적해 기준이고, 나머지는 하한 기준이라 실제 격차의 최댓값이다.",
              "- 세 주문서는 v0.5를 개발하면서 본 것이라 이 격차는 일반화 성능이 아니다. 새 개발 주문 26개의 격차는 평균 3.29%, 최대 8.80%다(E020).",
              "- CP-SAT는 초기해 없이 60~300초 제한, 8 workers로 풀었다. 60대에서는 300초 동안 v0.5보다 나은 해를 찾지 못했다. v0.5 해를 초기해로 주고 납기 조건을 더한 다른 주문 4개에서는 300초에 0~430초(E034), 1,800초에 250~720초를 줄였다(E041).",
              "- 규모가 다른 주문은 같은 주문서의 앞부분을 자른 것이다. 계산시간은 실행한 컴퓨터에 따라 달라진다."]
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    result = summary(load())
    files = {CHART: chart(result), TABLE: table(result)}
    if "--check" in sys.argv[1:]:
        stale = [path.name for path, text in files.items() if not path.exists() or path.read_text(encoding="utf-8") != text]
        print("다시 만들어야 합니다: " + ", ".join(stale) if stale else "그래프와 표가 원본과 같습니다.")
        sys.exit(1 if stale else 0)
    for path, text in files.items():
        path.write_text(text, encoding="utf-8")
