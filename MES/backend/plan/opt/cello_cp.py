"""CELLO v0.5 정확 최적화 모델(CP-SAT).

PlanSim과 같은 물리 규칙을 연속 시간(정수 초) 제약으로 적는다. 규칙 기반 시뮬레이터가 만들 수 있는
모든 일정은 이 모델에서도 실행 가능해야 한다(완화 관계). 그래야 이 모델의 하한이 모든 규칙 결과의 유효한 하한이다.
check_schedule()가 규칙 사건 로그로 이 관계를 시험한다.

모델(차량 v, 공정 s, 셀 c):
  x[v,s,c]  공정 s를 셀 c에서 한다(같은 종류 셀 중 하나)
  dep[v,s]  공정 s 셀로 출발(s=0은 입고에서 투입). 이 순간 이전 셀을 비우고 새 셀을 예약한다
  arr       = dep + 이동시간(이전 셀 → 이 셀)
  st[v,s]   셀 점유 시작(셋업 시작). st >= arr, st >= 같은 셀 직전 차량의 lv
  su[v,s]   셋업 = 같은 셀 직전 차량 차종 → 내 차종(셀 첫 차는 0)
  we        = st + su + 작업시간
  lv[v,s]   셀을 비움. 마지막 공정이 아니면 lv = dep[v,s+1] >= we(블로킹), 마지막이면 lv = we = 완료
  셀 점유 [st, lv) 셀당 1대, 셀 예약 [dep, lv) 셀당 1 + 버퍼 대
  AGV [dep[v,0], 완료 + 복귀 이동) 동시 agvCount 대
투입 가능 시각(releaseAt): 전략 모드 PlanSim(releaseByStrategy)은 releaseAt을 보지 않는다. 그래서 기본은 제약에 넣지 않는다
(respect_release=True로 켤 수 있다). 시작 시각 0에 모든 차량이 투입 대기 상태인 문제다.
"""
import json
import sys
import time

from ortools.sat.python import cp_model


def load(path):
    with open(path, encoding="utf-8") as f:
        d = json.load(f)
    d["mi"] = {m: i for i, m in enumerate(d["models"])}
    d["ci"] = {c["id"]: i for i, c in enumerate(d["cells"])}
    return d


def mv(d, f, t):
    """f, t: 셀 번호, -1 = 입고."""
    return int(round(d["move"][f + 1][t + 1]))


def horizon(d):
    """의미 있는(반능동) 일정의 완료시각 상한: 최대 투입시각 + 모든 작업·최대 셋업·최대 이동의 합."""
    tot = 0
    for v in d["vehicles"]:
        for s, t in enumerate(v["flow"]):
            cs = [i for i, c in enumerate(d["cells"]) if c["type"] == t]
            tot += int(v["work"][s])
            tot += max(max(max(r) for r in d["cells"][c]["setup"]) for c in cs)
            tot += max(mv(d, f, c) for c in cs for f in range(-1, len(d["cells"])) if mv(d, f, c) >= 0)
        tot += max(mv(d, c, -1) for c in range(len(d["cells"])))
    return int(max(v["release"] for v in d["vehicles"]) + tot)  # release를 안 쓰면 더 느슨할 뿐 유효


class Model:
    def __init__(self, d, H=None, skip=(), respect_release=False, lean=False, no_circuit=()):
        """lean=True: 최적값을 바꾸지 않는 축소. (1) 셋업이 모두 0인 셀은 순서 회로를 빼고 겹침 금지만 둔다
        (2) 차종·공정·작업시간·납기가 모두 같은 차량은 서로 바꿔도 같은 일정이므로 병목 시작 순서를 번호순으로 묶는다."""
        self.d = d
        self.lean = lean
        m = self.m = cp_model.CpModel()
        V = d["vehicles"]
        C = d["cells"]
        H = self.H = H or horizon(d)
        self.x, self.dep, self.st, self.su, self.we, self.lv, self.comp = {}, {}, {}, {}, {}, {}, {}
        occ = {c: [] for c in range(len(C))}
        res = {c: [] for c in range(len(C))}
        ops_on = {c: [] for c in range(len(C))}
        agv_iv = []
        for k, v in enumerate(V):
            L = len(v["flow"])
            for s, t in enumerate(v["flow"]):
                cs = [i for i, c in enumerate(C) if c["type"] == t]
                for c in cs:
                    self.x[k, s, c] = m.NewBoolVar(f"x{k}_{s}_{c}")
                m.AddExactlyOne(self.x[k, s, c] for c in cs)
                self.dep[k, s] = m.NewIntVar(0, H, f"dep{k}_{s}")
                self.st[k, s] = m.NewIntVar(0, H, f"st{k}_{s}")
                maxsu = max(max(max(r) for r in C[c]["setup"]) for c in cs)
                self.su[k, s] = m.NewIntVar(0, int(maxsu), f"su{k}_{s}")
                self.we[k, s] = m.NewIntVar(0, H, f"we{k}_{s}")
                m.Add(self.we[k, s] == self.st[k, s] + self.su[k, s] + int(v["work"][s]))
            if respect_release:
                m.Add(self.dep[k, 0] >= int(v["release"]))
            for s in range(L):
                self.lv[k, s] = self.dep[k, s + 1] if s + 1 < L else self.we[k, s]
                if s + 1 < L:
                    m.Add(self.dep[k, s + 1] >= self.we[k, s])
            self.comp[k] = self.we[k, L - 1]
            # 이동시간: 이전 셀·이 셀 쌍마다(+ 조건 없는 최소 이동시간: 같은 해 집합, 전파 강화)
            for s, t in enumerate(v["flow"]):
                cs = [c for c in range(len(C)) if (k, s, c) in self.x]
                prevs = [-1] if s == 0 else [c for c in range(len(C)) if (k, s - 1, c) in self.x]
                mmin = min(mv(d, p, c) for p in prevs for c in cs if mv(d, p, c) >= 0)
                m.Add(self.st[k, s] >= self.dep[k, s] + mmin)
                if s == 0:
                    for c in cs:
                        m.Add(self.st[k, s] >= self.dep[k, s] + mv(d, -1, c)).OnlyEnforceIf(self.x[k, s, c])
                else:
                    ps = [c for c in range(len(C)) if (k, s - 1, c) in self.x]
                    for p in ps:
                        for c in cs:
                            mt = mv(d, p, c)
                            if mt < 0:
                                m.AddBoolOr([self.x[k, s - 1, p].Not(), self.x[k, s, c].Not()])
                                continue
                            m.Add(self.st[k, s] >= self.dep[k, s] + mt).OnlyEnforceIf([self.x[k, s - 1, p], self.x[k, s, c]])
                for c in cs:
                    lit = self.x[k, s, c]
                    occ[c].append(m.NewOptionalIntervalVar(self.st[k, s], m.NewIntVar(0, H, ""), self.lv[k, s], lit, ""))
                    res[c].append(m.NewOptionalIntervalVar(self.dep[k, s], m.NewIntVar(0, H, ""), self.lv[k, s], lit, ""))
                    ops_on[c].append((k, s))
            # AGV: 투입부터 마지막 셀에서 입고까지 복귀
            last = L - 1
            back = m.NewIntVar(0, H + 10**6, f"back{k}")
            for c in range(len(C)):
                if (k, last, c) in self.x:
                    m.Add(back == self.comp[k] + mv(d, c, -1)).OnlyEnforceIf(self.x[k, last, c])
            agv_iv.append(m.NewIntervalVar(self.dep[k, 0], m.NewIntVar(0, H + 10**6, ""), back, ""))
        for c in range(len(C)):
            if "occ" not in skip:
                m.AddNoOverlap(occ[c])
            if "res" not in skip:
                m.AddCumulative(res[c], [1] * len(res[c]), int(C[c]["capacity"]))
        self.arc, self.first = {}, {}
        work_on = {}
        # 중복 제약(해 집합은 같고 전파만 강해짐): 종류별 작업 구간 [작업 시작, 작업 끝)은 동시에 셀 수 이하,
        # 셀별 작업 구간(길이 고정) 겹침 금지
        if "redundant" not in skip:
            by_type = {}
            for (k, s), wv in self.we.items():
                t = V[k]["flow"][s]
                p = int(V[k]["work"][s])
                ws = m.NewIntVar(0, H, "")
                m.Add(ws == wv - p)
                by_type.setdefault(t, []).append(m.NewIntervalVar(ws, p, wv, ""))
                for c in range(len(C)):
                    if (k, s, c) in self.x:
                        work_on.setdefault(c, []).append(m.NewOptionalIntervalVar(ws, p, wv, self.x[k, s, c], ""))
            for t, ivs in by_type.items():
                m.AddCumulative(ivs, [1] * len(ivs), sum(1 for c in C if c["type"] == t))
            for c, ivs in work_on.items():
                m.AddNoOverlap(ivs)
        if "agv" not in skip:
            m.AddCumulative(agv_iv, [1] * len(agv_iv), int(d["agvCount"]))
        # 셀마다 순서(회로)와 차종 의존 셋업
        for c in range(len(C)):
            if "circuit" in skip:
                break
            if c in no_circuit:  # 부르는 쪽이 이 셀의 순서와 셋업을 직접 준다(셋업이 0뿐인 셀은 겹침 금지로 충분)
                continue
            ops = ops_on[c]
            S = C[c]["setup"]
            if lean and not any(x for r in S for x in r):
                for k, s in ops:  # 이 종류에 셋업이 있는 다른 셀이 있어도 이 셀에서는 0이다
                    m.Add(self.su[k, s] == 0).OnlyEnforceIf(self.x[k, s, c])
                continue
            arcs = []
            for i, (k, s) in enumerate(ops):
                xi = self.x[k, s, c]
                mi = d["mi"][V[k]["model"]]
                arcs.append((i + 1, i + 1, xi.Not()))
                first = m.NewBoolVar("")
                arcs.append((0, i + 1, first))
                self.first[c, (k, s)] = first
                m.Add(self.su[k, s] == 0).OnlyEnforceIf(first)
                arcs.append((i + 1, 0, m.NewBoolVar("")))
                for j, (k2, s2) in enumerate(ops):
                    if i == j:
                        continue
                    lit = m.NewBoolVar("")
                    arcs.append((i + 1, j + 1, lit))
                    self.arc[c, (k, s), (k2, s2)] = lit
                    m.Add(self.st[k2, s2] >= self.lv[k, s]).OnlyEnforceIf(lit)
                    m.Add(self.su[k2, s2] == int(S[mi][d["mi"][V[k2]["model"]]])).OnlyEnforceIf(lit)
            if not ops:
                continue
            arcs.append((0, 0, m.NewBoolVar("")))  # 셀을 아무도 안 쓰는 경우
            m.AddCircuit(arcs)

        if lean:
            for g in self.twins():
                for a, b in zip(g, g[1:]):
                    s = self.sym_stage(a)
                    m.Add(self.st[a, s] <= self.st[b, s])

    def twins(self):
        """서로 바꿔도 같은 차량 묶음(번호순)."""
        g = {}
        for k, v in enumerate(self.d["vehicles"]):
            g.setdefault((v["model"], tuple(v["flow"]), tuple(v["work"]), v["due"], v["release"]), []).append(k)
        return [x for x in g.values() if len(x) > 1]

    def sym_stage(self, k):
        """셀당 작업량이 가장 큰 공정 종류(병목)의 단계."""
        d = self.d
        load = {}
        for v in d["vehicles"]:
            for t, w in zip(v["flow"], v["work"]):
                load[t] = load.get(t, 0) + w
        t = max(sorted(load), key=lambda t: load[t] / sum(1 for c in d["cells"] if c["type"] == t))
        f = d["vehicles"][k]["flow"]
        return f.index(t) if t in f else 0

    def relabel(self, sched):
        """초기해의 같은 차량끼리 일정을 바꿔 붙여 lean 순서 제약을 만족시킨다(일정 자체는 그대로)."""
        out = dict(sched)
        for g in self.twins():
            s = self.sym_stage(g[0])
            for k, src in zip(g, sorted(g, key=lambda k: (sched[k, s]["st"], k))):
                for i in range(len(self.d["vehicles"][k]["flow"])):
                    out[k, i] = sched[src, i]
        return out

    # ---- 목적 ----
    def objective(self, name, lb=None, ub=None):
        """lb: 따로 증명한 하한(bounds.py), ub: 알려진 해의 값. 둘 다 최적해를 자르지 않는다."""
        d, m, V = self.d, self.m, self.d["vehicles"]
        if name == "makespan":
            z = m.NewIntVar(0, self.H, "Cmax")
            m.AddMaxEquality(z, list(self.comp.values()))
        elif name == "tardiness":
            ts = []
            for k, v in enumerate(V):
                if v["due"] < 0:
                    continue
                t = m.NewIntVar(0, self.H, "")
                m.Add(t >= self.comp[k] - int(v["due"]))
                ts.append(t)
            z = m.NewIntVar(0, self.H * len(V), "T")
            m.Add(z == sum(ts))
        elif name == "late":
            ls = []
            for k, v in enumerate(V):
                if v["due"] < 0:
                    continue
                b = m.NewBoolVar("")
                m.Add(self.comp[k] <= int(v["due"])).OnlyEnforceIf(b.Not())
                ls.append(b)
            z = m.NewIntVar(0, len(V), "U")
            m.Add(z == sum(ls))
        elif name == "setup":
            z = m.NewIntVar(0, 10**9, "SU")
            m.Add(z == sum(self.su.values()))
        elif name == "maxlate":  # SLACK: 최소 여유 최대화 = 최대 지연(납기-완료의 음수) 최소화
            z = m.NewIntVar(-self.H, self.H, "Lmax")
            for k, v in enumerate(V):
                if v["due"] >= 0:
                    m.Add(z >= self.comp[k] - int(v["due"]))
        else:
            raise ValueError(name)
        if lb is not None:
            m.Add(z >= int(lb))
        if ub is not None:
            m.Add(z <= int(ub))
        m.Minimize(z)
        self.z = z
        return z

    # ---- 규칙 일정 주입 ----
    def hint(self, sched, fix=False):
        """sched: parse_events() 결과. fix=True면 일정 값을 고정해(타당성 시험) 모델이 받아들이는지 본다."""
        m = self.m
        if self.lean:
            sched = self.relabel(sched)
        for (k, s), o in sched.items():
            for c in range(len(self.d["cells"])):
                if (k, s, c) in self.x:
                    val = 1 if c == o["cell"] else 0
                    if fix:
                        m.Add(self.x[k, s, c] == val)
                    else:
                        m.AddHint(self.x[k, s, c], val)
            for var, key in ((self.dep, "dep"), (self.st, "st"), (self.su, "su")):
                if fix:
                    m.Add(var[k, s] == int(round(o[key])))
                else:
                    m.AddHint(var[k, s], int(round(o[key])))


def parse_events(d, path):
    """규칙 사건 로그 → {(차량, 공정): {cell, dep, st, su, ws, we}}."""
    if isinstance(path, dict):  # to_events가 만든 사건을 바로 읽을 때
        ev = path["events"]
    else:
        with open(path, encoding="utf-8") as f:
            ev = json.load(f)["events"]
    vid = {v["id"]: k for k, v in enumerate(d["vehicles"])}
    stage = {}
    out = {}
    for e in ev:
        k = vid.get(e.get("vehicleId", ""))
        if k is None:
            continue
        kind = e["kind"]
        if kind == "agv.depart":
            s = stage.get(k, -1) + 1
            stage[k] = s
            out[k, s] = {"cell": d["ci"][e["to"]], "dep": e["t"], "su": 0}
        elif kind == "vehicle.setup":
            o = out[k, stage[k]]
            o["st"] = e["t"]
            o["su"] = e.get("durationSec", 0)
        elif kind == "vehicle.cellIn":
            o = out[k, stage[k]]
            o.setdefault("st", e["t"])
            o["ws"] = e["t"]
        elif kind == "vehicle.cellOut":
            out[k, stage[k]]["we"] = e["t"]
    return out


def kpi_of(d, sched):
    V = d["vehicles"]
    comp = {k: sched[k, len(v["flow"]) - 1]["we"] for k, v in enumerate(V)}
    due = [(k, v["due"]) for k, v in enumerate(V) if v["due"] >= 0]
    return {
        "makespan": max(comp.values()),
        "tardiness": sum(max(0, comp[k] - dd) for k, dd in due),
        "late": sum(1 for k, dd in due if comp[k] > dd),
        "setup": sum(o["su"] for o in sched.values()),
        "maxlate": max((comp[k] - dd for k, dd in due), default=0),
    }


def solve(inst, objective, limit=60.0, workers=4, hint=None, H=None, log=False):
    d = load(inst)
    t0 = time.time()
    M = Model(d, H=H)
    M.objective(objective)
    if hint:
        M.hint(parse_events(d, hint))
    sv = cp_model.CpSolver()
    sv.parameters.max_time_in_seconds = limit
    sv.parameters.num_workers = workers
    sv.parameters.log_search_progress = log
    st = sv.Solve(M.m)
    return {
        "status": sv.StatusName(st),
        "obj": sv.ObjectiveValue() if st in (cp_model.OPTIMAL, cp_model.FEASIBLE) else None,
        "bound": sv.BestObjectiveBound(),
        "wall": time.time() - t0,
        "H": M.H,
    }, (M, sv)


def check_schedule(inst, events, skip=()):
    """규칙 일정을 모델에 고정해 실행 가능한지(완화 관계) 본다."""
    d = load(inst)
    M = Model(d, skip=skip)
    M.objective("makespan")
    M.hint(parse_events(d, events), fix=True)
    sv = cp_model.CpSolver()
    sv.parameters.max_time_in_seconds = 60
    sv.parameters.num_workers = 4
    st = sv.Solve(M.m)
    return sv.StatusName(st)


if __name__ == "__main__":
    a = sys.argv
    if a[1] == "check":
        print(check_schedule(a[2], a[3]))
    else:
        r, _ = solve(a[2], a[1], limit=float(a[3]) if len(a) > 3 else 60, hint=a[4] if len(a) > 4 else None)
        print(json.dumps(r))


def to_events(M, sv):
    """풀이 결과를 docs/06 §5 형식 사건 목록으로 바꾼다(CheckPlan으로 Validator·KPI 확인용).
    AGV 번호는 [투입, 복귀) 구간 색칠(동시 사용 <= agvCount이므로 항상 가능)."""
    d, V, C = M.d, M.d["vehicles"], M.d["cells"]
    val = sv.Value
    ev = []
    # 같은 시각의 사건 처리 순서(PlanSim 한 스텝 순서와 맞춤): 복귀 끝 → 작업 끝/완료 → 출발(하류 공정 먼저) → 도착 → 셋업/작업 시작
    pri = {"agv.returnEnd": 0, "vehicle.cellOut": 1, "vehicle.completed": 2, "agv.returnStart": 3,
           "vehicle.released": 4, "agv.depart": 5, "agv.arrive": 6, "vehicle.setup": 7, "vehicle.cellIn": 8}
    iv = []
    for k, v in enumerate(V):
        L = len(v["flow"])
        cells = [next(c for c in range(len(C)) if (k, s, c) in M.x and val(M.x[k, s, c])) for s in range(L)]
        last = cells[-1]
        t_rel = val(M.dep[k, 0])
        t_back = val(M.comp[k]) + mv(d, last, -1)
        iv.append((t_rel, t_back, k))
        for s in range(L):
            c = cells[s]
            prev = -1 if s == 0 else cells[s - 1]
            dep = val(M.dep[k, s])
            st = val(M.st[k, s])
            su = val(M.su[k, s])
            we = val(M.we[k, s])
            cid = C[c]["id"]
            ev.append(dict(t=dep, kind="agv.depart", vehicleId=v["id"], cellId=cid, **{"from": "IN" if prev < 0 else C[prev]["id"], "to": cid}, _s=-s))
            ev.append(dict(t=dep + mv(d, prev, c), kind="agv.arrive", vehicleId=v["id"], cellId=cid, _s=0))
            if su > 0:
                pm = ""
                ev.append(dict(t=st, kind="vehicle.setup", vehicleId=v["id"], cellId=cid, durationSec=su, _s=0))
            ev.append(dict(t=st + su, kind="vehicle.cellIn", vehicleId=v["id"], cellId=cid, durationSec=int(v["work"][s]), _s=0))
            ev.append(dict(t=we, kind="vehicle.cellOut", vehicleId=v["id"], cellId=cid, _s=0))
        e = dict(t=val(M.comp[k]), kind="vehicle.completed", vehicleId=v["id"], _s=0)
        if v["due"] >= 0:
            e["dueSec"] = v["due"]
            e["marginSec"] = v["due"] - e["t"]
        ev.append(e)
    # AGV 배정
    iv.sort()
    free_at = [0] * d["agvCount"]
    agv_of = {}
    for t0, t1, k in iv:
        a = min((i for i in range(len(free_at)) if free_at[i] <= t0), key=lambda i: free_at[i])
        free_at[a] = t1
        agv_of[k] = a
        ev.append(dict(t=t0, kind="vehicle.released", vehicleId=V[k]["id"], _s=0))
        ev.append(dict(t=val(M.comp[k]), kind="agv.returnStart", _agv=a, _s=0, **{"from": C[0]["id"], "to": "IN"}))
        ev.append(dict(t=t1, kind="agv.returnEnd", _agv=a, _s=0))
    vid = {v["id"]: k for k, v in enumerate(V)}
    for e in ev:
        a = e.pop("_agv", None)
        if a is None:
            a = agv_of[vid[e["vehicleId"]]]
        e["agvId"] = "AGV-%02d" % (a + 1)
    ev.sort(key=lambda e: (e["t"], pri[e["kind"]], e.pop("_s")))
    return {"runId": "cp-sat", "events": ev}
