# 통합 비교 결과 형식 (1판, 12/23)

파일은 JSONL, 한 줄 = 시나리오 1개 × 방식 1개 × 전략 1개 × 문제 1개. 모르는 값은 키를 빼거나 null로 두고 0으로 채우지 않는다. 파생값(개선율, Gap, UPH)은 넣지 않는다. 성과 스레드가 원시 값에서 계산한다.
위치: `/mnt/project-files/integrated-eval/in/<담당>/<이름>.jsonl` (담당: `data`, `exact`, `fast`). 원시 결과(사건 JSON, 로그)는 각자 브랜치나 폴더에 두고 `raw`에 경로를 적는다.
**독립 Holdout 결과는 이 폴더에 두지 않는다.** 두 엔진 스레드가 볼 수 있기 때문이다. Holdout은 데이터셋 스레드가 성과 스레드에 경로를 직접 알린다.

## 1. 시나리오 (`data`)
{"scenario_id","dataset_version","split":"development|validation|stress|holdout","vehicles":60,"input_hash","seed","quality_pass":true,
 "factors":{"규모","차종 구성","옵션 비율","차종·옵션 관계","주문 묶음","납기","입력 순서"},"path"}

## 2. 스케줄 결과 (`fast`: FIFO, v0.5, v0.6 / `exact`: CP-SAT)
{"scenario_id","dataset_version","input_hash","method":"FIFO|v0.5|v0.6|CP-SAT","strategy":"FIFO|MAKESPAN|SETUP|SLACK|BALANCE","problem":"M|D",
 "makespan_sec","completed","vehicles","late_count","total_tardiness_sec","setup_count","setup_sec","util_spread_pct",
 "violations","verifier_errors","commit":"40자리","environment","measured_at","raw"}
- 규칙 방식은 `problem`을 생략한다. D의 납기 조건(지연 대수와 총 지연 ≤ v0.5)을 지켰는지는 같은 파일의 v0.5 값으로 판정하므로 v0.5도 반드시 넣는다.
- `fast` 계산시간: `"runtime_ms":[5회 값]`, `"runtime_state":"warm|new_jvm"`, `"jvm"`. 다른 작업과 CPU를 나눠 썼으면 `"shared_cpu":true`.
- `exact` 추가: `"solver_status"`, `"lower_bound_sec"`, `"proof":"OPTIMAL|해=하한|없음"`, `"best_found_sec"`(최선 해를 찾은 시점), `"wall_sec"`, `"time_limit_sec"`, `"workers"`, `"initial_solution"`.

## 3. 하한만 구한 경우 (`exact`)
{"scenario_id","dataset_version","input_hash","method":"LB","problem":"M","lower_bound_sec","bound_method","wall_sec","commit","raw"}
- D의 하한은 M에 쓰지 않는다. M의 하한은 D에도 쓸 수 있다.

## 성과 스레드가 계산하는 값
- 개선율 = (FIFO − v0.6) ÷ FIFO. UPH = 완료 대수 ÷ 완료시간(시간).
- Exact Gap = (v0.6 − 최적값) ÷ 최적값. 증명된 시나리오만. OPTIMAL과 "해=하한"은 개수를 따로 센다.
- Best-Known Gap = (v0.6 − CP-SAT 최선 해) ÷ CP-SAT 최선 해. v0.6이 더 좋으면 음수 그대로.
- Lower-Bound Gap = (v0.6 − 하한) ÷ 하한.
- 문제 D의 값은 v0.6이 D의 납기 조건을 지킨 시나리오에서만 계산한다. 세 Gap과 M, D는 한 평균으로 묶지 않는다.
