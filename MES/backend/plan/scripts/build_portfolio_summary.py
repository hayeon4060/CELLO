#!/usr/bin/env python3
"""docs/portfolio_master.md의 표에서 6개 열만 뽑아 docs/portfolio_summary.md를 만든다.

사용: python3 scripts/build_portfolio_summary.py [--check]
--check는 파일을 쓰지 않고, 요약이 원본과 다르면 1로 끝난다.
"""
import sys
from pathlib import Path

DOCS = Path(__file__).resolve().parents[4] / "docs"
MASTER = DOCS / "portfolio_master.md"
SUMMARY = DOCS / "portfolio_summary.md"
COLUMNS = ["날짜", "핵심 사례", "상황 및 문제 발견", "판단 근거 및 이유", "의사결정 및 대응", "핵심 성과 및 정량적 결과"]
INTRO = """# Portfolio Summary

`docs/portfolio_master.md`에서 6개 열만 뽑은 요약이다. 직접 고치지 않고, 원본을 고친 뒤 `MES/backend/plan/scripts/build_portfolio_summary.py`로 다시 만든다.

`[ ]` 표시는 누가 제기하고 결정했는지와 판단 근거의 출처다. 검증 상태와 근거 자료는 원본에 있다. 따로 적지 않은 수치는 Java 예측 결과다.
"""


def cells(line):
    return [cell.strip() for cell in line.strip().strip("|").split("|")]


def build():
    lines = MASTER.read_text(encoding="utf-8").splitlines()
    start = next(i for i, line in enumerate(lines) if line.startswith("| 프로젝트 |"))
    header = cells(lines[start])
    groups = {}
    for line in lines[start + 2:]:
        if not line.startswith("|"):
            break
        row = cells(line)
        if len(row) != len(header):
            raise SystemExit(f"열 개수가 다릅니다({len(row)}): {line[:80]}")
        item = dict(zip(header, row))
        groups.setdefault(item["역량 카테고리"], []).append(item)
    out = [INTRO]
    for category, items in groups.items():
        out += [f"## {category}", "", "| " + " | ".join(COLUMNS) + " |", "|" + "---|" * len(COLUMNS)]
        out += ["| " + " | ".join(item[name] for name in COLUMNS) + " |" for item in items]
        out.append("")
    return "\n".join(out)


if __name__ == "__main__":
    text = build()
    if "--check" in sys.argv[1:]:
        same = SUMMARY.exists() and SUMMARY.read_text(encoding="utf-8") == text
        print("요약이 원본과 같습니다." if same else "요약이 원본과 다릅니다. 다시 만드세요.")
        sys.exit(0 if same else 1)
    SUMMARY.write_text(text, encoding="utf-8")
