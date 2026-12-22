# v0.6 MAKESPAN 실험 원시 결과 (exp/opt-v0.6, 독립 검증 데이터 미사용)

모든 값은 Java PlanSim 예측 또는 CP-SAT 정확 모델 값이며 Unreal 실행 성과가 아니다. 조건 AGV 12·버퍼 3·map_hong_factoryrun·40cm/s.
데이터: testdata_v06 development(chore/experiment-master af2b864, 300대 d16 제외 25개)와 그 앞 12·15·20대 부분 문제, v2_* 앞 6~10대(opt-study).

| 파일 | 내용 |
|---|---|
| raw/lb_dev.jsonl | development 25개 조합 하한(bounds.makespan_lb) |
| raw/v05_loss_decomp_*.jsonl | v0.5 손실 분해(opt/v06/loss_decomp.py) |
| raw/endgame_a_dev_try2.jsonl | A안(끝부분 재최적화, EndgameV06 K=10 예산 200) |
| raw/portfolio_dev_*.jsonl | 변형 계획 후보(PortfolioV06 P=3, 계산 6회). seq=단독 실행 시간, parallel2=2개 동시 |
| raw/exhaustive_release_small.jsonl | 투입 순서 완전탐색(ExhaustiveRelease, 300초 제한) |
| raw/cp_exact_small.jsonl | CP-SAT 최적 증명 12개(4 workers, 180초 제한) |
| raw/cp_prefix_12_20.jsonl, lb_v05_prefix_12_20.jsonl | 12·15·20대 부분 문제 CP-SAT 300초(2 workers, v0.5 초기해)·하한·v0.5 |
| raw/approach_comparison_small.jsonl | 접근 방식 비교(완전탐색·CP-SAT·v0.5), "이번에 재구성해 측정" |

Gap: Exact = (값 − 증명된 최적)/최적, Certified = (값 − 하한)/하한. OPTIMAL만 최적으로 본다.
| raw/refine_inside_dev.jsonl | 끝부분 재배치 1차(덩어리 안 순서만, RefineV06) |
| raw/refine_ends_dev.jsonl | 끝부분 재배치 2차(마지막 차종 덩어리 선택 추가). 시간 = 같은 JVM 5회 중앙값(v0.5+재배치 2회 계산 합) |
| raw/refine_joint_dev.jsonl | 끝부분 재배치 3차(bnRefine=2, 두 셀+하류 공정 목록 일정 예상). 2차보다 개선 1개 적음 |
| raw/counterfactual_agv_buffer_dev.jsonl | AGV 60대·버퍼 30칸 대조 실행. 25개 모두 완료시간 변화 0 |
| raw/cp_due_constrained_dev4.jsonl, raw/cp_due_events/ | 납기 제약(지연<=v0.5) 정확 모델 300초 4개, 해 사건 파일(CheckPlan 위반 0) |
| raw/lb_relax2.jsonl | MRG+FINAL 2단계 완화 하한(opt/v06/relax2.py). 10대 이하만 강화(최적값 이하 확인), 12대 이상은 강화 0 |
