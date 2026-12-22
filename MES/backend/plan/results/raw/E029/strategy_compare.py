"""공통 60대에서 전략별 KPI와 순위가 Java 예측과 Unreal 실행에서 어떻게 달라졌는지 계산한다.
사용: python3 strategy_compare.py  (plan_events와 actuals를 읽어 strategy_compare.csv를 쓴다)
KPI 식은 Java KpiCalculator와 같다. 가동률 편차는 같은 종류 셀의 가동률 최대와 최소의 차이 가운데 가장 큰 값(%p), 분모는 마지막 완료 시각이다.
투입 순서, 셀, AGV, 셀 안 순서의 '다름'은 같은 차량(과 공정)끼리 비교한 수다. 순위는 작을수록 좋은 지표는 오름차순, 최소 여유는 내림차순이다."""
import csv
import gzip
import json
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).parent


def summary(events):
    busy, entered, order = defaultdict(float), {}, defaultdict(list)
    out = dict(makespan_sec=0, setup_count=0, setup_time_sec=0, tardy=0, min_slack_sec=None)
    release, agv, cell = [], {}, {}
    for e in events:
        kind, vehicle = e["kind"], e.get("vehicleId")
        if kind == "vehicle.released":
            release.append(vehicle)
            agv[vehicle] = e["agvId"]
        elif kind == "vehicle.setup":
            out["setup_count"] += 1
            out["setup_time_sec"] += e["durationSec"]
            busy[e["cellId"]] += e["durationSec"]
        elif kind == "vehicle.cellIn":
            entered[vehicle, e["cellId"]] = e["t"]
            cell[vehicle, e["cellId"].split("-")[0]] = e["cellId"]
            order[e["cellId"]].append(vehicle)
        elif kind == "vehicle.cellOut":
            busy[e["cellId"]] += e["t"] - entered.pop((vehicle, e["cellId"]))
        elif kind == "vehicle.completed":
            out["makespan_sec"] = max(out["makespan_sec"], e["t"])
            slack = e["marginSec"]
            out["tardy"] += slack < 0
            out["min_slack_sec"] = slack if out["min_slack_sec"] is None else min(slack, out["min_slack_sec"])
    kinds = defaultdict(list)
    for name in {c for c in cell.values()} | CELLS:
        kinds[name.split("-")[0]].append(busy[name] / out["makespan_sec"])
    out["util_gap_pp"] = 100 * max(max(v) - min(v) for v in kinds.values())
    out["uph"] = 3600 * len(release) / out["makespan_sec"]
    place = {(v, c.split("-")[0]): (c, i) for c, line in order.items() for i, v in enumerate(line)}
    return out, release, agv, cell, place


CELLS = {f"{kind}-{i:02}" for kind, n in (("TRIM", 3), ("MRG", 2), ("FLEX", 3), ("FINAL", 2), ("INSP", 2)) for i in range(1, n + 1)}


def main():
    rows = []
    for path in sorted((HERE / "plan_events").glob("R-*.json.gz")):
        run, strategy = path.name[:-8].rsplit("-", 1)
        plan = summary(json.loads(gzip.decompress(path.read_bytes()))["events"])
        batches = sorted(json.loads((HERE / f"actuals_{run}.json").read_text(encoding="utf-8")), key=lambda b: b["seq"])
        real = summary([e for b in batches for e in b["events"]])
        row = dict(run_id=run, strategy=strategy)
        for key in plan[0]:
            row[key + "_plan"], row[key + "_actual"] = (round(x[0][key], 4) for x in (plan, real))
        row["release_position_changed"] = sum(a != b for a, b in zip(plan[1], real[1]))
        row["agv_changed_vehicles"] = sum(plan[2][v] != real[2][v] for v in plan[2])
        row["cell_changed_visits"] = sum(plan[3][k] != real[3][k] for k in plan[3])
        row["order_changed_visits"] = sum(plan[4][k] != real[4][k] and plan[3][k] == real[3][k] for k in plan[4])
        rows.append(row)
    for key, sign in (("makespan_sec", 1), ("setup_time_sec", 1), ("min_slack_sec", -1), ("util_gap_pp", 1)):
        for side in ("plan", "actual"):
            for rank, row in enumerate(sorted(rows, key=lambda r: sign * r[f"{key}_{side}"]), 1):
                row[f"rank_{key}_{side}"] = rank
    with open(HERE / "strategy_compare.csv", "w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, rows[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    for row in rows:
        print(row)


main()
