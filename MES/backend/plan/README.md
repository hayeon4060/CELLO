# 백엔드 계획 계산기 (plan)

Unreal 시뮬레이션 코어와 **따로** 구현한 계산기다. 같은 입력으로 계산한 결과가 Unreal 결과와 같은지 비교해 규칙 해석이 맞는지 검증한다.
규칙은 `docs/07_Unreal_시뮬레이션_상세설계.md`를 따른다. Unreal 코어의 코드를 옮겨 쓰지 않는다.

## 실행

Java 17 이상이면 된다(외부 라이브러리 없음).

```
cd MES/backend/plan
javac -encoding UTF-8 -d out src/cello/plan/*.java
java -Dfile.encoding=UTF-8 -cp out cello.plan.Main <시나리오 폴더> <결과 JSON>
```

예: `java -cp out cello.plan.Main ../../../UNREAL/TestData/small ../../../UNREAL/Saved/Sim/plan_small.json`

- 입력: 시나리오 폴더의 `workorder.json`, `layout.json`, (선택) `points.csv`, `edges.csv`
- 출력: `docs/06` §5 형식 사건 JSON
- 1차 제한: `variation.workTimePct`가 0이 아니면 계산하지 않는다(난수 흐름을 맞추지 않음).

## 비교

1. 위 명령으로 `UNREAL/Saved/Sim/plan_<시나리오>.json`을 만든다.
2. Unreal 자동 테스트 `CELLO.Sim.Backend`를 실행한다. 어긋난 차와 첫 다른 사건이 출력된다.

## 목적별 전략 비교 (v0.2.0-draft)

규칙은 `docs/09_스케줄링_전략_규칙.md`, 실험 결과는 `docs/10_스케줄링_전략_실험결과.md`. 전략을 주지 않으면 위의 기존 경로와 결과가 같다.

```
java -Dfile.encoding=UTF-8 -cp out cello.plan.Compare <시나리오 폴더> --agv 12 --buffer 3 --map <지도 폴더> --speed 40
java -Dfile.encoding=UTF-8 -cp out cello.plan.Tune --unseen --out tune.md --csv grid.csv   # 파라미터 탐색(학습/검증/미사용)
java -Dfile.encoding=UTF-8 -cp out cello.plan.StrategyTests                                 # 자동 시험
scripts/run-strategy-experiments.sh results                                                 # 위 실험 전체 재생성
java -Dfile.encoding=UTF-8 -cp out cello.plan.TuneV04 --search --out results/v0.4/search.md --csv results/v0.4/search_grid.csv  # v0.4 탐색(약 11분)
java -Dfile.encoding=UTF-8 -cp out cello.plan.TuneV04 --eval --final --out results/v0.4/eval.md                               # FIFO·v0.3·v0.4 비교 + g1~g8
```

- `testdata_unseen/`: 규칙·파라미터를 정한 뒤에 처음 쓴 시나리오 6개(규칙 조정에 쓰면 미사용 검증이 되지 않는다).
- `results/`: 현재 규칙으로 만든 실험 결과(`defaults.md`, `tune.md`, `tune_grid.csv`).
- `testdata_v04_unseen/`: v0.4 미사용 g1~g8(시드 401~408). 규칙 고정(커밋 52cd0e2) 뒤 한 번 실행했다. 이후 규칙을 고치면 이것도 검증으로 내리고 새 시나리오를 만든다.
- `testdata_holdout/`: 최종 독립 검증용 h1~h8(시드 501~508). 아직 실행하지 않았다. 튜닝·정합·디버깅에 쓰지 않고, 채택할 버전이 정해진 뒤 팀이 결정했을 때만 한 번 돌린다. 탐색·정합 도구는 이 폴더를 찾지 않는다.
- `results/v0.3/`: v0.3 결과 고정본(루트의 `defaults.md`·`tune.md`·`tune_grid.csv`와 같은 내용, 다시 돌려도 바뀌지 않게 따로 둔다). 버전별 이력은 `docs/15_스케줄링_전략_버전_이력.md`.
- 지시서의 `ruleSetVersion`은 필수이고 `0.3.0-draft`, `0.4.0-draft`만 받는다. 그 밖이면 `UnsupportedRuleSetVersionException`.
- `results/v0.4/`: v0.4 탐색(`search.md`, `search_grid.csv`)과 비교(`eval.md`). v0.4는 지시서 `ruleSetVersion: "0.4.0-draft"`로 쓴다(Java 기본은 아직 0.3).

## 실험 결과 누적 (Experiment Master)

모든 실험은 `results/experiment_master.csv` 한 곳에 쌓는다(한 행 = 한 실행의 지표 하나). 열과 지표 정의는 `results/experiment_schema.json`, 공장 조건·파라미터·시나리오는 `results/experiment_configs.json`, 실행별 원시값은 `results/raw/`에 있다. 기존 행은 고치지 않는다. 핵심 성과는 `docs/portfolio_master.md`에 정리한다.

```
python3 scripts/record_experiment.py java --help                     # 전략을 실행해 결과를 붙인다. Solver·Unreal 결과는 import
python3 scripts/generate_report.py --check --against origin/<기준 브랜치>  # 규칙 검사(기존 행 변경 포함)
python3 scripts/generate_report.py --out report.html                  # 비교표·그래프 생성(커밋하지 않는다)
```
