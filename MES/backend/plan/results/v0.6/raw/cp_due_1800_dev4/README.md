# 납기 제약 정확 모델 1,800초 (development 60대 4개, 12/22 19:27 사용자 지시)
- 모델: opt/cello_cp.py 전체 모델(투입·셀 배정·셀 안 순서·출발 시각 모두 자유) + 지연 대수·총지연 ≤ v0.5, 조합 하한 주입, 상한 = v0.5 완료, v0.5 해 힌트, 2 workers, 제한 1,800초, 2개씩 동시 실행(4 vCPU Xeon 2.3GHz).
- 도구: opt/v06/cp_due_long.py(실행), opt/v06/long_report.py(체크포인트·그래프). 검증: CheckPlan(*.check.json), 독립 검사기 exp/exact-engine 3590621 verify_schedule.py(*.verify.json).
- 결과: 4개 모두 FEASIBLE(최적 증명 없음). 증명 하한은 주입한 조합 하한에서 오르지 않음. 그래서 Exact Gap은 미확정.
- d01 모델 내부 총지연(13885)과 사건 재생 총지연(13967)이 82초 다름. 완료시간·지연 대수는 같음. KPI는 CheckPlan 값을 쓴다.
- 이 4개 해와 300초 해(cp_due_constrained_dev4)는 별도 실행이라 탐색 경로가 다르다(예: d08 300초 시점 값이 이전 300초 실행과 다름).
