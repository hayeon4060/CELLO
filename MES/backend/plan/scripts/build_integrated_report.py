#!/usr/bin/env python3
"""통합 비교의 시나리오별 표(CSV), 요약 표(Markdown), 그래프(SVG)를 만든다.

사용: python3 scripts/build_integrated_report.py <세트 이름> <출력 폴더> <JSONL...> [--split development]
세트는 한 번에 하나만 만든다. 개발용, 극단, 기존 Holdout, 새 Holdout을 한 평균으로 묶지 않기 위해서다.
"""
import argparse
import csv
import math
from pathlib import Path

from build_portfolio_charts import BLUE, GRAY, GRID, INK, ORANGE, SOFT, WIDTH, Drawing
from integrated_results import CELLO, late, median, read, stats, table, uph, usable

FACTORS = ["입력 순서", "규모", "차종 구성", "옵션 비율", "차종·옵션 관계", "주문 묶음", "납기"]
LIMIT = 2 if CELLO == "v0.6" else 3  # 채택 기준 Gap(%). docs/evaluation_criteria.md
SCOPE = "합성 주문의 Java 예측이며 실제 공장의 결과가 아님"


def show(value, form="{:,.2f}", empty="–"):
    return empty if value is None else form.format(value)


def value_of(run, key):
    return run.get(key) if usable(run) else None


def ordered(rows, key):
    return sorted((row for row in rows if key(row) is not None), key=key, reverse=True)


# ---------------------------------------------------------------- 표
def columns():
    run = lambda name, key: lambda row: value_of(row[name], key)
    out = [("시나리오", lambda row: row["id"]), ("데이터셋", lambda row: row["info"].get("dataset_version")), ("대수", lambda row: row["info"]["vehicles"])]
    out += [(name, lambda row, name=name: (row["info"].get("factors") or {}).get(name)) for name in FACTORS if name != "규모"]
    for label, name in (("FIFO", "fifo"), ("v0.5", "base"), (CELLO, "cello")):
        out += [(f"{label} 완료시간(초)", run(name, "makespan_sec")), (f"{label} UPH", lambda row, name=name: uph(row[name])),
                (f"{label} 셋업 횟수", run(name, "setup_count")), (f"{label} 셋업시간(초)", run(name, "setup_sec")),
                (f"{label} 지연 대수", run(name, "late_count")), (f"{label} 총 지연(초)", run(name, "total_tardiness_sec")),
                (f"{label} 계산시간(ms)", lambda row, name=name: median((row[name] or {}).get("runtime_ms"))),
                (f"{label} 완료 대수", lambda row, name=name: (row[name] or {}).get("completed")),
                (f"{label} 위반", lambda row, name=name: (row[name] or {}).get("violations")),
                (f"{label} 검사기 오류", lambda row, name=name: (row[name] or {}).get("verifier_errors"))]
    out += [("FIFO 대비 완료시간 개선율(%)", lambda row: row["gain"]), ("납기가 v0.5 이하", lambda row: row["keeps_due"])]
    for problem in "MD":
        get = lambda key, problem=problem: lambda row: row[problem][key]
        out += [(f"{problem} 하한(초)", get("lower")), (f"{problem} CP-SAT 최선 해(초)", get("solver_best")), (f"{problem} 확인된 최선 해(초)", get("best")),
                (f"{problem} 최적 증명", get("proof")), (f"{problem} Solver 상태", get("status")), (f"{problem} 최선 해 발견(초)", get("found_sec")),
                (f"{problem} CP-SAT 전체 시간(초)", get("wall_sec")), (f"{problem} Exact Gap(%)", get("exact")),
                (f"{problem} Best-Known Gap(%)", get("best_gap")), (f"{problem} Lower-Bound Gap(%)", get("bound"))]
    # 기준은 Holdout에만 대입했다. 개발용과 극단은 빈칸으로 둔다.
    verdict = {True: "충족", False: "미충족"}
    out += [("Gap 등 채택 기준 충족", lambda row: verdict.get(row["info"].get("holdout_pass"))), ("미충족 이유", lambda row: row["info"].get("fail_reason"))]
    out.append(("커밋", lambda row: (row["cello"] or {}).get("commit")))
    out.append(("원시", lambda row: "; ".join(dict.fromkeys(filter(None, (run.get("raw") for run in (row["fifo"], row["cello"], *row["M"]["runs"], *row["D"]["runs"]) if run))))))
    return out


def write_csv(path, rows):
    with open(path, "w", newline="", encoding="utf-8-sig") as file:
        writer = csv.writer(file)
        writer.writerow([name for name, _ in columns()])
        for row in rows:
            writer.writerow(["" if (value := get(row)) is None else f"{value:.4f}" if isinstance(value, float) else value for _, get in columns()])


def gap_lines(rows, problem):
    lines = []
    for key, name, base in (("exact", "Exact Gap", "증명된 최적해"), ("best_gap", "Best-Known Gap", "CP-SAT 최선 해"), ("bound", "Lower-Bound Gap", "하한")):
        s = stats([row[problem][key] for row in rows])
        if s:
            values = [row[problem][key] for row in rows if row[problem][key] is not None]
            lines.append(f"| {problem} | {name} | {base} | {s['n']}/{len(rows)} | {s['mean']:.2f} | {s['median']:.2f} | {s['min']:.2f}~{s['max']:.2f} | "
                         f"{sum(v < 1 for v in values)}/{s['n']} | {sum(v <= 2 for v in values)}/{s['n']} | {sum(v < 3 for v in values)}/{s['n']} |")
        else:
            lines.append(f"| {problem} | {name} | {base} | 0/{len(rows)} | – | – | – | – | – | – |")
    return lines


def summary(name, rows):
    out = [f"# 통합 비교 요약: {name}", "", f"`scripts/build_integrated_report.py`가 만든다. 직접 고치지 않는다. {SCOPE}.", "",
           "## 실효성: FIFO 대비", "", f"| 지표 | 짝 비교 | FIFO 평균 | {CELLO} 평균 | 나아짐 / 나빠짐 / 같음 |", "|---|---|---|---|---|"]
    metrics = [("완료시간(초)", lambda run: value_of(run, "makespan_sec"), -1), ("시간당 생산량(대)", uph, 1), ("셋업 횟수", lambda run: value_of(run, "setup_count"), -1),
               ("셋업시간(초)", lambda run: value_of(run, "setup_sec"), -1), ("지연 대수", lambda run: value_of(run, "late_count"), -1),
               ("총 지연(초)", lambda run: value_of(run, "total_tardiness_sec"), -1)]
    for label, get, sign in metrics:
        due = "지연" in label
        pairs = [(get(row["fifo"]), get(row["cello"])) for row in rows if not due or row["info"].get("tardiness_usable", True)]
        pairs = [pair for pair in pairs if None not in pair]
        if pairs:
            better, worse = (sum((b - a) * sign > 0 for a, b in pairs), sum((b - a) * sign < 0 for a, b in pairs))
            a, b = (sum(pair[i] for pair in pairs) / len(pairs) for i in (0, 1))
            out.append(f"| {label} | {len(pairs)} | {a:,.2f} | {b:,.2f} | {better} / {worse} / {len(pairs) - better - worse} |")
    s = stats([row["gain"] for row in rows])
    if s:
        worst = min((row for row in rows if row["gain"] is not None), key=lambda row: row["gain"])
        out += ["", f"완료시간 개선율은 평균 {s['mean']:.2f}%, 중앙값 {s['median']:.2f}%, 범위 {s['min']:.2f}~{s['max']:.2f}%다. "
                    f"FIFO보다 빠른 시나리오는 {sum((row['gain'] or 0) > 0 for row in rows)}/{s['n']}개이고, 가장 낮은 것은 {worst['id']}다."]
    out += ["", "## 최적성: 세 가지 Gap(%)", "", "문제 M은 완료시간만 줄이는 문제, D는 지연 대수와 총 지연을 v0.5 이하로 묶은 문제다. 세 Gap과 두 문제를 한 평균으로 묶지 않는다.", "",
            "| 문제 | 지표 | 기준 | 계산한 시나리오 | 평균 | 중앙값 | 범위 | 1% 미만 | 2% 이하 | 3% 미만 |", "|---|---|---|---|---|---|---|---|---|---|", *gap_lines(rows, "M"), *gap_lines(rows, "D")]
    sizes = sorted({row["info"]["vehicles"] for row in rows})
    out += ["", "| 문제 | 대수 | 시나리오 | OPTIMAL | 하한 일치 | 미증명 | 실행 안 함 |", "|---|---|---|---|---|---|---|"]
    for problem in "MD":
        for size in sizes:
            group = [row[problem]["proof"] for row in rows if row["info"]["vehicles"] == size]
            out.append(f"| {problem} | {size} | {len(group)} | " + " | ".join(str(group.count(state)) for state in ("OPTIMAL", "하한 일치", "미증명", "실행 안 함")) + " |")
    out += ["", "## 실용성: 계산시간", "", f"| 대수 | {CELLO} 중앙값(초) | {CELLO} 최대(초) | CP-SAT 전체 시간 중앙값(초) | CP-SAT 최선 해 발견 중앙값(초) |", "|---|---|---|---|---|"]
    for size in sizes:
        group = [row for row in rows if row["info"]["vehicles"] == size]
        own = stats([seconds(row) for row in group])
        wall, found = (stats([row[p][key] for row in group for p in "MD"]) for key in ("wall_sec", "found_sec"))
        out.append(f"| {size} | {show(own and own['median'])} | {show(own and own['max'])} | {show(wall and wall['median'], '{:,.0f}')} | {show(found and found['median'], '{:,.0f}')} |")
    out += ["", "## 일반화: 조건별", "", "| 조건 | 수준 | 시나리오 | 완료시간 개선율 평균(범위) | M 하한 대비 Gap 평균(범위) |", "|---|---|---|---|---|"]
    for factor, level, group in levels(rows):
        gain, bound = stats([row["gain"] for row in group]), stats([row["M"]["bound"] for row in group])
        cell = lambda s: f"{s['mean']:.2f}% ({s['min']:.2f}~{s['max']:.2f})" if s else "–"
        out.append(f"| {factor} | {level} | {len(group)} | {cell(gain)} | {cell(bound)} |")
    bad = [row for row in rows if (row["gain"] is not None and row["gain"] <= 0) or row["keeps_due"] is False or not usable(row["cello"])]
    out += ["", "## FIFO보다 느리거나, 납기가 v0.5보다 나빠지거나, 유효한 해가 없는 시나리오", ""]
    out += [f"- {row['id']}: 개선율 {show(row['gain'])}%, 납기 v0.5 이하 {({True: '예', False: '아니오', None: '모름'})[row['keeps_due']]}" for row in bad] or ["- 없음"]
    return "\n".join(out) + "\n"


def seconds(row):
    value = median((row["cello"] or {}).get("runtime_ms"))
    return None if value is None else value / 1000


def levels(rows):
    for factor in FACTORS:
        groups = {}
        for row in rows:
            value = row["info"]["vehicles"] if factor == "규모" else (row["info"].get("factors") or {}).get(factor)
            if value is not None:
                groups.setdefault(value, []).append(row)
        for level in sorted(groups, key=lambda v: v if isinstance(v, int) else 0):
            yield factor, f"{level}대" if factor == "규모" else level, groups[level]


# ---------------------------------------------------------------- 그래프
def axis(d, x, y, width, height, low, high, step, form):
    """세로 격자와 눈금. 값을 가로 위치로 바꾸는 함수를 돌려준다."""
    place = lambda value: x + (value - low) / (high - low) * width
    tick = math.ceil(low / step) * step
    while tick <= high + 1e-9:
        d.line(place(tick), y, place(tick), y + height, SOFT if abs(tick) < 1e-9 else GRID)
        d.text(place(tick), y + height + 18, form(tick), 13, SOFT, "middle")
        tick += step
    return place


def nice(span):
    for step in (0.5, 1, 2, 5, 10, 20, 50, 100):
        if span / step <= 8:
            return step
    return 200


def gains(name, rows):
    rows = ordered(rows, lambda row: row["gain"])
    d = Drawing(f"FIFO 대비 {CELLO}의 생산 완료시간 개선율 ({name})", f"시나리오 {len(rows)}개. 오른쪽일수록 FIFO보다 빨리 끝남. {SCOPE}")
    groups = {}
    for row in rows:
        groups.setdefault((row["info"].get("factors") or {}).get("입력 순서", "순서 기록 없음"), []).append(row)
    low, high = min(0, min(row["gain"] for row in rows)), max(row["gain"] for row in rows)
    step = nice(high - low)
    low, high = math.floor(low / step) * step, math.ceil(high / step) * step
    y, height = 92, sum(30 + 22 * len(group) for group in groups.values())
    place = axis(d, 250, y, WIDTH - 330, height, low, high, step, lambda v: f"{v:g}%")
    for order, group in groups.items():
        mean = sum(row["gain"] for row in group) / len(group)
        d.text(0, y + 19, f"{order}: {len(group)}개, 평균 {mean:.2f}%", 14, INK, weight=700)
        y += 30
        for row in group:
            start, end = sorted((place(0), place(row["gain"])))
            d.text(238, y + 13, row["id"], 13, INK, "end")
            d.rect(start, y, max(end - start, 1.5), 16, BLUE if row["gain"] > 0 else ORANGE)
            d.text(end + 6 if row["gain"] > 0 else max(place(0), end) + 6, y + 13, f"{row['gain']:.1f}%", 13, INK)
            y += 22
    d.notes(y + 46, ["주황색은 FIFO보다 느린 시나리오. 개선율은 주문의 입력 순서에 크게 좌우되므로 순서별로 나눠 표시함."])
    return d.svg(y + 54)


def pairs(name, title, rows, panels, note):
    """FIFO와 CELLO의 값을 시나리오마다 선으로 이은 점 그림. panels는 (제목, 값 함수, 눈금 표기)."""
    rows = sorted(rows, key=lambda row: (row["info"]["vehicles"], row["id"]))
    d = Drawing(f"{title} ({name})", f"시나리오마다 FIFO와 {CELLO}를 비교. {SCOPE}")
    d.legend(0, 80, [(GRAY, "FIFO"), (BLUE, CELLO)])
    left, gap = 110, 40
    width = (WIDTH - left - gap * (len(panels) - 1) - 20) / len(panels)
    top, height = 128, 20 * len(rows)
    for i, row in enumerate(rows):
        d.text(left - 12, top + 20 * i + 15, row["id"], 13, INK, "end")
    for k, (label, get, form) in enumerate(panels):
        x = left + k * (width + gap)
        d.text(x, top - 14, label, 15, INK, weight=700)
        values = [(get(row["fifo"]), get(row["cello"])) if use(row, label) else (None, None) for row in rows]
        high = max((v for pair in values for v in pair if v is not None), default=1) or 1
        step = nice(high)
        place = axis(d, x, top, width, height, 0, math.ceil(high / step) * step, step, form)
        for i, (a, b) in enumerate(values):
            y = top + 20 * i + 10
            if a is None or b is None:
                d.text(x + 4, y + 4, "비교에서 뺌(납기가 느슨함)" if not use(row := rows[i], label) else "값 없음", 12)
                continue
            d.line(place(a), y, place(b), y, SOFT)
            d.dot(place(a), y, GRAY)
            d.dot(place(b), y, BLUE)
    d.notes(top + height + 48, note)
    return d.svg(top + height + 34 + 21 * len(note))


def use(row, label):
    return "지연" not in label or row["info"].get("tardiness_usable", True)


def optimal(name, rows, problem):
    rows = sorted((row for row in rows if row[problem]["bound"] is not None), key=lambda row: (row["info"]["vehicles"], row["id"]))
    if not rows:
        return None
    proven = sum(row[problem]["exact"] is not None for row in rows)
    d = Drawing(f"최적해 대비 {CELLO}의 격차, 문제 {problem} ({name})", f"하한이 있는 {len(rows)}개 중 최적해가 증명된 것은 {proven}개. {SCOPE}")
    d.legend(0, 80, [(BLUE, "Exact Gap(증명된 최적해 대비)"), (GRAY, "실제 격차가 있을 수 있는 범위")])
    span = lambda row: ((row["cello"]["makespan_sec"] / row[problem]["best"] - 1) * 100, row[problem]["bound"])
    high = max(LIMIT + 0.5, max(row[problem]["bound"] for row in rows))
    step = nice(high)
    top, height = 112, 22 * len(rows)
    place = axis(d, 110, top, WIDTH - 200, height, 0, math.ceil(high / step) * step, step, lambda v: f"{v:g}%")
    d.line(place(LIMIT), top - 6, place(LIMIT), top + height, ORANGE)
    d.text(place(LIMIT), top - 11, f"{LIMIT}%", 13, ORANGE, "middle")
    for i, row in enumerate(rows):
        y = top + 22 * i
        d.text(98, y + 15, row["id"], 13, INK, "end")
        if row[problem]["exact"] is not None:
            d.dot(place(row[problem]["exact"]), y + 11, BLUE)
            d.text(place(row[problem]["exact"]) + 10, y + 15, f"{row[problem]['exact']:.2f}%", 13, INK)
        else:
            low, upper = span(row)
            d.rect(place(low), y + 5, max(place(upper) - place(low), 2), 12, GRAY)
            d.text(place(upper) + 8, y + 15, f"{low:.2f}~{upper:.2f}%", 13, INK)
    d.notes(top + height + 48, ["범위의 왼쪽은 지금까지 확인된 최선 해 대비, 오른쪽은 증명된 하한 대비 격차. 증명하지 못한 시나리오는 한 값으로 말할 수 없음.",
                                "문제 M은 완료시간만 줄이는 문제, D는 지연을 v0.5 이하로 묶은 문제. 두 문제의 격차는 섞지 않음."])
    return d.svg(top + height + 76)


def scatter(name, rows, problem):
    """가로는 계산시간(로그), 세로는 하한 대비 격차. 같은 시나리오의 두 점을 선으로 잇는다."""
    data = [(seconds(row), row[problem]["bound"], row[problem]["found_sec"] or row[problem]["wall_sec"], (row[problem]["solver_best"] / row[problem]["lower"] - 1) * 100, row["id"])
            for row in rows if row[problem]["bound"] is not None and row[problem]["solver_best"] and seconds(row) and (row[problem]["found_sec"] or row[problem]["wall_sec"])]
    if not data:
        return None
    d = Drawing(f"CP-SAT와 {CELLO}의 해 품질과 계산시간, 문제 {problem} ({name})", f"둘 다 결과가 있는 시나리오 {len(data)}개. 아래일수록 좋은 해, 왼쪽일수록 빠름. {SCOPE}")
    d.legend(0, 80, [(BLUE, CELLO), (ORANGE, "CP-SAT 최선 해")])
    top, height, left, width = 112, 330, 70, WIDTH - 110
    low, high = math.floor(math.log10(min(p[0] for p in data))), math.ceil(math.log10(max(p[2] for p in data)))
    ceiling = max(max(p[1], p[3]) for p in data)
    step = nice(ceiling)
    ceiling = math.ceil(ceiling / step) * step
    across = lambda v: left + (math.log10(v) - low) / (high - low) * width
    down = lambda v: top + height - v / ceiling * height
    for power in range(low, high + 1):
        d.line(across(10 ** power), top, across(10 ** power), top + height)
        d.text(across(10 ** power), top + height + 18, f"{10 ** power:g}초", 13, SOFT, "middle")
    tick = 0
    while tick <= ceiling + 1e-9:
        d.line(left, down(tick), left + width, down(tick))
        d.text(left - 8, down(tick) + 4, f"{tick:g}%", 13, SOFT, "end")
        tick += step
    for a, b, c, e, _ in data:
        d.line(across(a), down(b), across(c), down(e))
    for a, b, c, e, _ in data:
        d.dot(across(a), down(b), BLUE)
        d.dot(across(c), down(e), ORANGE)
    d.text(left, top + height + 42, "가로: 계산시간(로그 눈금)   세로: 하한 대비 격차", 13)
    d.notes(top + height + 68, ["CP-SAT의 시간은 최선 해를 찾은 시점이며, 최적을 증명하려면 더 걸림. 시점 기록이 없으면 전체 시간을 씀.",
                                "두 엔진의 종료 조건과 사용한 코어 수가 달라 속도 배수로 바꿔 말하지 않음."])
    return d.svg(top + height + 97)


def spread(name, rows):
    """조건 수준마다 시나리오의 개선율과 격차를 점으로 찍는다."""
    groups = list(levels(rows))
    d = Drawing(f"주문 조건별 {CELLO}의 성능 분포 ({name})", f"점 하나가 시나리오 하나, 세로선은 평균. {SCOPE}")
    top, height = 112, sum(24 for _ in groups) + 14 * len({g[0] for g in groups})
    left, gap = 250, 50
    width = (WIDTH - left - gap - 20) / 2
    for k, (label, get) in enumerate((("FIFO 대비 완료시간 개선율", lambda row: row["gain"]), ("하한 대비 격차(문제 M)", lambda row: row["M"]["bound"]))):
        x = left + k * (width + gap)
        d.text(x, top - 16, label, 15, INK, weight=700)
        values = [get(row) for row in rows if get(row) is not None]
        if not values:
            d.text(x, top + 16, "값 없음")
            continue
        low, high = min(0, min(values)), max(values)
        step = nice(high - low)
        place = axis(d, x, top, width, height, math.floor(low / step) * step, math.ceil(high / step) * step, step, lambda v: f"{v:g}%")
        y, last = top, None
        for factor, level, group in groups:
            if factor != last:
                y += 14
                if k == 0:
                    d.text(0, y + 15, factor, 14, INK, weight=700)
                last = factor
            if k == 0:
                d.text(left - 12, y + 15, f"{level} ({len(group)}개)", 13, INK, "end")
            points = [get(row) for row in group if get(row) is not None]
            for value in points:
                d.out.append(f'<circle cx="{place(value):.1f}" cy="{y + 11}" r="4.5" fill="{BLUE}" fill-opacity="0.55"/>')
            if points:
                mean = place(sum(points) / len(points))
                d.rect(mean - 1.2, y + 2, 2.4, 18, INK, radius=0)
            y += 24
    d.notes(top + height + 48, ["한 조건의 차이에는 함께 달라진 다른 조건의 영향이 섞여 있어 원인으로 단정하지 않음."])
    return d.svg(top + height + 56)


def scale(name, rows):
    d = Drawing(f"생산 규모별 {CELLO}의 계산시간과 해 품질 ({name})", f"점 하나가 시나리오 하나, 굵은 선은 중앙값. {SCOPE}")
    sizes = sorted({row["info"]["vehicles"] for row in rows})
    top, height = 126, 280
    for k, (label, get, form) in enumerate((("계산시간(5회 중앙값, 초)", seconds, "{:g}초"), ("하한 대비 격차(문제 M)", lambda row: row["M"]["bound"], "{:g}%"))):
        x, width = k * 600 + 60, 490
        d.text(x - 60, top - 20, label, 15, INK, weight=700)
        values = [get(row) for row in rows if get(row) is not None]
        if not values:
            d.text(x, top + 20, "값 없음")
            continue
        step = nice(max(values))
        high = math.ceil(max(values) / step) * step
        down = lambda v: top + height - v / high * height
        tick = 0
        while tick <= high + 1e-9:
            d.line(x, down(tick), x + width, down(tick))
            d.text(x - 8, down(tick) + 4, form.format(round(tick, 2)), 13, SOFT, "end")
            tick += step
        for i, size in enumerate(sizes):
            centre = x + width * (i + 0.5) / len(sizes)
            points = sorted(get(row) for row in rows if row["info"]["vehicles"] == size and get(row) is not None)
            for j, value in enumerate(points):
                d.out.append(f'<circle cx="{centre + (j % 5 - 2) * 9:.1f}" cy="{down(value):.1f}" r="5" fill="{BLUE}" fill-opacity="0.55"/>')
            if points:
                middle = stats(points)["median"]
                d.rect(centre - 34, down(middle) - 1.2, 68, 2.4, INK, radius=0)
                d.text(centre + 40, down(middle) + 4, f"{middle:.2f}", 13, INK)
            d.text(centre, top + height + 20, f"{size}대 ({len(points)}개)", 13, INK, "middle")
    d.notes(top + height + 50, ["계산시간은 계산 부분만이며 입력 읽기와 검증은 빠져 있음. 작은 주문은 하한이 느슨해 격차가 실제보다 크게 보일 수 있음."])
    return d.svg(top + height + 58)


def proofs(name, rows):
    states = [("OPTIMAL", BLUE, "Solver OPTIMAL"), ("하한 일치", "#0f7a5a", "해와 하한 일치"), ("미증명", GRAY, "미증명"), ("실행 안 함", "#e6e8ea", "실행 안 함")]
    d = Drawing(f"전역 최적해 증명 결과 ({name})", "CP-SAT를 실행한 시나리오에서 최적을 증명한 수. 오프라인 검증용")
    d.legend(0, 80, [(color, label) for _, color, label in states])
    sizes = sorted({row["info"]["vehicles"] for row in rows})
    for k, problem in enumerate("MD"):
        x, y = k * 600, 118
        d.text(x, y, {"M": "문제 M: 완료시간만", "D": "문제 D: 지연을 v0.5 이하로"}[problem], 15, INK, weight=700)
        most = max(sum(row["info"]["vehicles"] == size for row in rows) for size in sizes)
        for size in sizes:
            y += 34
            group = [row[problem]["proof"] for row in rows if row["info"]["vehicles"] == size]
            d.text(x + 60, y + 6, f"{size}대", 14, INK, "end")
            left = x + 74
            for state, color, _ in states:
                count = group.count(state)
                if count:
                    wide = 400 * count / most
                    d.rect(left, y - 9, wide - 2, 22, color)
                    d.text(left + wide / 2 - 1, y + 7, str(count), 13, "#ffffff" if state in ("OPTIMAL", "하한 일치") else INK, "middle", 700)
                    left += wide
    height = 118 + 34 * len(sizes) + 24
    return d.svg(height)


def build(name, rows, out):
    out.mkdir(parents=True, exist_ok=True)
    write_csv(out / "scenarios.csv", rows)
    (out / "summary.md").write_text(summary(name, rows), encoding="utf-8")
    hours = lambda key: lambda run: None if value_of(run, key) is None else value_of(run, key) / 3600
    charts = {"proofs": proofs(name, rows)}
    if any(row["gain"] is not None for row in rows):
        due = ["납기가 느슨해 FIFO로도 대부분 늦지 않는 시나리오는 지연 비교에서 뺌."]
        charts.update({"gains": gains(name, rows), "spread": spread(name, rows), "scale": scale(name, rows),
                       "setup-due": pairs(name, "셋업과 납기", rows, [("셋업시간", hours("setup_sec"), lambda v: f"{v:g}시간"), ("지연 대수", lambda run: value_of(run, "late_count"), lambda v: f"{v:g}대"),
                                                                 ("총 지연", hours("total_tardiness_sec"), lambda v: f"{v:g}시간")], due),
                       "uph": pairs(name, "시간당 생산량", rows, [("시간당 생산량(완료 대수 ÷ 완료시간)", uph, lambda v: f"{v:g}대")], ["10대 주문은 라인을 채우고 비우는 시간의 비중이 커서 값이 낮음."])})
    for problem in "MD":
        charts[f"optimal-{problem}"], charts[f"quality-time-{problem}"] = optimal(name, rows, problem), scatter(name, rows, problem)
    for key, text in charts.items():
        if text:
            (out / f"{key}.svg").write_text(text, encoding="utf-8")
    return charts


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("name")
    parser.add_argument("out", type=Path)
    parser.add_argument("files", nargs="+")
    parser.add_argument("--split")
    args = parser.parse_args()
    scenarios, runs = read(args.files)
    if args.split:
        scenarios = {key: info for key, info in scenarios.items() if info["split"] == args.split}
        runs = [run for run in runs if run["scenario_id"] in scenarios]
    if not scenarios:
        raise SystemExit("시나리오가 없습니다.")
    made = build(args.name, table(scenarios, runs), args.out)
    print(f"시나리오 {len(scenarios)}개, 실행 {len(runs)}건, 그래프 {sum(map(bool, made.values()))}개: {args.out}")
