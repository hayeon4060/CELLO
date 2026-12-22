"""v0.6 독립 Holdout 24개(와 기록용 300대 2개)를 results/v0.6/holdout_protocol.md의 기준으로 판정한다.
holdout을 만들기 전에 작성했다. 기준은 protocol에서 그대로 옮겼고, Gap은 반올림하지 않은 값으로 판정한다.
사용: python3 judge.py <run.sh의 결과 폴더> <spec 폴더>   (summary.csv, summary.json을 이 파일 옆에 쓴다)"""
import csv
import json
import re
import statistics
import sys
from pathlib import Path

LIMIT_MS = {10: 5000, 30: 5000, 60: 5000, 120: 15000}


def lines(path):
    return [json.loads(x) for x in path.read_text(encoding="utf-8").splitlines() if x.strip()] if path.exists() else []


def judge(base, specs):
    lb = {r["case"]: r for r in lines(base / "lb.jsonl")}
    exact = {r["case"]: r for r in lines(base / "exact10.jsonl")}
    errors = {}
    for r in lines(base / "verify.jsonl"):
        try:
            bad = len(json.loads(r["out"])["errors"])
        except (ValueError, KeyError):
            bad = None
        errors.setdefault(r["scenario"], []).append((r["file"], bad))
    rows = []
    for path in sorted((base / "ev").glob("*.jsonl")):
        d = json.loads(path.read_text(encoding="utf-8"))
        name, n = d["scenario_id"], d["v06"]["vehicles"]
        spec = json.loads((specs / name / "spec.json").read_text(encoding="utf-8"))
        old = {r["strategy"] + r["ruleSetVersion"][:3]: r["kpi"] for r in lines(base / "reg" / name / "results.jsonl")}
        proven = exact.get(name, {}).get("status") == "OPTIMAL"
        reference = (exact[name]["obj"] if proven else None) if n == 10 else lb[name]["lb"]
        gap = lambda k: None if reference is None else 100 * (d[k]["makespanSec"] - reference) / reference
        a, b, f = d["v06"], d["v05"], d["fifo"]
        v4 = old["MAKESPAN0.4"]
        checked = errors.get(name, [])
        row = dict(scenario_id=name, vehicles=n, mix=spec["mix"], batch=spec["batch"], option=spec["opt"], due=spec["due"],
                   reference_kind="CP-SAT OPTIMAL" if n == 10 else "증명된 하한", reference_sec=reference, bound_source=lb[name]["source"],
                   lower_bound_sec=lb[name]["lb"], fifo_sec=f["makespanSec"], v03_sec=old["MAKESPAN0.3"]["makespanSec"], v04_sec=v4["makespanSec"],
                   v05_sec=b["makespanSec"], v06_sec=a["makespanSec"], v06_used=d["v06_used"],
                   improvement_vs_fifo_pct=100 * (f["makespanSec"] - a["makespanSec"]) / f["makespanSec"], gap_v05_pct=gap("v05"), gap_v06_pct=gap("v06"),
                   late_fifo=f["lateCount"], late_v04=v4["lateCount"], late_v05=b["lateCount"], late_v06=a["lateCount"],
                   tardiness_fifo=f["totalTardinessSec"], tardiness_v04=v4["totalTardinessSec"], tardiness_v05=b["totalTardinessSec"], tardiness_v06=a["totalTardinessSec"],
                   setup_fifo=f["setupCount"], setup_v06=a["setupCount"], setup_sec_fifo=f["setupTotalSec"], setup_sec_v06=a["setupTotalSec"],
                   uph_fifo=f["uph"], uph_v06=a["uph"], ms_cold_v06=a["msCold"], ms_median5_v06=a["msWarmMedian5"], ms_median5_fifo=f["msWarmMedian5"],
                   verifier_files=len(checked), verifier_errors=sum(x or 0 for _, x in checked), verifier_unreadable=sum(x is None for _, x in checked))
        row["c1_gap2"] = None if row["gap_v06_pct"] is None else row["gap_v06_pct"] <= 2
        row["c2_feasible"] = a["completed"] == n and a["violations"] == 0
        row["c3_makespan"] = a["makespanSec"] <= b["makespanSec"]
        row["c4_due"] = a["lateCount"] <= b["lateCount"] and a["totalTardinessSec"] <= b["totalTardinessSec"]
        row["c5_time"] = a["msWarmMedian5"] <= LIMIT_MS[n] if n in LIMIT_MS else None
        row["judged"] = n in LIMIT_MS
        row["pass"] = all(row[c] is True for c in ("c1_gap2", "c2_feasible", "c3_makespan", "c4_due", "c5_time")) if n in LIMIT_MS else None
        row["due_regression_v05"] = b["lateCount"] > v4["lateCount"] or b["totalTardinessSec"] > v4["totalTardinessSec"]
        row["due_regression_v06"] = a["lateCount"] > v4["lateCount"] or a["totalTardinessSec"] > v4["totalTardinessSec"]
        rows.append(row)
    return sorted(rows, key=lambda r: [int(x) if x.isdigit() else x for x in re.split(r"(\d+)", r["scenario_id"])])


def stat(values):
    v = [x for x in values if x is not None]
    return dict(count=len(v), mean=statistics.mean(v), median=statistics.median(v), min=min(v), max=max(v)) if v else dict(count=0)


def total(rows):
    out = dict(scenarios=len(rows), passed=sum(r["pass"] is True for r in rows))
    for c in ("c1_gap2", "c2_feasible", "c3_makespan", "c4_due", "c5_time"):
        out[c] = sum(r[c] is True for r in rows)
    out["unproven"] = sum(r["c1_gap2"] is None for r in rows)
    out["gap_under_1"] = sum(r["gap_v06_pct"] is not None and r["gap_v06_pct"] < 1 for r in rows)
    out["gap_v06_pct"], out["gap_v05_pct"] = stat(r["gap_v06_pct"] for r in rows), stat(r["gap_v05_pct"] for r in rows)
    out["improvement_vs_fifo_pct"] = stat(r["improvement_vs_fifo_pct"] for r in rows)
    out["better_than_fifo"] = sum(r["v06_sec"] < r["fifo_sec"] for r in rows)
    out["worse_than_fifo"] = sum(r["v06_sec"] > r["fifo_sec"] for r in rows)
    out["better_than_v05"] = sum(r["v06_sec"] < r["v05_sec"] for r in rows)
    out["due_regression_v05"] = sum(r["due_regression_v05"] for r in rows)
    out["due_regression_v06"] = sum(r["due_regression_v06"] for r in rows)
    out["ms_median5_v06"] = stat(r["ms_median5_v06"] for r in rows)
    return out


def main():
    rows = judge(Path(sys.argv[1]), Path(sys.argv[2]))
    here = Path(sys.argv[3]) if len(sys.argv) > 3 else Path(__file__).parent
    with open(here / "summary.csv", "w", newline="", encoding="utf-8") as fp:
        w = csv.DictWriter(fp, rows[0], lineterminator="\n")
        w.writeheader()
        w.writerows(rows)
    judged = [r for r in rows if r["judged"]]
    out = dict(judged=total(judged), by_size={n: total([r for r in judged if r["vehicles"] == n]) for n in LIMIT_MS if any(r["vehicles"] == n for r in judged)})
    (here / "summary.json").write_text(json.dumps(out, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    print(json.dumps(out["judged"], ensure_ascii=False, indent=1))


main()
