# E047 공통 60대 병목 중심 탐색

- 문제: 완료시간 최소화, 지연 대수와 총 지연은 v0.5 이하. 도구는 브랜치 exp/exact-engine 19230d1의 `MES/backend/plan/opt/exact/guided.py`.
- `common_60.instance.json`: 입력
- `common_60.D.json`, `common_60.D.events.json`: 정확 엔진 작업에서 얻은 원본 결과. 59,297초, 606초 소요 (R047-0001)
- `common_60.D.rerun.*`: 같은 코드와 v0.5 초기해로 따로 다시 실행한 결과. 59,297초, 1,020초 소요, CPU를 다른 작업과 나눠 씀 (R047-0003). `steps.jsonl`은 시점별 기록
- 두 일정은 셋업시간이 다른(10,620초, 11,340초) 서로 다른 해이고 완료시간은 같다. 둘 다 독립 검사기 오류 0.
- 솔버가 한 번에 OPTIMAL을 낸 것이 아니라 찾은 해와 전체 문제의 증명 하한이 같아 최적으로 본다. Experiment Master의 `solver_status`는 FEASIBLE로 둔다.
