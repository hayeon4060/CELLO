"""Export locally viewable snapshots from CELLO's Claude canvas sources.

Requires Python 3 and Node.js; no third-party packages. The source *.dc.html
files remain the editable canvas originals. Snapshots intentionally have no
interactive controls; re-export after editing the originals.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
from html import escape
from html.parser import HTMLParser
from pathlib import Path
import json
import re
import subprocess


ROOT = Path(__file__).resolve().parent
OUT = ROOT / "preview"
FILES = ["Login", "Main", "Orders", "Schedule", "Stats", "Master"]
MUSTACHE = re.compile(r"{{\s*([^}]+?)\s*}}")
NODE_EVAL = r"""
const fs = require('fs');
const src = fs.readFileSync(0, 'utf8');
class DCLogic {
  constructor() { this.state = {}; }
  setState(change) { Object.assign(this.state, change); }
}
const component = new Function('DCLogic', src + '\nreturn new Component({});')(DCLogic);
const overrides = JSON.parse(process.argv[1] || '{}');
Object.assign(component.state, overrides);
process.stdout.write(JSON.stringify(component.renderVals()));
"""


@dataclass
class Element:
    tag: str
    attrs: list[tuple[str, str | None]] = field(default_factory=list)
    children: list[Element | str] = field(default_factory=list)
    void: bool = False


class Tree(HTMLParser):
    VOID = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr"}

    def __init__(self):
        super().__init__(convert_charrefs=False)
        self.root = Element("root")
        self.stack = [self.root]

    def handle_starttag(self, tag, attrs):
        node = Element(tag, attrs, void=tag in self.VOID)
        self.stack[-1].children.append(node)
        if not node.void:
            self.stack.append(node)

    def handle_startendtag(self, tag, attrs):
        self.stack[-1].children.append(Element(tag, attrs, void=True))

    def handle_endtag(self, tag):
        for i in range(len(self.stack) - 1, 0, -1):
            if self.stack[i].tag == tag:
                del self.stack[i:]
                return

    def handle_data(self, data):
        self.stack[-1].children.append(data)

    def handle_entityref(self, name):
        self.stack[-1].children.append(f"&{name};")

    def handle_charref(self, name):
        self.stack[-1].children.append(f"&#{name};")


def resolve(key: str, scope: dict):
    value = scope
    for part in key.split("."):
        if isinstance(value, dict):
            value = value.get(part, "")
        else:
            return ""
    return value


def fill(template: str, scope: dict) -> str:
    return MUSTACHE.sub(lambda m: str(resolve(m.group(1), scope)), template)


def render(node: Element | str, scope: dict) -> str:
    if isinstance(node, str):
        return escape(fill(node, scope), quote=False) if "{{" in node else node
    attrs = dict(node.attrs)
    if node.tag == "sc-if":
        return "".join(render(child, scope) for child in node.children) if resolve(MUSTACHE.search(attrs.get("value", "")).group(1), scope) else ""
    if node.tag == "sc-for":
        key = MUSTACHE.search(attrs.get("list", "")).group(1)
        alias = attrs["as"]
        return "".join(
            render(child, {**scope, alias: item})
            for item in resolve(key, scope)
            for child in node.children
        )
    output_attrs = []
    for key, value in node.attrs:
        if key.lower().startswith("on") or key.startswith("hint-"):
            continue
        if value is None:
            output_attrs.append(key)
            continue
        value = fill(value, scope)
        if key == "disabled" and value.lower() in ("false", "", "none"):
            continue
        if key == "href" and value.endswith(".dc.html"):
            value = value.replace(".dc.html", ".html")
        output_attrs.append(f'{key}="{escape(value, quote=True)}"')
    opener = "<" + node.tag + (" " + " ".join(output_attrs) if output_attrs else "") + ">"
    return opener if node.void else opener + "".join(render(c, scope) for c in node.children) + "</" + node.tag + ">"


def export(name: str, suffix: str = "", state: dict | None = None):
    source = (ROOT / f"{name}.dc.html").read_text(encoding="utf-8")
    canvas = re.search(r"<x-dc>(.*?)</x-dc>", source, re.S).group(1)
    script = re.search(r'<script type="text/x-dc"[^>]*>(.*?)</script>', source, re.S).group(1)
    style = re.search(r"<style>(.*?)</style>", canvas, re.S).group(1)
    canvas = re.sub(r"<helmet>.*?</helmet>", "", canvas, count=1, flags=re.S)
    result = subprocess.run(["node", "-e", NODE_EVAL, json.dumps(state or {})], input=script, capture_output=True, text=True, encoding="utf-8", check=True)
    props = json.loads(result.stdout)
    parser = Tree()
    parser.feed(canvas)
    body = "".join(render(c, props) for c in parser.root.children)
    doc = f'<!doctype html>\n<html lang="ko"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>CELLO · {name}{suffix} 미리보기</title><style>{style}</style></head><body>{body}</body></html>\n'
    target = OUT / f"{name}{suffix}.html"
    target.write_text(doc, encoding="utf-8")
    return target


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--all", action="store_true", help="Export every board")
    args = ap.parse_args()
    OUT.mkdir(exist_ok=True)
    names = FILES if args.all else ["Orders", "Schedule"]
    for name in names:
        print(export(name))
    print(export("Schedule", "_fifo_deploy", {"sel": 0, "dlg": "dep"}))
    print(export("Schedule", "_compare", {"sel": 1, "dlg": "cmp"}))
    print(export("Schedule", "_workorder", {"sel": 1, "dlg": "wo"}))
    print(export("Schedule", "_fifo_workorder_risk", {"sel": 0, "dlg": "wo", "woPage": 1}))
    print(export("Orders", "_risk_detail", {"sel": 2}))
