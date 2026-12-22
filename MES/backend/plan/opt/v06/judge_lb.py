"""v0.6 판정 하한(문제 M, 고정): max(bounds.makespan_lb, cell_bound.cell_partition_lb(d, "MRG")).
둘 다 제약을 빼기만 한 완화라 전체 문제(M)와 문제 D 모두에 유효하고, solver를 쓰지 않아 항상 같은 값이 나온다.
cell_partition_lb가 None(병목 셀이 2개가 아니거나 두 셀 셋업표가 다름)이면 makespan_lb만 쓴다.
cell_bound.py는 exp/exact-engine 75d874375c3568b1089633a95bc3e61c97ad7823의 파일을 그대로 복사했다(sha256 283d7c9a…ae94).
사용: python3 opt/v06/judge_lb.py <정규화 입력 JSON>...  (입력은 cello.plan.ExportInstance로 만든다)
출력: 한 줄 = {"case","lb","makespan_lb","cell_lb","source","sec"}
"""
import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, os.path.join(HERE, "..", "exact"))
from bounds import makespan_lb  # noqa: E402
from cell_bound import cell_partition_lb  # noqa: E402
from cello_cp import load  # noqa: E402

for f in sys.argv[1:]:
    t0 = time.time()
    d = load(f)
    a, _ = makespan_lb(d)
    r = cell_partition_lb(d, "MRG")
    b = None if r is None else r[0]
    lb = a if b is None else max(a, b)
    src = "makespan_lb" if (b is None or a >= b) else "cell_bound"
    print(json.dumps({"case": os.path.basename(f)[:-5], "lb": lb, "makespan_lb": a, "cell_lb": b, "source": src, "sec": round(time.time() - t0, 2)}), flush=True)
