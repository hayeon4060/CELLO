# v0.5 최적화·최적성 검증 도구 (실험 브랜치 exp/opt-v0.5)

팀 통합 코드(MES·Unreal)와 독립된 실험용이다. Java 계산기(`src/`)의 동작은 바꾸지 않는다(PlanSim에 읽기 전용 접근자만 추가).

## 구성
- `cello_cp.py` 정확 모델(OR-Tools CP-SAT). PlanSim과 같은 물리 규칙(셀 점유·블로킹·셀 앞 버퍼·AGV 동반·차종 의존 셋업·이동시간)을 정수 초로 적는다.
  - 전략 모드 PlanSim은 `releaseAt`을 보지 않으므로 기본은 투입 시각 제약이 없다(`respect_release=True`로 켬).
  - `check <정규화 입력> <규칙 사건 JSON>`: 규칙 일정을 모델에 고정해 실행 가능한지 본다(완화 관계 시험). 하한이 유효하려면 모든 규칙 일정이 통과해야 한다.
- `bounds.py` 조합 하한(증명 가능, 빠름): 단계별 병렬기계 하한, AGV 하한, 셀 2개 종류의 분할 하한(차종 단위 나눔 × 셋업 경로), 셋업 합 하한.
- `run_exp.py` 실험 실행기: 규칙 10종(v0.3·v0.4 × 5전략) KPI, 하한, CP-SAT 해를 JSONL 한 줄씩 남긴다. CP 해는 사건 파일로 바꿔 Java `CheckPlan`(Validator·KpiCalculator)으로 다시 확인한다.
- Java: `ExportInstance`(시나리오 → 정규화 입력, 작업·셋업·이동 시간은 PlanSim 계산식 그대로), `CheckPlan`(외부 사건 파일 검사·KPI).

## 실행 예
```
javac -encoding UTF-8 -d out src/cello/plan/*.java
java -cp out cello.plan.ExportInstance <시나리오> inst.json --agv 12 --buffer 3 --map <map_hong_factoryrun> --speed 40
pip install ortools==9.15.6755
python3 opt/cello_cp.py makespan inst.json 60 [규칙 사건 JSON(초기해)]
python3 opt/bounds.py inst.json
```

## 판정 규칙
- 최적 증명은 solver_status가 OPTIMAL일 때만. FEASIBLE이면 상한(해)과 하한만 적는다.
- Gap = (값 − 하한) / 하한. 하한은 max(CP-SAT 증명 하한, bounds.py 하한).
- makespan 풀이의 수평선은 가장 좋은 규칙 해의 완료시간이다(그보다 나쁜 해만 자르므로 최적값·하한에 영향 없음).
- Java 예측 시뮬레이터 기준 값이다. Unreal 실제 실행 성과가 아니다.

## v0.5 최종 검증 시나리오
`testdata_holdout_v05/k1~k8`(시드 601~608, `scripts/make_holdout_v05.py`)은 v0.5 규칙을 바꾸기 전에 만들어 고정했다. 규칙 개발·탐색·디버깅에 쓰지 않는다.
