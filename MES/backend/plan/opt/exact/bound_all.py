"""주문서 하나의 하한을 문제 M과 문제 D로 나눠 구한다(정해진 시간 안에서 올린 만큼).

M: 조합 하한(bounds.makespan_lb)과 병목 셀별 경로 하한(cell_bound, 셀이 2개인 공정마다)의 최댓값, 그리고 납기를 뺀 창 완화.
D: M의 하한과, 허용 지연 대수를 넣은 창 완화의 최댓값. D의 하한은 M에 쓰지 않는다.
창 완화가 유효하지 않은 작은 주문(창이 병목 순서보다 긴 경우)은 앞의 두 하한만 쓴다.
사용: python3 bound_all.py <정규화 입력> <v0.5 kpi> <제한 초> <workers> <출력 JSON>
"""
import heapq
import json
import multiprocessing
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import guided  # noqa: E402
from guided import T, cell_partition_lb, load, makespan_lb  # noqa: E402


def raise_bound(pool, d, base, ub, end, workers, width=120):
    """하한이 작은 분할부터 창 완화로 올린다. 돌려주는 값은 언제 멈춰도 유효한 하한이다.
    ub: 알려진 해의 완료시간. 모든 분할이 ub 이상이면 하한은 ub다."""
    lb, seen, done = base, {}, set()
    while time.time() < end:
        cap = min(ub, lb + width)
        for z, s, w in cell_partition_lb(d, T, below=cap):
            seen.setdefault((s, w), max(z, base))
        heap = [(z, k) for k, z in seen.items() if z < cap]
        heapq.heapify(heap)
        while heap and time.time() < end:
            if heap[0][1] in done:
                return max(lb, heap[0][0]), len(seen), len(done), "더 못 올림"
            batch = [heapq.heappop(heap) for _ in range(min(len(heap), workers * 2))]
            todo = [(z, k) for z, k in batch if k not in done]
            for (z, k), (b, st) in zip(todo, pool.map(guided.job_bound, [(z, *k, ub - 1, 2, 6, 20) for z, k in todo], chunksize=1)):
                if st == "범위 밖":
                    return lb, len(seen), 0, "창 완화 범위 밖"
                seen[k] = b
                done.add(k)
            for z, k in batch:
                if seen[k] < cap:
                    heapq.heappush(heap, (seen[k], k))
            lb = max(lb, min([cap] + list(seen.values())))
        if heap:
            break
        lb = max(lb, cap)
        if cap >= ub:
            return ub, len(seen), len(done), "알려진 해와 같음"
    return lb, len(seen), len(done), "시간 제한"


def main():
    inst, kpi, limit, workers, out = sys.argv[1:6]
    d, kpi, limit, workers = load(inst), json.load(open(kpi)), float(limit), int(workers)
    t0, ub = time.time(), int(kpi["makespanSec"])
    old = int(makespan_lb(d)[0])
    cell = {}
    for t in (T, "FINAL"):
        r = cell_partition_lb(d, t)
        if r:
            cell[t] = int(r[0])
    base = max([old] + list(cell.values()))
    res = dict(case=os.path.basename(inst)[:-5], n=len(d["vehicles"]), ub_v05=ub, lb_comb=old, lb_cell=cell, base_s=round(time.time() - t0, 1))
    for prob, k in (("M", None), ("D", kpi)):
        t1 = time.time()
        guided.D = (d, k)  # 작업 함수가 읽는 값. fork 전에 정한다
        with multiprocessing.Pool(workers) as pool:
            lb, seen, done, why = raise_bound(pool, d, res.get("lb_M", base), ub, t1 + (limit - res["base_s"]) * (0.25 if prob == "M" else 0.75), workers)
        res.update({f"lb_{prob}": int(lb), f"window_{prob}": dict(partitions=seen, solved=done, end=why, wall_s=round(time.time() - t1, 1))})
    res["wall_s"] = round(time.time() - t0, 1)
    json.dump(res, open(out, "w"), ensure_ascii=False)
    print(json.dumps(res, ensure_ascii=False), flush=True)


if __name__ == "__main__":
    main()
