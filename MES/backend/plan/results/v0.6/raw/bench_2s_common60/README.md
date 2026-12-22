# 60대 전략별 계산시간 (2초 목표용, v0.6 protocol 판정과 별도)
- 입력 UNREAL/TestData/common_60, AGV 12, 버퍼 3, map_hong_factoryrun, 40cm/s, 규칙 0.5.0-draft. 도구 Bench60(검증 전용). 시간 = PlanSim 생성~끝(입력 읽기·KPI·검증 제외, StrategyRunner와 같은 범위).
- bench_cold.jsonl: JVM 5번 새로 띄움, 각 JVM에서 전략 5개를 1회씩 FIFO→MAKESPAN→SLACK→SETUP→BALANCE 순서로(FIFO만 완전 무예열).
- bench_warm.jsonl: 한 JVM에서 전략마다 6회, run 1 제외 5회가 예열 뒤 값.
- refine_v06_common60.jsonl: v0.6 후보(ba67b67 RefineV06, v0.5+bnRefine 두 번 계산) msMedian5, JVM 3번.
- 환경 env.txt. 측정 때 다른 무거운 작업 없음(정확 모델 끝난 직후).
