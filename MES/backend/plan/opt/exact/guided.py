"""병목 구조로 이끄는 전체 문제 탐색과 최적성 증명.

1. 하한: 병목 분할(차종 상태, 셀1 작업 합) 가운데 하한이 알려진 해보다 작은 것을 모두 나열하고(cell_bound), 하한이 작은 것부터
   창 완화(window_bound)로 올린다. 나열에서 빠진 분할은 하한이 알려진 해 이상이므로, 모든 분할 하한의 최솟값이 전체 문제의 하한이다.
   문제 D에서는 허용 지연 대수로 납기 완화를 더한다(그 하한은 D에만 유효).
2. 해 만들기: 납기를 지킬 만한 병목 차종 덩어리 순서를 고르고, 그 순서를 고정한 전체 문제(cello_cp)를 푼다.
3. 다듬기: 지금 해의 가운데 구조(셀·순서)를 고정하고 처음 nf대와 마지막 ne대의 비병목 결정, 그리고 모든 시각을 다시 푼다.
2와 3은 일부 결정을 고정한 제한 문제다. 거기서 솔버가 OPTIMAL이라고 해도 전체 문제의 최적이라는 뜻이 아니다.
전역 최적은 '찾은 해의 완료시간 = 1의 하한'일 때만 말한다(global_optimal).
사용: python3 guided.py <정규화 입력> <v0.5 사건> <v0.5 kpi> <M|D> <전체 제한 초> <workers> <출력 접두어>
"""
import collections
import heapq
import itertools
import json
import multiprocessing
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from ortools.sat.python import cp_model  # noqa: E402

from bounds import cells_of, closure, makespan_lb  # noqa: E402
from cell_bound import cell_partition_lb, path_head_tail  # noqa: E402
from cello_cp import Model, load, parse_events, to_events  # noqa: E402
from window_bound import Window  # noqa: E402

T = "MRG"


def positions(d, order, split, by, heads):
    """덩어리 순서와 대수를 셀별 자리 목록 [(예상 끝 시각, 셀 번호, 자리, 차종)]으로 펼친다."""
    V, cs, S = d["vehicles"], cells_of(d, T), d["cells"][cells_of(d, T)[0]]["setup"]
    b = V[0]["flow"].index(T)
    out = []
    for i, o in enumerate(order):
        t, j = heads[i][o[0]], 0
        for q, r in enumerate(o):
            t += S[o[q - 1]][r] if q else 0
            for _ in range(split[r][i]):
                t += V[by[r][0]]["work"][b]
                out.append((t, i, j, r))
                j += 1
    return out


def block_orders(d, state, work1, z):
    """분할 하나에서 완료시간 z 안에 들어갈 수 있는 셀별 차종 덩어리 순서와 대수 나눔 전부. 예상 총 지연이 작은 순.
    같은 차종 안에서는 납기가 급한 차가 앞자리에 간다고 보고, 병목 뒤 시간은 최솟값을 쓴다."""
    V, cs = d["vehicles"], cells_of(d, T)
    S, b = d["cells"][cs[0]]["setup"], V[0]["flow"].index(T)
    due = [v["due"] if v["due"] >= 0 else 10**9 for v in V]
    ht = [path_head_tail(d, k, T) for k in range(len(V))]
    by = collections.defaultdict(list)
    for k, v in enumerate(V):
        by[d["mi"][v["model"]]].append(k)
    for ks in by.values():
        ks.sort(key=lambda k: (due[k], k))
    heads = [{r: min(ht[k][0][c] for k in ks) for r, ks in by.items()} for c in cs]
    tails = [{r: min(ht[k][1][c] for k in ks) for r, ks in by.items()} for c in cs]
    total = sum(v["work"][b] for v in V)
    seqs = []
    for i in (0, 1):
        load_i = work1 if i == 0 else total - work1
        seqs.append([o for o in itertools.permutations([r for r in by if state[r] in (i, 2)])
                     if heads[i][o[0]] + sum(S[x][y] for x, y in zip(o, o[1:])) + load_i + tails[i][o[-1]] <= z])
    both = [r for r in by if state[r] == 2]
    fixed = {r: ((len(ks), 0) if state[r] == 0 else (0, len(ks))) for r, ks in by.items() if state[r] != 2}
    base = sum(V[by[r][0]]["work"][b] * n[0] for r, n in fixed.items())
    cand = []
    for n in itertools.product(*[range(1, len(by[r])) for r in both]):
        if base + sum(V[by[r][0]]["work"][b] * x for r, x in zip(both, n)) != work1:
            continue
        split = {**fixed, **{r: (x, len(by[r]) - x) for r, x in zip(both, n)}}
        for o in itertools.product(*seqs):
            ends = collections.defaultdict(list)
            for t, i, j, r in positions(d, o, split, by, heads):
                ends[r].append(t)
            x = [t + min(ht[k][1].values()) - due[k] for r, ts in ends.items() for t, k in zip(sorted(ts), by[r])]
            cand.append((sum(max(0, v) for v in x), sum(v > 0 for v in x), o, split))
    cand.sort(key=lambda c: (c[0], c[1]))
    return cand


def expand(d, W, sol, order, split):
    """창 완화의 처음·마지막 차 종류를 덩어리 순서에 끼워 셀별 차량 순서를 만든다."""
    V, cs = d["vehicles"], cells_of(d, T)
    due = lambda k: V[k]["due"] if V[k]["due"] >= 0 else 10**9  # noqa: E731
    by = collections.defaultdict(list)
    for k, v in enumerate(V):
        by[d["mi"][v["model"]]].append(k)
    heads = [{r: 0 for r in by}] * 2
    pos = positions(d, order, split, by, heads)
    size = [sum(1 for x in pos if x[1] == i) for i in (0, 1)]
    want = {}
    for i, c in enumerate(cs):
        info = sol[d["cells"][c]["id"]]
        for j, x in enumerate(info["first"]):
            want[i, j] = x["cls"]
        for j, x in enumerate(info["last"]):
            want[i, size[i] - len(info["last"]) + j] = x["cls"]
    left = {a: sorted(ks, key=due) for a, ks in enumerate(W.members)}
    put = {}
    for t, i, j, r in sorted(pos, reverse=True):  # 정해진 자리: 뒤쪽 자리부터 납기가 가장 늦은 차
        if (i, j) in want and j >= size[i] // 2:
            put[i, j] = left[want[i, j]].pop()
    for t, i, j, r in sorted(pos):
        if (i, j) in want and (i, j) not in put:
            put[i, j] = left[want[i, j]].pop(0)
    rest = collections.defaultdict(list)
    for a, ks in left.items():
        rest[W.cls[a][0]] += ks
    for ks in rest.values():
        ks.sort(key=due)
    for t, i, j, r in sorted(pos):
        if (i, j) not in put:
            put[i, j] = rest[r].pop(0)
    return [[put[i, j] for j in range(size[i])] for i in (0, 1)]


def due_limits(d, M, kpi):
    """문제 D의 조건: 지연 대수와 총 지연이 v0.5 값 이하."""
    m, ts, ls = M.m, [], []
    for k, v in enumerate(d["vehicles"]):
        if v["due"] < 0:
            continue
        t, late = m.NewIntVar(0, M.H, ""), m.NewBoolVar("")
        m.Add(t >= M.comp[k] - int(v["due"]))
        m.Add(M.comp[k] <= int(v["due"])).OnlyEnforceIf(late.Not())
        ts.append(t)
        ls.append(late)
    m.Add(sum(ts) <= int(kpi["totalTardinessSec"]))
    m.Add(sum(ls) <= int(kpi["lateCount"]))


def run(m, limit, workers, seed=1):
    sv = cp_model.CpSolver()
    sv.parameters.max_time_in_seconds = limit
    sv.parameters.num_workers = workers
    sv.parameters.random_seed = seed
    return sv.Solve(m), sv


def solve_fixed(d, ub, kpi, seq, limit, workers, stop, seed=1):
    """병목의 셀과 순서를 seq로 고정한 전체 문제. 나머지 결정(투입, 다른 공정 셀·순서, 모든 시각)은 자유다."""
    V, C, cs = d["vehicles"], d["cells"], cells_of(d, T)
    M = Model(d, H=int(ub), no_circuit=[c for c in range(len(C)) if C[c]["type"] == T or not any(x for r in C[c]["setup"] for x in r)])
    m, S = M.m, C[cs[0]]["setup"]
    M.objective("makespan", lb=stop)
    for c, ks in zip(cs, seq):
        prev = None
        for k in ks:
            s = V[k]["flow"].index(T)
            m.Add(M.x[k, s, c] == 1)
            if prev is None:
                m.Add(M.su[k, s] == 0)
            else:
                m.Add(M.su[k, s] == int(S[d["mi"][V[prev]["model"]]][d["mi"][V[k]["model"]]]))
                m.Add(M.st[k, s] >= M.lv[prev, V[prev]["flow"].index(T)])
            prev = k
    if kpi is not None:
        due_limits(d, M, kpi)
    r, sv = run(m, limit, workers, seed)
    return to_events(M, sv) if r in (cp_model.OPTIMAL, cp_model.FEASIBLE) else None, sv.StatusName(r)


def polish(d, kpi, events, ub, nf, ne, limit, workers, stop, seed, free_t):
    """events의 셀·순서를 고정하고, 병목 셀마다 처음 nf대와 마지막 ne대만 풀어 준다. free_t면 그 차들의 병목 셀·순서도 자유다."""
    s, C = parse_events(d, events), d["cells"]
    order = {c: [ks for _, *ks in sorted((v["st"], k, q) for (k, q), v in s.items() if v["cell"] == c)] for c in range(len(C))}
    free = set()
    for c in cells_of(d, T):
        ks = [k for k, _ in order[c]]
        free |= set(ks[:nf]) | set(ks[len(ks) - ne:])
    M = Model(d, H=int(ub))
    m = M.m
    M.objective("makespan", lb=stop)
    for c, ops in order.items():
        fixed = [(k, q) for k, q in ops if k not in free or (C[c]["type"] == T and not free_t)]
        for k, q in fixed:
            m.Add(M.x[k, q, c] == 1)
        for a, b in zip(fixed, fixed[1:]):
            m.Add(M.st[b] >= M.we[a])
    for (k, q), v in s.items():
        for c in range(len(C)):
            if (k, q, c) in M.x:
                m.AddHint(M.x[k, q, c], int(c == v["cell"]))
        m.AddHint(M.st[k, q], int(v["st"]))
    if kpi is not None:
        due_limits(d, M, kpi)
    r, sv = run(m, limit, workers, seed)
    return to_events(M, sv) if r in (cp_model.OPTIMAL, cp_model.FEASIBLE) else None, sv.StatusName(r)


def makespan(ev):
    return max(e["t"] for e in ev["events"] if e["kind"] == "vehicle.completed")


# 병렬 작업 함수. D는 fork 전에 정하는 (입력, 지연 조건)이다
D = None


def job_bound(a):
    z, s, w, ub, p, q, limit = a
    d, kpi = D
    try:
        W = Window(d, p, q, ub, lb=z, state=s, work1=w, late=None if kpi is None else kpi["lateCount"])
    except AssertionError:
        return z, "범위 밖"
    r, sv = run(W.m, limit, 1)
    return (ub + 1 if r == cp_model.INFEASIBLE else max(z, int(round(sv.BestObjectiveBound())))), sv.StatusName(r)


def job_blocks(a):
    s, w, cap, z = a
    d, kpi = D
    ok = [c for c in block_orders(d, s, w, cap) if kpi is None or (c[0] <= kpi["totalTardinessSec"] and c[1] <= kpi["lateCount"])]
    return [(z, s, w, c, cap) for c in ok[:20]]


def job_order(a):
    z, s, w, (tard, late, order, split), ub = a
    d, kpi = D
    try:
        W = Window(d, 3, 6, ub, lb=z, state=s, work1=w, order=order, split=split, late=None if kpi is None else kpi["lateCount"])
    except (AssertionError, IndexError, KeyError):  # 덩어리가 창보다 짧은 순서는 다루지 않는다
        return None
    r, sv = run(W.m, 5, 1)
    if r not in (cp_model.OPTIMAL, cp_model.FEASIBLE):
        return None
    return sv.ObjectiveValue(), tard, ["".join(d["models"][x] for x in o) for o in order], expand(d, W, W.structure(sv.Value), order, split)


def job_fixed(a):
    seq, ub, limit, workers, stop, seed = a
    return solve_fixed(D[0], ub, D[1], seq, limit, workers, stop, seed)


def job_polish(a):
    ev, ub, nf, ne, limit, stop, seed, free_t = a
    return polish(D[0], D[1], ev, ub, nf, ne, limit, 1, stop, seed, free_t)


NEAR = [(0, 8, 0), (8, 6, 0), (14, 0, 0), (20, 0, 0), (14, 6, 0), (0, 14, 0), (0, 6, 1), (4, 4, 1)]  # (처음 nf대, 마지막 ne대, 병목 순서도 푸는지)


def main():
    global D
    inst, ev, kpi, prob, limit, workers, out = sys.argv[1:8]
    d, kpi, limit, workers = load(inst), json.load(open(kpi)), float(limit), int(workers)
    D = (d, kpi if prob == "D" else None)
    t0 = time.time()
    now = lambda: round(time.time() - t0, 1)  # noqa: E731
    left = lambda x: max(1.0, min(x, limit - now()))  # noqa: E731
    best, events, log = int(kpi["makespanSec"]), ev, []
    first = {"v0.5": best}

    def note(**kw):
        log.append(dict(t=now(), best=best, **kw))
        print(json.dumps(log[-1], ensure_ascii=False), flush=True)

    lb0 = int(makespan_lb(d)[0])
    lb = max(lb0, int(cell_partition_lb(d, T)[0]))
    note(step="기존 하한", lb_old=lb0, lb_cell=lb)

    def raise_bound(lb, budget):
        """하한이 가장 작은 분할부터 창 완화로 올린다. 더 올릴 수 없는 분할이 최솟값이 되면 멈춘다."""
        end = now() + budget
        width, tight, val = 120, set(), {}
        while now() < min(end, limit):
            cap = min(best, lb + width)
            for z, s, w in cell_partition_lb(d, T, below=cap):
                val.setdefault((s, w), max(z, lb0))
            heap = [(z, k) for k, z in val.items() if z < cap]
            heapq.heapify(heap)
            while heap and now() < min(end, limit):
                batch = [heapq.heappop(heap) for _ in range(min(len(heap), workers * 4))]
                if batch[0][1] in tight:
                    return min(best, batch[0][0]), val, len(tight)
                todo = [(z, k) for z, k in batch if k not in tight]
                for (z, k), (b, st) in zip(todo, pool.map(job_bound, [(z, *k, best - 1, 2, 6, 20) for z, k in todo], chunksize=1)):
                    val[k] = b
                    tight.add(k)
                for z, k in batch:
                    if val[k] < cap:
                        heapq.heappush(heap, (val[k], k))
                lb = max(lb, min([cap] + [z for z in val.values()]))
            if heap or cap >= best:
                break
            width *= 2
        return min(best, max(lb, min([cap] + list(val.values())))), val, len(tight)

    with multiprocessing.Pool(workers) as pool, multiprocessing.Pool(max(1, workers // 2)) as half:
        lb, val, n = raise_bound(lb, limit * 0.15)
        note(step="창 완화 하한", lb=lb, partitions=len(val), solved=n)
        # 병목 순서 후보: 하한 가까이부터 폭을 두 배씩 넓혀 쓸 만한 순서가 workers개 이상 나올 때까지 모은다
        cand, slack, n = [], 60, 0
        while len(cand) < workers and now() < limit * 0.3:
            cap = min(best - 1, lb + slack)
            states = sorted((z, *k) for k, z in val.items() if z <= cap)[:200]
            found = pool.map(job_blocks, [(s, w, cap, z) for z, s, w in states], chunksize=1)
            jobs = [j for js in found for j in js][:600]
            n = len(jobs)
            cand = sorted((r for r in pool.map(job_order, jobs, chunksize=4) if r), key=lambda r: r[:2])
            if cap == best - 1:
                break
            slack *= 2
        note(step="병목 순서 후보", orders=n, usable=len(cand), smallest=cand[0][0] if cand else None)
        # 병목 순서마다 가장 좋은 해를 따로 둔다. 한 해만 다듬으면 그 해의 가운데 구조에 갇히기 때문이다
        sols, dead, tries = {}, set(), collections.Counter()  # {순서 번호: 사건}, 하한 가까이에서 불가능이 확인된 순서

        def fixed_round(ids, seed):
            """해가 없는 순서를 푼다. 완료시간 상한을 창 완화 값 + 120초로 조여야 빠르다. 못 찾아도 불가능하다는 뜻은 아니다."""
            nonlocal best, events
            tries.update(ids)
            top = int(kpi["makespanSec"]) - 1
            ubs = [min(best - 1, int(cand[i][0]) + 120) if seed == 1 else int(cand[i][0]) + 120 * (1 + tries[i]) for i in ids]
            ubs = [min(u, top) for u in ubs]
            for i, u, (e, st) in zip(ids, ubs, half.map(job_fixed, [(cand[i][3], u, left(50), 2, lb, seed) for i, u in zip(ids, ubs)], chunksize=1)):
                if e:
                    sols[i] = e
                    if makespan(e) < best:
                        best, events = makespan(e), e
                elif st == "INFEASIBLE":
                    dead.add(i)
                note(step="병목 순서 고정", blocks=cand[i][2], window=cand[i][0], status=st, found=makespan(e) if e else None)

        h = max(1, workers // 2)
        for i in range(0, min(len(cand), 3 * h), h):
            fixed_round(list(range(i, min(i + h, len(cand)))), 1)
        first["순서 고정 뒤"] = best
        if not isinstance(events, dict):
            events = json.load(open(ev))
        sols[-1] = json.load(open(ev))  # v0.5 일정도 다듬는다. 덩어리 순서로 만들 수 없는 구조(한 차종을 나눠 배치)를 놓치지 않기 위해서다
        step, stuck = collections.Counter(), collections.Counter()
        r = 1
        while best > lb and now() < limit:
            r += 1
            todo = [i for i in range(min(len(cand), 3 * h)) if i not in sols and i not in dead]
            if r % 3 == 0 and todo:
                fixed_round(todo[:h], r)
                continue
            live = [i for i in sols if stuck[i] < 4]
            if not live:
                break
            i = min(live, key=lambda i: (stuck[i], makespan(sols[i])))
            near = [NEAR[(j + step[i] * workers) % len(NEAR)] for j in range(workers)]
            step[i] += 1
            was = makespan(sols[i])
            res = pool.map(job_polish, [(sols[i], was - 1, nf, ne, left(60), lb, r, ft) for nf, ne, ft in near], chunksize=1)
            for e, _ in res:
                if e and makespan(e) < makespan(sols[i]):
                    sols[i] = e
            cm = makespan(sols[i])
            stuck[i] = 0 if cm < was else stuck[i] + 1
            old = best
            if cm < best:
                best, events = cm, sols[i]
            note(step="다듬기", order=i, before=was, after=cm, near=near, status=[st for _, st in res])
            if best < old and best > lb:  # 해가 좋아지면 하한도 다시 확인한다(상한이 줄어 창 완화가 강해진다)
                new = max(lb, raise_bound(lb, limit * 0.05)[0])
                if new > lb:
                    lb = new
                    note(step="창 완화 하한", lb=lb)
    json.dump(events, open(out + ".events.json", "w"), ensure_ascii=False)
    res = dict(case=os.path.basename(inst)[:-5], problem=prob, start=first["v0.5"], best=best, after_fixed_order=first["순서 고정 뒤"], lb_old=lb0,
               proven_bound=lb, global_optimal=best == lb, gap_pct=round(100 * (best - lb) / lb, 3), wall_s=now(), workers=workers, limit_s=limit, log=log)
    json.dump(res, open(out + ".json", "w"), ensure_ascii=False, indent=1)
    print(json.dumps({k: v for k, v in res.items() if k != "log"}, ensure_ascii=False), flush=True)


if __name__ == "__main__":
    main()
