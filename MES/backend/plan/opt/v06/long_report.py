"""cp_due_long.py 결과 → 체크포인트 표(JSONL)와 그래프(PNG). 사용: long_report.py <결과 폴더> <refine jsonl> <lb jsonl> <출력 접두어>"""
import json
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
plt.rcParams["font.family"] = "WenQuanYi Zen Hei"

D, RF, LBF, OUT = sys.argv[1:5]
R6 = {json.loads(l)["scenario"]: json.loads(l) for l in open(RF)}
CKP = [60, 300, 600, 900, 1200, 1800]
rows, data = [], {}
for f in sorted(os.listdir(D)):
    if not f.endswith(".json") or f.endswith(".events.json") or f.endswith(".check.json") or f.endswith(".verify.json"):
        continue
    r = json.load(open(os.path.join(D, f)))
    s = r["case"]
    lb = r["lb_comb"]
    chk = json.load(open(os.path.join(D, s + ".check.json"))) if os.path.exists(os.path.join(D, s + ".check.json")) else None
    prev = None
    for t in CKP:
        if t > r["wall_s"] + 1 and r["status"] != "OPTIMAL":
            break
        sol = [x for x in r["solutions"] if x["t"] <= t]
        bd = [b for tt, b in r["bound_trace"] if tt <= t]
        best = sol[-1] if sol else None
        bound = max([lb] + bd)
        row = dict(scenario_id=s, checkpoint_s=t, best_makespan=best["makespan"] if best else None, late=best["late"] if best else None,
                   tard=best["tard"] if best else None, solver_bound=bound, solver_gap_pct=round(100 * (best["makespan"] - bound) / best["makespan"], 3) if best else None,
                   certified_gap_pct=round(100 * (best["makespan"] - lb) / lb, 3) if best else None,
                   improvement_vs_prev_s=(prev - best["makespan"]) if (best and prev is not None) else None,
                   state="OPTIMAL" if (r["status"] == "OPTIMAL" and t >= r["wall_s"]) else "탐색 중(FEASIBLE)")
        prev = best["makespan"] if best else prev
        rows.append(row)
    data[s] = (r, lb, chk)
with open(OUT + "_checkpoints.jsonl", "w") as f:
    for x in rows:
        f.write(json.dumps(x, ensure_ascii=False) + "\n")
fig, axs = plt.subplots(1, len(data), figsize=(4 * len(data), 3.4), sharey=True)
if len(data) == 1:
    axs = [axs]
for ax, (s, (r, lb, chk)) in zip(axs, data.items()):
    g = lambda v: 100 * (v - lb) / lb
    xs, ys = [], []
    for x in r["solutions"]:
        xs.append(max(x["t"], 1))
        ys.append(g(x["makespan"]))
    xs.append(r["wall_s"])
    ys.append(ys[-1])
    ax.step(xs, ys, where="post", color="#257de0", lw=2)
    ax.axhline(g(r["v05"]["makespan"]), color="#666666", lw=1.2, ls="--")
    ax.axhline(g(R6[s]["v06"]), color="#f47230", lw=1.2, ls=":")
    ax.axhline(2.0, color="#191919", lw=0.8, alpha=0.5)
    ax.text(1.1, g(r["v05"]["makespan"]) + 0.05, "v0.5", color="#666666", fontsize=8)
    ax.text(1.1, g(R6[s]["v06"]) - 0.2, "v0.6 후보", color="#666666", fontsize=8)
    ax.text(1.1, 2.05, "2% 기준", color="#666666", fontsize=8)
    ax.set_xscale("log")
    ax.set_xlim(1, 1900)
    ax.set_title(s, fontsize=10, color="#191919")
    ax.set_xlabel("CP-SAT 계산시간(초, 로그)", fontsize=8, color="#666666")
    ax.grid(alpha=0.2)
    for sp in ("top", "right"):
        ax.spines[sp].set_visible(False)
axs[0].set_ylabel("조합 하한 대비 Gap(%)", fontsize=8, color="#666666")
fig.suptitle("CP-SAT 최선 해(파랑)의 하한 대비 Gap, 납기 v0.5 이하 제약, 2 workers (Java 예측 모델 기준, Unreal 실행 아님)", fontsize=9)
fig.tight_layout()
fig.savefig(OUT + "_gap_vs_time.png", dpi=130)
print(len(rows))
