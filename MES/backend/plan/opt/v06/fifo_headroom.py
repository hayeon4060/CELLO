"""검증 전용 분석: 한 일정(사건 파일)의 완료시간을 '병목(MRG) 임계 셀 시간선' 위에서 겹치지 않게 나눈다.

완료시간 = [하한 구성: 최소 앞부분 hmin + 병목 셀당 필수 작업 W/2 + 하한 셋업·나머지 lbsu + 최소 뒷부분 tmin]  (= 조합 하한 LB)
         + 앞부분 초과 head_excess(임계 셀 첫 시작 - hmin)
         + 작업량 불균형 imbalance(임계 셀 작업 - W/2)
         + 셋업 초과 setup_excess(임계 셀 셋업 - lbsu)
         + 셀 유휴 = blocking(작업 끝난 차가 다음 자리 없어 셀에 남음) + starve(다음 차가 아직 출발 전: 상류·투입) + transit(다음 차 이동 중)
         + 끝 차 선택 tail_choice(마지막 차의 남은 최소 공정 - tmin)
         + 끝부분 대기 tail_wait(마지막 차의 실제 남은 시간 - 최소)
         + 다른 셀 차가 더 늦게 끝남 post
각 항은 한 시간선의 서로 다른 구간이라 합이 정확히 완료시간이 된다(검사: residual = 0).
AGV 대수·버퍼·이동 속도의 영향은 이 분해에 넣지 않고 따로 대조 실행(조건 하나만 바꿈)으로 잰다(합산하지 않음).
사용: fifo_headroom.py <정규화 입력> <사건 JSON> [라벨]
"""
import json
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from bounds import head_tail, makespan_lb  # noqa: E402
from cello_cp import load, parse_events  # noqa: E402


def decompose(d, S):
    V = d["vehicles"]
    lb, _ = makespan_lb(d)
    end = lambda k: S[k, len(V[k]["flow"]) - 1]["we"]
    cmax = max(end(k) for k in range(len(V)))
    cs = [c for c, cd in enumerate(d["cells"]) if cd["type"] == "MRG"]
    W, hs, ts = 0, [], []
    for k, v in enumerate(V):
        s = v["flow"].index("MRG")
        h, tl, _ = head_tail(d, k)
        hs.append(h[s])
        ts.append(tl[s])
        W += v["work"][s]
    hmin, tmin = min(hs), min(ts)
    lbsu = lb - (hmin + W / len(cs) + tmin)
    best = None
    for c in cs:
        ops = sorted([(o["st"], k, s) for (k, s), o in S.items() if o["cell"] == c])
        _, kl, sl = max(ops, key=lambda x: end(x[1]))
        if best is None or end(kl) > best[0]:
            best = (end(kl), c, ops, kl, sl)
    fin, c, ops, kl, sl = best
    # 임계 셀: 그 셀의 마지막 작업 차 중 가장 늦게 끝나는 차(kl)까지의 시간선
    ops = [x for x in ops if x[0] <= S[kl, sl]["st"]]
    first = ops[0][0]
    work = sum(V[k]["work"][s] for _, k, s in ops)
    su = sum(S[k, s]["su"] for _, k, s in ops)
    blocking = starve = transit = 0
    for (_, ki, si), (_, kj, sj) in zip(ops, ops[1:]):
        we_i, st_j = S[ki, si]["we"], S[kj, sj]["st"]
        lv_i = S[ki, si + 1]["dep"] if (ki, si + 1) in S else we_i
        b = max(0, min(lv_i, st_j) - we_i)
        free = max(lv_i, we_i)
        empty = max(0, st_j - free)
        up = min(empty, max(0, S[kj, sj]["dep"] - free))
        blocking += b
        starve += up
        transit += empty - up
    we = S[kl, sl]["we"]
    h, tl, _ = head_tail(d, kl)
    r = dict(makespan=int(cmax), lb=int(lb), hmin=int(hmin), mrg_work_per_cell=round(W / len(cs)), lb_setup_rest=round(lbsu), tmin=int(tmin),
             head_excess=int(first - hmin), imbalance=int(work - W / len(cs)), setup_excess=round(su - lbsu),
             idle_blocking=int(blocking), idle_starve=int(starve), idle_transit=int(transit),
             tail_choice=int(tl[sl] - tmin), tail_wait=int(fin - we - tl[sl]), post=int(cmax - fin),
             crit_cell=d["cells"][c]["id"], crit_setups=sum(1 for _, k, s in ops if S[k, s]["su"] > 0), crit_setup_sec=int(su))
    parts = ["hmin", "mrg_work_per_cell", "lb_setup_rest", "tmin", "head_excess", "imbalance", "setup_excess", "idle_blocking", "idle_starve",
             "idle_transit", "tail_choice", "tail_wait", "post"]
    r["residual"] = round(cmax - sum(r[p] for p in parts), 1)
    return r


if __name__ == "__main__":
    d = load(sys.argv[1])
    r = decompose(d, parse_events(d, sys.argv[2]))
    r["label"] = sys.argv[3] if len(sys.argv) > 3 else ""
    print(json.dumps(r, ensure_ascii=False))
