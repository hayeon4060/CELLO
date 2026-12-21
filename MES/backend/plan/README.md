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
```

- `testdata_unseen/`: 규칙·파라미터를 정한 뒤에 처음 쓴 시나리오 6개(규칙 조정에 쓰면 미사용 검증이 되지 않는다).
- `results/`: 현재 규칙으로 만든 실험 결과(`defaults.md`, `tune.md`, `tune_grid.csv`).
