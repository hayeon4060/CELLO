"""정확 모델과 독립된 일정 검사기(ortools·cello_cp를 쓰지 않는다).

Java Validator는 셀 점유·버퍼·AGV 대수·공정 순서만 보고, 이동·작업·셋업 '시간'은 보지 않는다.
이 검사기는 사건 파일의 모든 시간을 ExportInstance가 내보낸 입력과 대조하고 KPI를 다시 센다.
지연 배차(할 수 있는데 일부러 기다린 결정)도 센다. 위반이 아니라 해 공간 차이를 보는 값이다.
사용: python3 verify_schedule.py <정규화 입력 JSON> <사건 JSON>
"""
import json
import sys


def verify(d, events):
    cell = {c["id"]: i for i, c in enumerate(d["cells"])}
    model = {m: i for i, m in enumerate(d["models"])}
    veh = {v["id"]: v for v in d["vehicles"]}
    err = []

    def move(a, b):
        return d["move"][-1 + 1 if a == "IN" else cell[a] + 1][0 if b == "IN" else cell[b] + 1]

    ops, agv, done = {v: [] for v in veh}, {}, {}
    for e in events:
        v, k, t = e.get("vehicleId", ""), e["kind"], e["t"]
        if k == "vehicle.released":
            agv[v] = [e["agvId"], t, None]
        elif k == "agv.depart":
            ops[v].append({"cell": e["to"], "from": e["from"], "dep": t, "su": 0})
        elif k == "agv.arrive":
            ops[v][-1]["arr"] = t
        elif k == "vehicle.setup":
            ops[v][-1].update(st=t, su=e["durationSec"])
        elif k == "vehicle.cellIn":
            ops[v][-1].setdefault("st", t)
            ops[v][-1]["ws"] = t
        elif k == "vehicle.cellOut":
            ops[v][-1]["we"] = t
        elif k == "vehicle.completed":
            if v in done:
                err.append(f"{v} 완료 중복")
            done[v] = t

    on = {c: [] for c in cell}
    for vid, v in veh.items():
        o = ops[vid]
        if vid not in done or len(o) != len(v["flow"]) or any("we" not in x or "arr" not in x for x in o):
            err.append(f"{vid} 미완료 또는 공정 누락")
            continue
        if agv[vid][1] != o[0]["dep"]:
            err.append(f"{vid} 투입과 첫 출발 시각이 다름")
        for s, x in enumerate(o):
            prev = "IN" if s == 0 else o[s - 1]["cell"]
            if d["cells"][cell[x["cell"]]]["type"] != v["flow"][s]:
                err.append(f"{vid} 공정 {s} 셀 종류")
            if x["from"] != prev:
                err.append(f"{vid} 공정 {s} 출발지")
            mt = move(prev, x["cell"])
            if mt < 0 or x["arr"] - x["dep"] != mt:
                err.append(f"{vid} 공정 {s} 이동시간 {x['arr'] - x['dep']} != {mt}")
            if x["st"] < x["arr"]:
                err.append(f"{vid} 공정 {s} 도착 전 시작")
            if x["ws"] != x["st"] + x["su"]:
                err.append(f"{vid} 공정 {s} 셋업 길이")
            if x["we"] - x["ws"] != v["work"][s]:
                err.append(f"{vid} 공정 {s} 작업시간")
            x["lv"] = o[s + 1]["dep"] if s + 1 < len(o) else x["we"]
            if x["lv"] < x["we"]:
                err.append(f"{vid} 공정 {s} 작업 끝 전 출발")
            x["v"] = vid
            on[x["cell"]].append(x)
        if done[vid] != o[-1]["we"]:
            err.append(f"{vid} 완료 시각")
        agv[vid][2] = done[vid] + move(o[-1]["cell"], "IN")

    def peak(iv):
        n = best = 0
        for _, s in sorted([(a, 1) for a, b in iv if b > a] + [(b, -1) for a, b in iv if b > a]):
            n += s
            best = max(best, n)
        return best

    idle_wait = hold = 0  # 대기열에 차가 있는데 셀을 비워 둔 횟수, 목표 셀에 자리가 있는데 안 떠난 횟수
    setup_total = 0
    for c, xs in on.items():
        D = d["cells"][cell[c]]
        xs.sort(key=lambda x: x["st"])
        for i, x in enumerate(xs):
            want = 0 if i == 0 else D["setup"][model[veh[xs[i - 1]["v"]]["model"]]][model[veh[x["v"]]["model"]]]
            if x["su"] != want:
                err.append(f"{x['v']} {c} 셋업 {x['su']} != {want}")
            setup_total += x["su"]
            free = 0 if i == 0 else xs[i - 1]["lv"]
            if x["st"] < free:
                err.append(f"{x['v']} {c} 점유 겹침")
            # 셀이 빈 뒤 시작 전까지 이미 도착해 있던 차(자신 포함)가 있으면 일부러 비워 둔 것
            if any(y["arr"] < x["st"] and max(free, y["arr"]) < x["st"] for y in xs[i:]):
                idle_wait += 1
        if peak([(x["dep"], x["lv"]) for x in xs]) > D["capacity"]:
            err.append(f"{c} 셀+버퍼 용량 초과")
        for x in xs:
            o = ops[x["v"]]
            s = o.index(x)
            if s == 0:
                continue
            ready = o[s - 1]["we"]
            if x["dep"] > ready:
                # [ready, dep) 동안 이 셀 예약 수가 줄곧 용량이었으면 막힌 것, 아니면 일부러 기다린 것
                pts = [ready] + [t for y in xs for t in (y["dep"], y["lv"]) if ready < t < x["dep"]]
                if any(sum(1 for y in xs if y is not x and y["dep"] <= p < y["lv"]) < D["capacity"] for p in pts):
                    hold += 1
    if peak([(a[1], a[2]) for a in agv.values() if a[2] is not None]) > d["agvCount"]:
        err.append("AGV 대수 초과")
    by = {}
    for a, t0, t1 in agv.values():
        if t1 is not None:
            by.setdefault(a, []).append((t0, t1))
    for a, iv in by.items():
        iv.sort()
        if any(iv[i][1] > iv[i + 1][0] for i in range(len(iv) - 1)):
            err.append(f"{a} 사용 구간 겹침")
    late = [done[i] - v["due"] for i, v in veh.items() if v["due"] >= 0 and i in done and done[i] > v["due"]]
    return {"errors": err, "completed": len(done), "makespan": max(done.values(), default=0), "lateCount": len(late),
            "totalTardiness": sum(late), "setupTotal": setup_total, "deliberateCellIdle": idle_wait, "deliberateHold": hold}


if __name__ == "__main__":
    with open(sys.argv[1], encoding="utf-8") as f:
        inst = json.load(f)
    with open(sys.argv[2], encoding="utf-8") as f:
        r = verify(inst, json.load(f)["events"])
    print(json.dumps(r, ensure_ascii=False))
    sys.exit(1 if r["errors"] else 0)
