# FIFO 대비 개선 가능 영역 분석 (12/23 01:26 사용자 요청, 분석 전용, 알고리즘 변경 없음)
모든 값은 Java 예측 모델(PlanSim) 한 조건: AGV 12, 버퍼 3, map_hong_factoryrun, 40cm/s, 규칙 0.5.0-draft. Unreal 값과 섞지 않음.
대상: common_60(= v2_due50, UNREAL/TestData/common_60, 개발에 이미 쓴 주문서) + testdata_v06 development 25개(d16 300대 제외).

## FIFO 결정 로직 (코드 Strategies.Fifo, Strategy, PlanSim.releaseByStrategy)
- 투입 순서: strictOrder=true → 투입 대기 차량 중 작업지시서 줄 순서 맨 앞 1대만 후보. 납기 위험·필수 주문 앞당김 없음(urgentFirst=false, dueGuard는 strictOrder면 꺼짐). 필수 주문 지정 시에만 예외.
- 투입 시점: AGV가 비어 있고 첫 공정 셀에 자리가 있으면 즉시. 흐름 제어(bnTarget·maxWip) 없음.
- 셀 배정(모든 공정): 전략 기준 없음 → 공통 동점 규칙(예상 대기 짧은 셀 → 셋업 없는 셀 → 가까운 셀 → 셀 번호).
- 셀 안 순서: 대기열에서 먼저 도착한 차(같으면 투입 순서). 차종 셋업을 보지 않음(셀 선택 동점 규칙에서만 간접 고려).

## 완료시간 분해 (opt/v06/fifo_headroom.py)
병목 MRG 임계 셀(마지막 차가 가장 늦게 끝나는 셀)의 시간선 하나를 구간으로 자른다. 각 항은 서로 다른 구간이라 합 = 완료시간(residual 0, 모든 52개 일정 확인).
완료시간 = 조합 하한 LB[최소 앞부분 hmin + MRG 셀당 필수 작업 W/2 + 하한 셋업·나머지 + 최소 뒷부분 tmin] + 앞부분 초과 + 작업량 불균형 + 셋업 초과 + 셀 유휴(블로킹 / 상류·투입 공급 부족 / 이동 중) + 끝 차 선택 + 끝부분 대기 + 다른 셀이 더 늦게 끝남.
"하한 셋업·나머지"는 LB에서 다른 세 항을 뺀 값이라 분할 하한의 여유도 들어 있다. 그래서 셋업 초과가 음수일 수 있다.
AGV 대수·버퍼·이동 속도 영향은 분해에 넣지 않고 조건 하나만 바꾼 대조 실행(counterfactual/)으로 따로 잰다. 대조 실행은 결정도 바뀌므로 분해 항과 더하면 안 된다.

## 달성률
최대 개선 폭 = FIFO − 최적값. 최적값이 증명되지 않으면 [유효 하한, 알려진 최선 실행 가능 해] 범위이므로 달성률 = (FIFO − CELLO)/(FIFO − 최적값)은 [(F−C)/(F−LB), (F−C)/(F−best)] 범위.
common_60: 문제 M(납기 제약 없음) 하한 59,177(exp/exact-engine 19230d1), 최선 해 59,297(문제 D 증명 최적이자 M의 실행 가능 해). FIFO는 납기 조건이 달라 문제 D 최적값을 기준으로 쓰지 않는다.
development: 하한 = bounds.makespan_lb, 최선 해 = min(v0.5, v0.6 후보, CP-SAT 1,800초 해 4개).

## 파일
headroom_dev.jsonl(시나리오별 FIFO·v0.5·v0.6 후보 KPI, 하한, 최선 해, 개선율, 달성률 범위, 대조 실행 차이), decomp_dev.jsonl(FIFO·v0.5 분해), kpi/, counterfactual/(agv60·buf30·speed100x), events_common60/(FIFO·MAKESPAN·R1(bnRefine=1)·CPD 사건).
