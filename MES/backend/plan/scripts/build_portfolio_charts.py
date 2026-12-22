#!/usr/bin/env python3
"""발표용 KPI 그래프와 P21 원인 도식을 만든다. 값은 Experiment Master에서 읽고, P21의 공정별 차이만 results/raw/E029/process_diff.csv에서 읽는다.

사용: python3 scripts/build_portfolio_charts.py [--check]
만드는 파일: docs/images/portfolio/{P14,P21,P24,P25}-kpi.svg, P14-search.svg, P21-cause.svg, P21-process.svg, P21-diagnosis.svg
--check는 파일을 쓰지 않고, 만든 결과와 다르면 1로 끝난다.
"""
import csv
import statistics
import sys
from html import escape

from build_experiment_index import PLAN, aggregate, load, number

IMAGES = PLAN.parents[2] / "docs" / "images" / "portfolio"
GRAY, BLUE, ORANGE = "#9aa0a6", "#257de0", "#d9480f"
INK, SOFT, GRID = "#16181b", "#565b61", "#d9dcdf"
FONT = "'Noto Sans KR','Malgun Gothic','Apple SD Gothic Neo',sans-serif"
STRATEGY = {"FIFO": "FIFO", "SLACK": "납기", "SETUP": "셋업", "BALANCE": "균형", "MAKESPAN": "완료시간"}
WIDTH = 1160


class Drawing:
    def __init__(self, title, subtitle):
        self.out = []
        self.title = title
        self.text(0, 24, title, 21, INK, weight=700)
        self.text(0, 49, subtitle, 14)

    def text(self, x, y, value, size=14, color=SOFT, anchor="start", weight=400):
        self.out.append(f'<text x="{x:g}" y="{y:g}" font-size="{size}" fill="{color}" text-anchor="{anchor}" font-weight="{weight}">{escape(value)}</text>')

    def rect(self, x, y, width, height, fill, stroke="none", radius=2):
        self.out.append(f'<rect x="{x:g}" y="{y:g}" width="{max(width, 0):g}" height="{height:g}" rx="{radius}" fill="{fill}" stroke="{stroke}"/>')

    def line(self, x1, y1, x2, y2, color=GRID, arrow=False):
        self.out.append(f'<path d="M{x1:g} {y1:g}L{x2:g} {y2:g}" stroke="{color}" fill="none"{" marker-end=" + chr(34) + "url(#a)" + chr(34) if arrow else ""}/>')

    def dot(self, x, y, fill, stroke="none"):
        self.out.append(f'<circle cx="{x:g}" cy="{y:g}" r="5" fill="{fill}" stroke="{stroke}"/>')

    def legend(self, x, y, items):
        for color, label in items:
            self.rect(x, y - 11, 13, 13, color)
            self.text(x + 19, y, label, 14, INK)
            x += 42 + 14 * len(label)

    def notes(self, y, lines):
        for i, line in enumerate(lines):
            self.text(0, y + i * 21, line, 13)

    def svg(self, height):
        return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-20 -8 {WIDTH + 40} {height + 16}" width="{WIDTH + 40}" height="{height + 16}" role="img" '
                f'aria-label="{escape(self.title)}" font-family="{FONT}">\n'
                f'<defs><marker id="a" viewBox="0 0 8 8" refX="7" refY="4" markerWidth="8" markerHeight="8" orient="auto"><path d="M0 0L8 4L0 8z" fill="{SOFT}"/></marker></defs>\n'
                f'<rect x="-20" y="-8" width="{WIDTH + 40}" height="{height + 16}" fill="#ffffff"/>\n' + "\n".join(self.out) + "\n</svg>\n")


def bars(d, x, y, width, title, rows, top, colors, form=number, label=104, reference=None):
    """항목마다 막대를 위아래로 붙여 그린다. rows는 (이름, [값, ...])이고 색은 값의 순서를 따른다."""
    d.text(x, y, title, 15, INK, weight=700)
    left, room = x + label, width - label - 66
    y += 22
    start = y
    for name, values in rows:
        d.text(left - 10, y + 10 * len(values) + 4, name, 14, INK, "end")
        for i, value in enumerate(values):
            d.rect(left, y + i * 20, max(room * value / top, 1.5), 18, colors[i])
            d.text(left + room * value / top + 7, y + i * 20 + 14, form(value), 13, INK)
        y += 20 * len(values) + 16
    d.line(left, start - 4, left, y - 10, SOFT)
    if reference:
        value, name = reference
        d.line(left + room * value / top, start - 4, left + room * value / top, y - 10, ORANGE)
        d.text(left + room * value / top, y + 6, name, 13, ORANGE, "middle")
    return y


def pick(runs, experiment, config="", **where):
    return [run for run in runs.values() if run["experiment_id"] == experiment and not run["void"] and config in run["config_id"]
            and all(run[key] == value for key, value in where.items())]


def metric(group, name, kind="mean"):
    return aggregate([run["values"][name] for run in group if name in run["values"]], kind)


def p21(runs):
    d = Drawing("P21. 코어 막힘 알림 전후", "코어 독립 시험(E046). 실제 Unreal 연동과 실행은 아직 검증하지 않음")
    d.legend(0, 80, [(GRAY, "개선 전: 5초 뒤 도착 처리"), (BLUE, "개선 후: 막힘 알림")])
    colors = [GRAY, BLUE]
    lost = [(name, [metric(pick(runs, "E046", f"/{way}/core-exc-lost-{key}"), "completed_vehicle_count") for way in ("arrival5", "blocked")])
            for name, key in (("도착 알림", "arrival"), ("작업 알림", "work"), ("복귀 알림", "return"))]
    bars(d, 0, 122, 360, "알림 하나가 빠졌을 때 완료 차량(60대 중, 평균)", lost, 60, colors, lambda v: f"{v:.1f}대".replace(".0", ""), 80)
    spread = [(f"버퍼 {b}칸", [metric(pick(runs, "E046", f"/{way}/core-exc-combo-b{b}"), "delay_propagation_max_sec", "max") for way in ("arrival5", "blocked")]) for b in range(3)]
    bars(d, 400, 122, 340, "지연이 겹칠 때 다른 셀로 번진 최대 지연", spread, 921, colors, lambda v: f"{number(v)}초", 74)
    change = []
    for b in range(3):
        for key, name in STRATEGY.items():
            old, new = (metric(pick(runs, "E046", f"/{way}/core-exc-combo-b{b}", strategy=key), "makespan_sec") for way in ("arrival5", "blocked"))
            change.append(((new - old) / old * 100, f"{name} {b}칸"))
    change.sort()
    x, y, half = 990, 122, 95
    worse = sum(value > 0 for value, _ in change)
    d.text(780, y, f"같은 조건의 완료시간 변화: {len(change)}개 중 {worse}개 증가", 15, INK, weight=700)
    for i, (value, name) in enumerate(change):
        top = y + 16 + i * 18
        width = abs(value) / 6.2 * half
        d.rect(x if value > 0 else x - width, top, width, 14, ORANGE if value > 0 else BLUE)
        d.text(x - half - 38, top + 12, name, 12, SOFT, "end")
        d.text(x + width + 5 if value > 0 else x - width - 5, top + 12, f"{value:+.1f}%", 12, INK, "start" if value > 0 else "end")
    d.line(x, y + 12, x, y + 288, SOFT)
    d.notes(442, ["공통 60대, v0.5 규칙, 5개 전략. 지연과 알림 누락은 시험용으로 넣은 값. 제약 위반은 전후 모두 0건, 정상 실행의 결과는 같음.",
                  "오른쪽은 버퍼 0·1·2칸에 여러 지연을 겹친 15개 경우. 파랑은 단축, 주황은 증가. 완료시간을 줄인 성과가 아니라 이상이 번지지 않게 한 개선임."])
    return d.svg(470)


def p25(runs):
    d = Drawing("P25. 시간이 틀린 일정을 잡은 수", "일정 검사기 비교 시험(E045). 세 가지 오류에 대한 결과이며 모든 오류 유형의 탐지율이 아님")
    d.legend(0, 80, [(GRAY, "기존 Java 검사기"), (BLUE, "시간 대조 검사기")])
    found = lambda way, config, **where: [run["values"]["checker_error_count"] > 0 for run in pick(runs, "E045", f"check-{way}/{config}", **where)]
    rows = [(name, [sum(found(way, "CP-MAKESPAN/std12-corrupt-" + key)) for way in ("java", "time")])
            for name, key in (("모든 시각을 절반으로 줄임", "half"), ("셋업을 1초로 줄임", "setup1"), ("마지막 작업을 60초 줄임", "short"))]
    bars(d, 0, 122, 720, "고의로 틀린 일정 가운데 잡은 수(오류마다 10개)", rows, 10, [GRAY, BLUE], lambda v: f"{v} / 10", 180)
    clean = [found(way, "", condition="std12") for way in ("java", "time")]
    total = [sum(pair) for pair in zip(*(value for _, value in rows))]
    x = 780
    d.text(x, 122, "합계", 15, INK, weight=700)
    d.text(x, 168, f"{total[0]} / 30  →  {total[1]} / 30", 30, INK, weight=700)
    d.text(x, 194, "틀린 일정을 잡은 수", 14)
    d.text(x, 244, f"{sum(clean[0])} / {len(clean[0])}  →  {sum(clean[1])} / {len(clean[1])}", 24, INK, weight=700)
    d.text(x, 270, "바른 일정에서 오류가 나온 수", 14)
    d.notes(334, ["틀린 일정은 60대 정확 모델 일정 10개를 바꿔 만듦. 바른 일정은 v0.5 일정 135개와 정확 모델 일정 10개.",
                  "새 검사기도 기준 시간은 Java가 내보낸 입력에서 읽으므로, 이동시간 계산식 자체의 오류는 잡지 못함."])
    return d.svg(362)


def p14(runs):
    d = Drawing("P14. 정확 최적화 엔진과 고속 엔진의 역할", "왼쪽은 오프라인 정확 모델(E041), 오른쪽은 운영용 고속 엔진의 Java 계산시간(E039). 서로 다른 시험이며 속도 배수를 비교하지 않음")
    d.legend(0, 80, [(GRAY, "v0.5 규칙"), (BLUE, "CP-SAT 1,800초")])
    rows = []
    for run in sorted(pick(runs, "E041"), key=lambda run: run["scenario_id"]):
        bound = run["values"]["objective_lower_bound"]
        rows.append((run["scenario_id"].split("_")[0], [(value / bound - 1) * 100 for value in (runs[run["reference_run_id"]]["values"]["makespan_sec"], run["values"]["makespan_sec"])]))
    bars(d, 0, 122, 540, "하한 대비 완료시간 격차(60대 개발 주문 4개)", rows, 5, [GRAY, BLUE], lambda v: f"{v:.2f}%", 50)
    cold = lambda key: [run for run in pick(runs, "E039", f"{key}@0.5", strategy=key) if "새 JVM" in run["note"]]
    speed = [(name, [metric(cold(key), "runtime_ms", "median") / 1000]) for key, name in STRATEGY.items()]
    speed.append(("v0.6 후보", [metric(pick(runs, "E039", "@0.6"), "runtime_ms", "median") / 1000]))
    bars(d, 610, 122, 550, "공통 60대 전략별 계산시간(새 JVM 5회의 중앙값)", speed, 2.2, [BLUE], lambda v: f"{v:.2f}초", 90, (2, "운영 목표 2초"))
    pairs = [(runs[run["reference_run_id"]]["values"]["makespan_sec"], run["values"]["makespan_sec"]) for run in pick(runs, "E041")]
    seconds, rate = statistics.mean(a - b for a, b in pairs), statistics.mean((a - b) / a * 100 for a, b in pairs)
    candidate = {run["scenario_id"]: run["values"]["makespan_sec"] for run in pick(runs, "E035", "bnRefine1-ends")}
    distance = statistics.mean((candidate[run["scenario_id"]] / run["values"]["makespan_sec"] - 1) * 100 for run in pick(runs, "E041"))
    d.notes(392, [f"정확 모델은 v0.5보다 평균 {seconds:.0f}초({rate:.2f}%) 짧은 해를 찾았고 납기는 나빠지지 않음. 4개 모두 전역 최적은 증명하지 못함.",
                  "왼쪽 격차는 하한 대비라 실제 최적해와의 격차보다 크거나 같음. 이 4개에서는 전역 최적해 대비 격차를 알 수 없음.",
                  "v0.6 후보는 완료시간 전략이며 고정 전, 예열 뒤 JVM 3개의 중앙값. 이 주문의 결과는 v0.5와 같음.",
                  f"왼쪽 4개 주문에서 v0.6 후보는 CP-SAT 최선 해보다 평균 {distance:.2f}% 긺. 최적이 증명되지 않은 해와의 차이라 최적해와의 격차가 아님."])
    return d.svg(462)


def p24(runs):
    d = Drawing("P24. 실행 요청 전달: 2초 조회와 이벤트 방식", "모의 서버 시험(E040). 실제 Unreal과 전체 전환시간의 개선은 아직 검증하지 않음")
    d.legend(0, 80, [(GRAY, "2초 HTTP 조회"), (BLUE, "저장 확정 뒤 이벤트")])
    groups = [pick(runs, "E040", name) for name in ("poll2-v2", "event-v2")]
    detect = [(name, [metric(group, "request_detect_ms", kind) for group in groups]) for name, kind in (("평균", "mean"), ("p95", "p95"), ("최대", "max"))]
    bars(d, 0, 122, 560, "실행 요청을 감지하기까지 걸린 시간(각 102회)", detect, 2013, [GRAY, BLUE], lambda v: f"{v:,.0f}ms", 60)
    idle = [(name, [metric(group, key) for group in groups]) for name, key in (("HTTP 조회", "status_request_per_min"), ("DB 조회", "db_query_per_min"))]
    bars(d, 620, 122, 540, "새 요청이 없을 때 1분 동안의 조회 수", idle, 60, [GRAY, BLUE], lambda v: f"{v:.0f}회", 90)
    checks = [(sum(run["values"].get(key, 0) for run in groups[1])) for key in ("fault_pass_count", "fault_check_count")]
    d.notes(334, [f"이벤트 방식은 장애 복구 점검 {checks[0]:.0f}/{checks[1]:.0f}건 통과(23개 항목을 두 번). 연결 확인 신호가 분당 20건 있음.",
                  "0.15초 간격으로 3건을 연달아 요청하면 이벤트 방식이 레벨을 한 번 더 엶(1회와 2회). 서버, DB, 모의 Unreal은 한 기계에서 실행."])
    return d.svg(362)


def search():
    d = Drawing("P14. 같은 문제를 푸는 세 방식의 탐색 구조", "투입 순서, 셀 배정, 작업 순서를 차례로 정하는 과정을 나뭇가지로 단순화한 개념도. 가지 수는 실제 탐색량이 아님")
    methods = [
        ("완전탐색", "구상만 함(12/16~17), 실행한 적 없음", range(8), True,
         [("탐색 범위", "가능한 모든 조합"), ("결과의 의미", "끝까지 계산하면 최적해"), ("60대에서", "투입 순서만 최대 60!(약 8.3×10⁸¹)가지"), ("역할", "운영 시간 안에 끝낼 수 없다고 보고 폐기")]),
        ("정확 최적화(CP-SAT)", "12/22 구현", (2, 3, 5), True,
         [("탐색 범위", "제약과 하한으로 가지를 잘라 냄"), ("결과의 의미", "해와 하한이 같아지면 최적"), ("60대에서", "30분씩 4건 증명 실패, 별도 1건은 606초에 확인"), ("역할", "오프라인 최적성 비교와 손실 분석")]),
        ("규칙 기반 고속 스케줄링", "12/17 결정, 구현 완료", (3,), False,
         [("탐색 범위", "결정할 때마다 가능한 후보만 비교"), ("결과의 의미", "좋은 해. 최적성은 보장하지 않음"), ("60대에서", "v0.5의 5개 전략 모두 2초 이내"), ("역할", "제조 운영용 스케줄 계산")]),
    ]
    levels, tops = ["투입 순서", "셀 배정", "작업 순서"], [150, 198, 246, 294]
    width, gap = 366, 31
    for i, (name, state, leaves, cut, facts) in enumerate(methods):
        x = i * (width + gap)
        d.text(x, 90, name, 17, INK, weight=700)
        d.text(x, 112, state, 13)
        point = lambda depth, k: (x + 66 + (width - 80) * (k + 0.5) / 2 ** depth, tops[depth])
        for depth in range(1, 4):
            for k in range(2 ** depth):
                reached = any(leaf >> (3 - depth) == k for leaf in leaves)
                (x1, y1), (x2, y2) = point(depth - 1, k // 2), point(depth, k)
                parent = any(leaf >> (4 - depth) == k // 2 for leaf in leaves)
                if reached or parent:
                    d.line(x1, y1, x2, y2, BLUE if reached else "#b9bec4")
                if reached:
                    d.dot(x2, y2, BLUE)
                elif parent and not cut:
                    d.dot(x2, y2, "#ffffff", GRAY)
                elif parent:
                    d.text(x2, y2 + 5, "×", 18, ORANGE, "middle", 700)
        d.dot(*point(0, 0), INK)
        for depth, label in enumerate(levels, 1):
            d.text(x, tops[depth] + 5, label, 13)
        for j, (label, value) in enumerate(facts):
            y = 344 + j * 46
            d.line(x, y - 20, x + width, y - 20)
            d.text(x, y, label, 13)
            d.text(x, y + 19, value, 14, INK, weight=700 if label == "역할" else 400)
    d.dot(6, 541, BLUE)
    d.text(18, 546, "계산하는 가지", 13)
    d.text(126, 547, "×", 18, ORANGE, "middle", 700)
    d.text(138, 546, "더 볼 필요가 없다고 증명해 잘라 낸 가지", 13)
    d.dot(404, 541, "#ffffff", GRAY)
    d.text(416, 546, "비교만 하고 고르지 않은 후보", 13)
    d.notes(572, ["기술 대안을 검토한 논리의 순서이며 개발한 시간의 순서가 아님. CP-SAT(12/22)는 규칙 기반 전환(12/17) 뒤에 만들었고, 두 엔진의 역할을 나눈 근거로 썼다.",
                  "60대 1건은 공통 60대에서 납기를 v0.5보다 악화시키지 않는 문제(E047). 4건은 다른 개발 주문(E041). 두 엔진의 시간은 속도 배수로 비교하지 않는다."])
    return d.svg(600)


def cause():
    d = Drawing("P21. 세 규칙이 맞물려 생긴 문제와 해결 원리", "각 규칙은 다른 문제를 막으려고 만들어졌고, 함께 움직이면서 막힌 차를 도착한 차로 다루게 됐다(셋업 전략, AGV-05, E029)")
    columns = [
        ("AGV 경로 판정", "AGV끼리 부딪히지 않게", "120cm 앞의 간격만 봄", "꺾는 지점 앞 통로에 멈춤"),
        ("5초 강제 도착 처리", "막힌 차 때문에 생기는 교착 방지", "5초 멈추면 \"도착\"으로 알림", "오지 않은 차가 도착으로 기록됨"),
        ("코어 전역 대기", "확인되지 않은 결과로 결정하지 않게", "확인이 없으면 코어 전체를 멈춤", "그 차를 기다리며 무관한 셀도 멈춤"),
    ]
    width, gap = 366, 31
    for i, (name, purpose, rule, effect) in enumerate(columns):
        x = i * (width + gap)
        d.rect(x, 78, width, 88, "#f4f5f6", "#8b8f94", 6)
        d.text(x + 14, 103, f"{i + 1}. {name}", 16, INK, weight=700)
        d.text(x + 14, 127, "만든 이유: " + purpose, 14)
        d.text(x + 14, 149, "규칙: " + rule, 14)
        d.line(x + width / 2, 166, x + width / 2, 188, SOFT, True)
        d.rect(x, 190, width, 46, "#ffe9e4", "#c5301a", 6)
        d.text(x + 14, 218, effect, 15, INK, weight=700)
        if i < 2:
            d.line(x + width + 2, 213, x + width + gap - 2, 213, SOFT, True)
    d.line(WIDTH / 2, 236, WIDTH / 2, 260, SOFT, True)
    d.rect(0, 262, WIDTH, 46, "#ffe9e4", "#c5301a", 6)
    d.text(WIDTH / 2, 290, "실제 상태는 \"막힘\", 코어의 상태는 \"도착\". 병목 셀 MRG-01이 약 19분(1,124초) 비었다", 16, INK, "middle", 700)
    fixes = [
        (0, 1, "#e2edff", "#1f5fbf", "물류 쪽 수정, PR 55 (홍인기)", "꺾거나 서는 지점까지만 판정", "main 병합. 첫 실행에서 60초 넘는 통로 정지 0건"),
        (1, 2, "#e2edff", "#1f5fbf", "코어 쪽 개선, 막힘 알림 (본인 승인, AI 구현)", "막힘과 도착을 구분하고, 막힌 차와 자리만 기다리며 나머지 생산은 계속함", "코어 독립 시험 통과, main 미병합. 화면 연결과 실제 Unreal 실행은 미검증"),
    ]
    d.text(0, 344, "해결 원리", 16, INK, weight=700)
    for start, count, fill, stroke, name, how, state in fixes:
        x, w = start * (width + gap), count * width + (count - 1) * gap
        d.rect(x, 358, w, 92, fill, stroke, 6)
        d.text(x + 14, 384, name, 15, INK, weight=700)
        d.text(x + 14, 408, how, 14, INK)
        d.text(x + 14, 432, state, 13)
    d.notes(478, ["예측과 실행의 차이 4,495초 가운데 이 문제가 차지하는 몫은 아직 나누지 못했다."])
    return d.svg(486)


def process():
    """전체 완료시간 차이가 작은 두 실행의 공정별 작업 완료 시각 차이."""
    with open(PLAN / "results" / "raw" / "E029" / "process_diff.csv", encoding="utf-8") as file:
        rows = list(csv.DictReader(file))
    d = Drawing("P21. 전체 완료시간은 비슷해도 공정별 시각은 달랐다",
                "공통 60대, v0.5, 전략마다 1회(E029). 같은 차량과 공정끼리 비교한 작업 완료 시각의 차이(실행 - 예측, 분)")
    names = ("TRIM", "MRG", "FLEX", "FINAL", "INSP")
    left, width, low, high = 150, 700, -80, 100
    place = lambda minute: left + (minute - low) / (high - low) * width
    y = 92
    for strategy in ("MAKESPAN", "BALANCE"):
        group = [row for row in rows if row["strategy"] == strategy]
        total = max(int(row["end_actual"]) for row in group) - max(int(row["end_plan"]) for row in group)
        moved = sum(row["same_cell"] == "0" for row in group)
        far = sum(abs(int(row["end_diff"])) > 1200 for row in group)
        d.text(0, y, f"{STRATEGY[strategy]} 전략 ({group[0]['run_id']}): 전체 완료 +{number(total)}초", 16, INK, weight=700)
        d.text(WIDTH, y, f"20분 넘게 어긋난 작업 {far}건, 셀이 바뀐 작업 {moved}건 (300건 중)", 14, INK, "end")
        top = y + 16
        y += 40
        for name in names:
            values = [int(row["end_diff"]) / 60 for row in group if row["process"] == name]
            d.text(left - 14, y + 5, name, 14, INK, "end")
            d.line(left, y, left + width, y)
            d.rect(place(min(values)), y - 7, place(max(values)) - place(min(values)), 14, "#a9c8ee", radius=4)
            middle = statistics.median(values)
            d.rect(place(middle) - 3, y - 11, 6, 22, BLUE)
            d.text(left + width + 18, y + 5, f"{min(values):.1f} ~ {max(values):.1f}분, 중앙값 {middle:.1f}분", 14, INK)
            y += 32
        d.line(place(total / 60), top, place(total / 60), y - 12, ORANGE)
        for tick in range(low, high + 1, 20):
            d.text(place(tick), y + 6, f"{tick}", 13, SOFT, "middle")
        y += 52
    d.legend(0, y - 6, [("#a9c8ee", "차량 60대의 최소~최대"), (BLUE, "중앙값"), (ORANGE, "전체 완료시간의 차이")])
    d.notes(y + 24, ["완료시간 전략은 MRG(병목)까지 약 19분 늦었다가 마지막 4대의 셀 배정이 바뀌며 뒤 공정에서 회복했다. 균형 전략의 +3초도 지연과 단축이 상쇄된 값이다.",
                     "셋업 전략의 +4,495초(약 75분)는 다른 실행(R-20261222-061)이다. 차이에는 셀 배정과 순서가 달라진 효과가 들어 있으며 모두 오류라는 뜻은 아니다."])
    return d.svg(y + 54)


def diagnosis():
    d = Drawing("P21. 예측과 실행을 비교하는 방법의 AS-IS와 TO-BE", "최종 KPI가 비슷해도 만들어지는 과정까지 같다고 볼 수 없다는 판단에서 비교 범위를 넓혔다")
    half = 560
    d.text(0, 90, "AS-IS: 최종 KPI만 비교", 17, INK, weight=700)
    d.rect(0, 104, half, 62, "#f4f5f6", "#8b8f94", 6)
    d.text(14, 130, "전체 완료시간과 전략별 KPI", 16, INK, weight=700)
    d.text(14, 152, "완료시간 전략 +278초(0.5%), 균형 전략 +3초(0.0%)", 14)
    d.line(half / 2, 166, half / 2, 190, SOFT, True)
    d.rect(0, 192, half, 62, "#ffe9e4", "#c5301a", 6)
    d.text(14, 218, "거의 일치한다고 판단할 수 있음", 16, INK, weight=700)
    d.text(14, 240, "지연과 단축이 상쇄되면 공정의 차이가 드러나지 않음", 14)
    x = WIDTH - half
    d.text(x, 90, "TO-BE: 네 단계로 내려가며 비교", 17, INK, weight=700)
    levels = [
        ("1. 전체 KPI", "완료시간, 납기, 셋업", "어느 전략이 얼마나 다른지"),
        ("2. 공정별, 셀별", "시작과 완료 시각, 작업과 대기", "완료시간 전략의 MRG는 마지막 작업이 약 19분 늦음"),
        ("3. 차량별 사건", "셀 배정, 순서, 도착, 작업 시작", "셀이 바뀐 차를 따로 구분"),
        ("4. 병목 상태", "빈 시간, 막힘, 상쇄된 양", "셋업 전략에서 MRG-01이 1,124초 빔"),
    ]
    for i, (name, what, found) in enumerate(levels):
        y = 104 + i * 86
        d.rect(x, y, half, 62, "#e2edff", "#1f5fbf", 6)
        d.text(x + 14, y + 26, name, 16, INK, weight=700)
        d.text(x + 170, y + 26, what, 14, INK)
        d.text(x + 170, y + 48, found, 13)
        d.line(x + half / 2, y + 62, x + half / 2, y + 84, SOFT, True)
    d.rect(x, 448, half, 62, "#dcf3ec", "#0f7a5a", 6)
    d.text(x + 14, 474, "물리적 제약과 설계 충돌을 구분", 16, INK, weight=700)
    d.text(x + 14, 496, "경로 판정, 5초 강제 도착, 코어 전역 대기의 맞물림을 찾음(셋업 전략)", 14)
    d.notes(540, ["공통 60대, v0.5, 전략마다 1회 실행한 결과다(E029). AGV 정체 시간은 실적에 사건이 없어 아직 자동으로 비교하지 못한다."])
    return d.svg(548)


if __name__ == "__main__":
    data = load()[0]
    files = {"P21-kpi": p21(data), "P25-kpi": p25(data), "P14-kpi": p14(data), "P24-kpi": p24(data), "P14-search": search(), "P21-cause": cause(),
             "P21-process": process(), "P21-diagnosis": diagnosis()}
    paths = {IMAGES / f"{name}.svg": text for name, text in files.items()}
    if "--check" in sys.argv[1:]:
        stale = [path.name for path, text in paths.items() if not path.exists() or path.read_text(encoding="utf-8") != text]
        print("다시 만들어야 합니다: " + ", ".join(stale) if stale else "발표용 그래프가 원본과 같습니다.")
        sys.exit(1 if stale else 0)
    for path, text in paths.items():
        path.write_text(text, encoding="utf-8")
