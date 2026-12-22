"""v0.5 MAKESPAN 최종 판정(k1~k8). FinalEvalV05 출력(results.jsonl, 사건 파일)에 하한(bounds.makespan_lb)과
독립 검사(CheckPlan) 위반 수를 붙여 판정표(md)와 원시 JSONL을 만든다. 기준은 results/v0.5/holdout_protocol.md(실행 전 커밋).
사용: python3 final_v05.py <FinalEvalV05 출력 폴더> <시나리오 상위 폴더> <맵 폴더> <클래스 경로> <출력 md> <출력 jsonl>"""
import datetime
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from bounds import makespan_lb  # noqa: E402
from cello_cp import load  # noqa: E402

TIME_LIMIT_MS = 10000.0
GAP_LIMIT = 3.0


def main():
    src, scen_root, mapdir, cp, out_md, out_jsonl = sys.argv[1:7]
    rows = [json.loads(l) for l in open(os.path.join(src, "results.jsonl"), encoding="utf-8")]
    commit = subprocess.run(["git", "-C", HERE, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    now = datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds")
    cond = ["--agv", "12", "--buffer", "3", "--map", mapdir, "--speed", "40"]
    by = {}
    lbs = {}
    for r in rows:
        sc = r["scenario"]
        if sc not in lbs:
            inst = os.path.join(src, sc + ".inst.json")
            subprocess.run(["java", "-cp", cp, "cello.plan.ExportInstance", os.path.join(scen_root, sc), inst, *cond], capture_output=True, check=True)
            lbs[sc] = makespan_lb(load(inst))
        tag = f"{sc}__{r['strategy']}__{r['ruleSetVersion'][:3]}"
        chk = subprocess.run(["java", "-cp", cp, "cello.plan.CheckPlan", os.path.join(scen_root, sc), os.path.join(src, tag + ".json"), *cond],
                             capture_output=True, text=True)
        c = json.loads([x for x in chk.stdout.splitlines() if x.startswith("{")][-1])
        r["check_violations"] = len(c["violations"])
        r["check_makespan"] = c["kpi"]["makespanSec"]
        by.setdefault(sc, {})[(r["strategy"], r["ruleSetVersion"][:3])] = r
    jl = open(out_jsonl, "w", encoding="utf-8")
    md = ["# v0.5 MAKESPAN 최종 독립 검증 k1~k8 (1회 실행, 자동 생성)", "",
          f"- 실행: {now} (UTC), 커밋 {commit}. 기준은 holdout_protocol.md(실행 전 커밋). k1~k8은 이 실행으로 소진.",
          "- Java 예측 시뮬레이터(PlanSim) 결과다. Unreal 실제 실행 성과가 아니다. MAKESPAN 외 전략의 성능은 검증 대상이 아니다.",
          "- 하한 = opt/bounds.py makespan_lb(유효 하한). Gap = (완료시간 − 하한) / 하한 × 100. 위반 = Validator(실행 중) + CheckPlan(사건 파일 재검사) 합.",
          "- 계산시간 = 같은 JVM에서 예열 1회 뒤 5회 반복의 중앙값(계획 생성 + 시뮬레이션). 기준 v0.5 ≤ 10,000 ms.", "",
          "| 시나리오 | 대수 | 하한(초) | 알고리즘 | 완료시간(초) | Gap(%) | 지연 대수 | 총 지연(초) | 계산 중앙값(ms) | 위반 | 합격 |",
          "|---|---|---|---|---|---|---|---|---|---|---|"]
    allpass = True
    for sc in sorted(by):
        lb, parts = lbs[sc]
        x = by[sc]
        v4, v5 = x[("MAKESPAN", "0.4")], x[("MAKESPAN", "0.5")]
        k4, k5 = v4["kpi"], v5["kpi"]
        n = k5["vehicles"]
        checks = {
            "gap<3%": 100 * (k5["makespanSec"] - lb) / lb < GAP_LIMIT,
            "완료·위반0": k5["completed"] == n and k5["finished"] and v5["violations"] == 0 and v5["check_violations"] == 0,
            "완료시간<=v0.4": k5["makespanSec"] <= k4["makespanSec"],
            "지연대수<=v0.4": k5["lateCount"] <= k4["lateCount"],
            "총지연<=v0.4": k5["totalTardinessSec"] <= k4["totalTardinessSec"] + 1e-9,
            "계산시간": v5["timeMedianMs"] <= TIME_LIMIT_MS,
            "사건 재계산 일치": abs(v5["check_makespan"] - k5["makespanSec"]) < 1e-6,
        }
        ok = all(checks.values())
        allpass &= ok
        for (s, v), lab in ((("FIFO", "0.4"), "FIFO"), (("MAKESPAN", "0.3"), "v0.3 MAKESPAN"), (("MAKESPAN", "0.4"), "v0.4 MAKESPAN"), (("MAKESPAN", "0.5"), "v0.5 MAKESPAN")):
            r = x[(s, v)]
            k = r["kpi"]
            gap = 100 * (k["makespanSec"] - lb) / lb
            viol = r["violations"] + r["check_violations"]
            verdict = ("합격" if ok else "불합격: " + ", ".join(c for c, b in checks.items() if not b)) if v == "0.5" else "-"
            md.append(f"| {sc} | {n} | {lb:.0f} | {lab} | {k['makespanSec']:.0f} | {gap:.2f} | {k['lateCount']} | {k['totalTardinessSec']:.0f} | {r['timeMedianMs']:.0f} | {viol} | {verdict} |")
            jl.write(json.dumps(dict(measured_at=now, git_commit=commit, algorithm_version="v" + v, engine="java-plansim", method="rule", strategy=s,
                                     rule_set_version=r["ruleSetVersion"], config_id="default", scenario_id=sc, dataset_split="final-holdout-v05",
                                     environment_id=f"container-{os.cpu_count()}vcpu", execution_status="OK" if k["finished"] else "UNFINISHED",
                                     validation_status="Validator+CheckPlan 위반 0" if viol == 0 else f"위반 {viol}", evidence_type="재현",
                                     metrics={"makespanSec": k["makespanSec"], "makespanLowerBoundSec": lb, "makespanGapPct": round(gap, 4),
                                              "lateCount": k["lateCount"], "totalTardinessSec": k["totalTardinessSec"], "setupTotalSec": k["setupTotalSec"],
                                              "cellUtilSpreadPct": k["cellUtilSpreadPct"], "minSlackSec": k["minSlackSec"],
                                              "computeMillisMedian5": r["timeMedianMs"], "violations": viol},
                                     times_ms=r["timesMs"], lb_parts=parts, checks=checks if v == "0.5" else None,
                                     note="k1~k8 1회 실행(소진). 계산시간은 예열 1회 뒤 5회 중앙값."), ensure_ascii=False) + "\n")
    md += ["", f"**종합: {'8개 모두 합격 → v0.5 MAKESPAN 최종 채택 후보' if allpass else '불합격 시나리오 있음 → 채택 후보 아님(재튜닝·기준 변경 없음)'}**"]
    open(out_md, "w", encoding="utf-8").write("\n".join(md) + "\n")
    print("\n".join(md))


if __name__ == "__main__":
    main()
