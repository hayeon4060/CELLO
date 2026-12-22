"""Bundle the six Claude canvas pages into one offline, clickable HTML mockup."""

from __future__ import annotations

import json
import re
from pathlib import Path

from render_preview import Element, FILES, ROOT, Tree


OUTPUT = ROOT / "CELLO-interactive.html"
RUNTIME = ROOT / "interactive_runtime.js"


def as_data(node: Element | str):
    if isinstance(node, str):
        return node
    return {
        "t": node.tag,
        "a": node.attrs,
        "c": [as_data(child) for child in node.children],
        "v": node.void,
    }


def collect():
    pages = {}
    for name in FILES:
        source = (ROOT / f"{name}.dc.html").read_text(encoding="utf-8")
        canvas = re.search(r"<x-dc>(.*?)</x-dc>", source, re.S).group(1)
        script = re.search(r'<script type="text/x-dc"[^>]*>(.*?)</script>', source, re.S).group(1)
        style = re.search(r"<style>(.*?)</style>", canvas, re.S).group(1)
        canvas = re.sub(r"<helmet>.*?</helmet>", "", canvas, count=1, flags=re.S)
        parser = Tree()
        parser.feed(canvas)
        pages[name] = {"style": style, "script": script, "tree": [as_data(child) for child in parser.root.children]}
    return pages


def main():
    # Escape '<' so canvas text cannot close the JSON script element.
    payload = json.dumps(collect(), ensure_ascii=False).replace("<", "\\u003c")
    runtime = RUNTIME.read_text(encoding="utf-8").replace("</script", "<\\/script")
    OUTPUT.write_text(
        '<!doctype html><html lang="ko"><head><meta charset="utf-8">'
        '<meta name="viewport" content="width=device-width,initial-scale=1">'
        '<title>CELLO MES · 동작하는 목업</title><style id="page-style"></style>'
        '</head><body><div id="app"></div><script type="application/json" id="pages">'
        + payload + '</script><script>' + runtime + '</script></body></html>\n',
        encoding="utf-8",
    )
    print(OUTPUT)


if __name__ == "__main__":
    main()
