# 정확 최적화 엔진 원시 결과 (exp/exact-engine)

오프라인 검증용이다. 운영 계산시간 안의 성과나 Unreal 실행 결과가 아니다. 조건: AGV 12, 버퍼 3, map_hong_factoryrun, 40cm/s.
문제 M = 완료시간만 최소화. 문제 D = M + 지연 대수·총 지연이 v0.5 이하. OPTIMAL만 전역 최적으로 본다.

| 파일 | 내용 |
|---|---|
| raw/lean_equivalence_small.jsonl | 축소 모델(lean)과 기존 모델 비교. 6~10대 12개, 문제 M, 150초, 2 workers |
| raw/nowait_small.jsonl | 의도적 대기를 금지했을 때의 최적값(opt/exact/nowait.py). 6·8대 6개, 문제 M |
| raw/cp300_60.jsonl, raw/cp300_events/ | 60대 5개 문제 D 300초. CheckPlan 위반 0, verify_schedule 오류 0 |

1,800초 원시 결과는 results/v0.6/raw/cp_due_1800_dev4/. d01의 총 지연 13,885(탐색 중 기록)와 13,967(최종 해)은 계산식 차이가 아니다.
두 값 모두 같은 완료 변수에서 읽으므로, 완료시간이 같은 다른 해가 마지막에 반환된 것이다. 최종 해의 값(13,967)을 쓴다.
