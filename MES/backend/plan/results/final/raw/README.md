# orders-v1 개발 53개 원시 결과 (Java 예측 모델)

조건: AGV 12, 버퍼 3, map_hong_factoryrun, 40 cm/s. 데이터 orders-v1(태그 dataset/orders-v1 c3cd380) development 53개만. 검증·극단·Holdout은 쓰지 않았다.

## dev_baseline/ (v0.6 후보 447bd6e 규칙)
- eval_dev.jsonl: EvalV06(FIFO, v0.5 MAKESPAN, v0.6 후보), 시간 = 같은 JVM 첫 회 + 5회 중앙값. 측정 때 다른 작업과 겹친 구간이 있어 시간은 참고값.
- other_dev.jsonl: SLACK·SETUP·BALANCE(0.5.0-draft) RunOne 결과.
- lb.jsonl: opt/v06/judge_lb.py(max(makespan_lb, cell_bound MRG)).
- verify.jsonl: opt/exact/verify_schedule.py, V06·FIFO 사건 106개 오류 0.
- decomp.jsonl: opt/v06/fifo_headroom.py 손실 분해(V06, FIFO).
- events.tgz: FIFO·V05·V06 사건 파일.

## dev_v07/ (v0.7 후보 PlanV07, 이 커밋)
- eval.jsonl: EvalFinal(FIFO, v0.5, v0.7). 한 개씩, 다른 무거운 작업 없이 측정. v07_used = 고른 후보(k순위.r재배치[+search]).
- verify.jsonl: V07 사건 53개 독립 검사기 오류 0, 완료시간 일치.
- events_v07.tgz: V07 사건 파일.
- cand_k6.jsonl: EvalCand, 후보 계획(순위 6 × 재배치 0/1 × 셀 안 변형 3)별 KPI. 후보 묶음을 고르는 데 쓴 자료.
- s2.jsonl: EvalSearch, 지역 탐색 평가 횟수별 최선 완료시간 추적(탐색 예산을 고르는 데 쓴 자료). 병렬 2개로 돌려 시간은 참고값.

정확해 기준(10대): 정확 엔진 스레드 /mnt/project-files/orders-v1/exact/loss10.jsonl(문제 D, 9개 OPTIMAL, dev10은 미증명이라 하한 사용).

## val_v07/ (검증 30개, 후보 선정용) · stress_v07/ (극단 14개, 강건성 따로)
- eval.jsonl: EvalFinal(FIFO, v0.5, v0.7). v06.jsonl: EvalV06(v0.6 후보 비교용). lb.jsonl: judge_lb. verify.jsonl: V07 사건 독립 검사기(검증 30·극단 14 모두 오류 0).
- 극단 첫 몇 개는 검사기 실행과 시간이 겹쳐 계산시간이 조금 높을 수 있다(강건성 참고값).
- 검증·극단 결과로 규칙을 고치지 않았다.
