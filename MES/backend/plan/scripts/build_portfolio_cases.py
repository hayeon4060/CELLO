#!/usr/bin/env python3
"""docs/portfolio_cases.json에서 사례 문서와 AS-IS / TO-BE 구조도를 만든다.

사용: python3 scripts/build_portfolio_cases.py [--check] [--html 파일]
만드는 파일: docs/portfolio_cases.md, docs/images/portfolio/<ID>.svg
--check는 파일을 쓰지 않고, 만든 결과와 다르면 1로 끝난다.
--html은 같은 내용을 한 페이지로 보는 HTML을 따로 쓴다(저장소에는 넣지 않는다).
"""
import html
import json
import re
import sys
import unicodedata
from pathlib import Path

DOCS = Path(__file__).resolve().parents[4] / "docs"
SOURCE = DOCS / "portfolio_cases.json"
OUTPUT = DOCS / "portfolio_cases.md"
IMAGES = DOCS / "images" / "portfolio"

# 상자 종류: (채움, 테두리, 점선, 표시할 말)
KINDS = {
    "keep": ("#ffffff", "#8b8f94", False, ""),
    "problem": ("#ffe9e4", "#c5301a", False, "문제"),
    "removed": ("#f1f1f1", "#8b8f94", False, "제거"),
    "changed": ("#e2edff", "#1f5fbf", False, "변경"),
    "added": ("#dcf3ec", "#0f7a5a", False, "추가"),
    "pending": ("#fff6db", "#9a6700", True, "후보·미실행"),
}
INK, SOFT, LINE = "#16181b", "#565b61", "#8b8f94"
FONT = "'Noto Sans KR','Malgun Gothic','Apple SD Gothic Neo',sans-serif"
LABEL, COLUMN, GAP, PAD = 132, 350, 30, 12

INTRO = """# 핵심 사례의 AS-IS / TO-BE

`docs/portfolio_master.md`의 주요 기술적 의사결정을 같은 형식으로 정리한 문서다. 사례마다 AS-IS, Problem, Decision, TO-BE, Validation의 다섯 단계를 두고, AS-IS와 TO-BE는 같은 줄끼리 비교할 수 있게 한 그림에 나란히 그린다.

이 문서와 그림은 직접 고치지 않는다. `docs/portfolio_cases.json`을 고친 뒤 `MES/backend/plan/scripts/build_portfolio_cases.py`로 다시 만든다.

- **그림의 표시:** 문제(빨강), 제거(회색 취소선), 변경(파랑), 추가(초록), 후보·미실행(노랑 점선). 표시가 없는 상자는 그대로 유지한 부분이다. 점선은 아직 만들지 않았거나 실행하지 않은 것이다.
- **상태:** 초기 구상, 구현 완료, 검증 완료, 후보를 구분해 적는다. 검토만 한 대안은 구현한 것처럼 쓰지 않는다.
- **수치:** 실험 번호(E)는 `MES/backend/plan/results/experiment_master.csv`에서 찾을 수 있다. 재지 않은 값은 "미측정"으로 둔다.
- 새 핵심 사례는 새 항목으로, 같은 사례의 뒷이야기는 기존 항목에 더한다. "본인"은 정예림이다.
"""


def width(text, size):
    return sum(size if unicodedata.east_asian_width(c) in "WF" else size * 0.56 for c in text)


def wrap(text, limit, size):
    lines, current = [], ""
    for word in text.split():
        trial = f"{current} {word}".strip()
        if current and width(trial, size) > limit:
            lines.append(current)
            current = word
        else:
            current = trial
    return lines + [current] if current else lines


def layout(node, box):
    tag = KINDS[node["kind"]][3]
    first = box - 2 * PAD - (width(tag, 12) + 10 if tag else 0)
    title = wrap(node["title"], first, 15)
    detail = wrap(node["detail"], box - 2 * PAD, 13)
    return title, detail, 2 * PAD + 20 * len(title) + 18 * len(detail)


def parts(node):
    """한 칸을 (왼쪽 위치, 너비, 상자) 목록으로 바꾼다. split이면 상자 두 개를 나란히 둔다."""
    if "split" not in node:
        return [(0, COLUMN, node)]
    half = (COLUMN - 12) / 2
    return [(i * (half + 12), half, child) for i, child in enumerate(node["split"])]


def svg(case):
    columns, rows = case["cols"], case["rows"]
    if any(len(column["nodes"]) != len(rows) for column in columns):
        raise SystemExit(f"{case['id']}: 줄 수가 다릅니다.")
    total = LABEL + len(columns) * COLUMN + (len(columns) - 1) * GAP + 8
    out, esc = [], html.escape
    heads = [wrap(column["sub"], COLUMN, 13) for column in columns]
    top = 34 + 18 * max(map(len, heads)) + 8
    heights = [max(layout(child, box)[2] for column in columns for _, box, child in parts(column["nodes"][r])) for r in range(len(rows))]
    bottom = top + sum(heights) + 26 * (len(rows) - 1) + 8

    def text(x, y, value, size, color=INK, weight=400, extra=""):
        out.append(f'<text x="{x:g}" y="{y:g}" font-size="{size}" font-weight="{weight}" fill="{color}"{extra}>{esc(value)}</text>')

    for c, column in enumerate(columns):
        x = LABEL + c * (COLUMN + GAP)
        text(x, 20, column["head"], 18, weight=700)
        for i, line in enumerate(heads[c]):
            text(x, 40 + 18 * i, line, 13, SOFT)
    y = top
    for r, row in enumerate(rows):
        for i, line in enumerate(wrap(row, LABEL - 16, 14)):
            text(0, y + 24 + 18 * i, line, 14, SOFT, 600)
        for c, column in enumerate(columns):
            left = LABEL + c * (COLUMN + GAP)
            for dx, box, node in parts(column["nodes"][r]):
                fill, stroke, dashed, tag = KINDS[node["kind"]]
                x = left + dx
                title, detail, _ = layout(node, box)
                dash = ' stroke-dasharray="6 4"' if dashed else ""
                out.append(f'<rect x="{x:g}" y="{y}" width="{box:g}" height="{heights[r]}" rx="5" fill="{fill}" stroke="{stroke}" stroke-width="1.5"{dash}/>')
                strike = ' text-decoration="line-through"' if node["kind"] == "removed" else ""
                for i, line in enumerate(title):
                    text(x + PAD, y + PAD + 14 + 20 * i, line, 15, INK, 600, strike)
                for i, line in enumerate(detail):
                    text(x + PAD, y + PAD + 13 + 20 * len(title) + 18 * i, line, 13, SOFT)
                if tag:
                    text(x + box - PAD, y + PAD + 12, tag, 12, stroke, 700, ' text-anchor="end"')
                if r + 1 < len(rows):
                    mid, end = x + box / 2, y + heights[r] + 26
                    out.append(f'<path d="M{mid:g} {end - 25}V{end - 8}" stroke="{LINE}" stroke-width="1.5"/>'
                               f'<path d="M{mid - 5:g} {end - 9}h10l-5 7z" fill="{LINE}"/>')
        y += heights[r] + 26
    label = esc(f"{case['name']}의 AS-IS와 TO-BE 비교. {case['claim']}", quote=True)
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-12 -8 {total + 20} {bottom + 12}" width="{total + 20}" height="{bottom + 12}" '
            f'role="img" aria-label="{label}" font-family="{FONT}">\n<rect x="-12" y="-8" width="{total + 20}" height="{bottom + 12}" fill="#ffffff"/>\n'
            + "\n".join(out) + "\n</svg>\n")


def table(header, rows):
    return ["| " + " | ".join(header) + " |", "|" + "---|" * len(header)] + ["| " + " | ".join(row) + " |" for row in rows]


ALTERNATIVES = ["대안", "장점", "단점·위험", "판단"]
VALIDATION = ["지표", "AS-IS", "TO-BE", "조건과 근거"]


def markdown(cases):
    out = [INTRO, *table(["ID", "사례", "상태"], [[c["id"], c["name"], c["status"]] for c in cases]), ""]
    for case in cases:
        out += [f"## {case['id']}. {case['name']}", "", f"**{case['claim']}**", "", f"{case['cat']} / 상태: {case['status']}", "",
                "### AS-IS와 TO-BE", "", f"![{case['name']}의 AS-IS와 TO-BE](images/portfolio/{image(case)})", "",
                "### Problem", "", *case["problem"], "",
                "### Decision", "", case["why"], "", *table(ALTERNATIVES, case["alts"]), "",
                "### Validation", "", *table(VALIDATION, case["val"]), "", *[f"- {note}" for note in case["notes"]], "",
                "**누가 했나**", "", *[f"- **{who}:** {what}" for who, what in case["who"]], "", f"근거: {case['ev']}", ""]
    return "\n".join(out)


def image(case):
    return case["id"].replace("·", "-") + ".svg"


def rich(value):
    value = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", html.escape(value))
    return re.sub(r"`(.+?)`", r"<small>\1</small>", value)


def page(cases, updated):
    def grid(header, rows):
        body = "".join("<tr>" + "".join(f"<td>{rich(cell)}</td>" for cell in row) + "</tr>" for row in rows)
        return '<table class="stack"><thead><tr>' + "".join(f"<th>{h}</th>" for h in header) + f"</tr></thead><tbody>{body}</tbody></table>"

    def slug(case):
        return image(case)[:-4].lower()

    sections = "".join(f"""<section id="{slug(c)}"><p class="meta">{c['id']} / {c['cat']}</p><h2>{rich(c['name'])}</h2>
<p class="claim">{rich(c['claim'])}</p><p class="state">{rich(c['status'])}</p>
<div class="scroll figure" tabindex="0">{svg(c)}</div>
<div class="two"><div><h3>Problem</h3>{''.join(f'<p>{rich(p)}</p>' for p in c['problem'])}</div><div><h3>Decision</h3><p>{rich(c['why'])}</p></div></div>
<h4>비교한 대안</h4>{grid(ALTERNATIVES, c['alts'])}
<h3>Validation</h3>{grid(VALIDATION, c['val'])}<ul>{''.join(f'<li>{rich(n)}</li>' for n in c['notes'])}</ul>
<h4>누가 했나</h4><dl>{''.join(f'<dt>{w}</dt><dd>{rich(t)}</dd>' for w, t in c['who'])}</dl><p class="meta">근거: {rich(c['ev'])}</p></section>""" for c in cases)
    index = "".join(f'<li><a href="#{slug(c)}"><b>{rich(c["name"])}</b><span>{rich(c["status"])}</span></a></li>' for c in cases)
    return PAGE.replace("{{index}}", index).replace("{{sections}}", sections).replace("{{updated}}", updated).replace("{{count}}", str(len(cases)))


PAGE = """<!DOCTYPE html><html lang="ko"><head><meta charset="utf-8"><title>핵심 사례 구조도</title>
<meta name="claude:search" content="기술 의사결정 사례의 AS-IS와 TO-BE 구조도, 대안 비교, 전후 수치를 모은 포트폴리오 페이지. 사례 목록에서 골라 흐름도를 나란히 비교한다. portfolio case study, before and after architecture diagrams.">
<meta name="viewport" content="width=device-width,initial-scale=1">
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Noto+Sans+KR:wght@400;600;700&display=swap">
<style>
:root{color-scheme:light dark;--bg:light-dark(#e9eaec,#141517);--card:light-dark(#fff,#1e2023);--ink:light-dark(#111214,#ededee);--soft:light-dark(#54585e,#a9adb3);--line:light-dark(#c9ccd0,#3a3d42);--hot:light-dark(#c23a00,#ff7a3d)}
:root[data-theme=light]{color-scheme:light}:root[data-theme=dark]{color-scheme:dark}
*{box-sizing:border-box;min-width:0}html{scroll-padding-top:16px}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.6 'Noto Sans KR','Malgun Gothic',sans-serif;overflow-x:clip;word-break:keep-all;overflow-wrap:anywhere}
header,main{max-width:1240px;margin:auto;padding:clamp(24px,4vw,48px) max(16px,3vw)}
h1{font-size:clamp(32px,5vw,48px);line-height:1.1;margin:0 0 12px}header p{max-width:62ch;margin:0 0 24px}
header ol{list-style:none;margin:0;padding:0;border-top:2px solid var(--ink)}
header a{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1fr);gap:4px 24px;padding:12px 0;border-bottom:1px solid var(--line);color:inherit;text-decoration:none}
header a:hover b{color:var(--hot)}a:focus-visible,.scroll:focus-visible{outline:2px solid var(--hot);outline-offset:2px}header span{color:var(--soft)}
main{padding-top:0}section{background:var(--card);padding:clamp(20px,3vw,40px);margin-bottom:24px;border-radius:6px}
h2{font-size:clamp(24px,3vw,32px);line-height:1.25;margin:0 0 8px}h3{font-size:20px;margin:28px 0 8px}h4{font-size:16px;margin:24px 0 8px}
.meta{color:var(--soft);font-size:14px;margin:0 0 4px}.claim{font-size:18px;margin:0 0 4px;max-width:62ch}.state{color:var(--hot);font-weight:600;margin:0 0 20px}
.scroll{overflow-x:auto}.figure{background:#fff;border:1px solid var(--line);border-radius:6px}.figure svg{display:block;max-width:100%;min-width:760px;height:auto;margin:auto}
#p21 .figure svg,#p24 .figure svg{min-width:1080px}
.two{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1.4fr);gap:32px}.two p{margin:0 0 8px}small{color:var(--soft);font-size:14px}
table{border-collapse:collapse;width:100%;font-size:15px;line-height:1.5}th,td{text-align:left;vertical-align:top;padding:9px 16px 9px 0;border-bottom:1px solid var(--line)}th{color:var(--soft);font-weight:600;border-bottom:2px solid var(--ink)}
dl{display:grid;grid-template-columns:5em minmax(0,1fr);gap:4px 12px;margin:0 0 20px}dt{font-weight:600}dd{margin:0}ul{padding-left:20px}
@media(max-width:700px){.two,header a{grid-template-columns:minmax(0,1fr);gap:0}.stack thead{display:none}.stack tr{display:grid;padding-block:10px;border-bottom:1px solid var(--line)}.stack td{display:flow-root;border:0;padding:3px 0;padding-inline-start:7em}.stack td::before{content:attr(data-l);float:inline-start;width:6.5em;margin-inline-start:-7em;color:var(--soft)}}
</style></head><body><header><h1>핵심 사례 구조도</h1>
<p>기술적 의사결정 {{count}}개의 전후 구조를 같은 줄끼리 비교합니다. 점선 상자는 아직 만들지 않았거나 실행하지 않은 부분입니다. {{updated}} 기준.</p><ol>{{index}}</ol></header><main>{{sections}}</main>
<script>{document.querySelectorAll('.stack').forEach(t=>{const h=[...t.querySelectorAll('th')].map(x=>x.textContent);t.querySelectorAll('tbody tr').forEach(r=>[...r.cells].forEach((c,i)=>c.dataset.l=h[i]))})}</script></body></html>
"""


if __name__ == "__main__":
    data = json.loads(SOURCE.read_text(encoding="utf-8"))
    files = {OUTPUT: markdown(data["cases"])}
    files.update({IMAGES / image(case): svg(case) for case in data["cases"]})
    if "--check" in sys.argv[1:]:
        stale = [path.name for path, text in files.items() if not path.exists() or path.read_text(encoding="utf-8") != text]
        print("다시 만들어야 합니다: " + ", ".join(stale) if stale else "사례 문서와 그림이 원본과 같습니다.")
        sys.exit(1 if stale else 0)
    IMAGES.mkdir(parents=True, exist_ok=True)
    for path, text in files.items():
        path.write_text(text, encoding="utf-8")
    if "--html" in sys.argv[1:]:
        Path(sys.argv[sys.argv.index("--html") + 1]).write_text(page(data["cases"], data["updated"]), encoding="utf-8")
