# 예상과 Unreal 실행 비교: 통계 화면 구현 인계

통계 화면에서 고른 실행이 예상과 어디서부터 달라졌고 병목이 어디였는지 보여 주기 위한 자료다. 비교 계산은 끝나 있고, 화면은 아직 없다.

## 파일

| 파일 | 내용 |
|---|---|
| `MES/frontend/src/runDiff.js` | 비교 계산. 입출력과 외부 라이브러리가 없는 함수 |
| `MES/frontend/src/runDiff.test.js` | 테스트 4개. `node --test src/runDiff.test.js` |
| `docs/run-diff/plan-events.json`, `actuals.json` | 예시 입력(8대, SETUP). 두 API의 응답 그대로 |
| `docs/run-diff/example.html` | 예시 화면. 브라우저로 연다 |

예시의 실적은 Unreal이 아니라 Java 엔진에 지연을 일부러 넣어 만들었다(MRG-02 작업 +180초, 모든 이동 +20초). **실제 Unreal 실적으로는 아직 확인하지 않았다.**

## 입력과 호출

```js
import { compareRuns } from '../runDiff.js'
const plan = useApi(`/runs/${runId}/plan-events`)
const actual = useApi(`/runs/${runId}/actuals`)
const r = plan.data && actual.data ? compareRuns(plan.data, actual.data) : null
```

서버와 DB는 바꾸지 않아도 된다. 시각 `t`는 06:00부터 흐른 초, 차이는 실행 − 예상이다. 셀 id는 `TRIM-02` 모양이라 화면에서는 `TR-02`로 바꿔 보여야 한다.

## 화면에 표시할 항목

필수 5개부터 만들고, 나머지는 시간이 되면 넣는다.

| 순서 | 항목 | 결과 필드 |
|---|---|---|
| 필수 1 | 비교 가능 여부. `comparable`이 false면 이유만 보이고 아래는 숨긴다 | `comparable`, `checks[{level, text}]` |
| 필수 2 | 전체 완료시간, 납기 지연, 셋업의 예상·실제·차이 | `kpi.plan`, `kpi.actual` |
| 필수 3 | 처음 늘어난 곳, 처음 바뀐 결정 | `firstDelay{kind, where, sec, t, vehicleId}`, `firstDecision{kind, t, text}` |
| 필수 4 | 많이 늘어난 작업·이동 상위 5개 | `origins[{kind, where, count, over, sec, max}]` |
| 필수 5 | 예상 병목과 실제 병목, 공정별 부하 | `bottleneck.plan/actual{type, load}`, `types[]` |
| 선택 | 전체 완료시간이 달라진 이유 | `chain.rows[{kind, type, plan, actual, diff}]` |
| 선택 | 시간대별 공정 부하 | `windows` |
| 선택 | 차량별 차이와 구간 | `vehicles[{id, plan, actual, diff, parts}]` |

`firstDelay`와 `firstDecision`은 없으면 `null`이다. 모든 차가 끝나기 전에는 `complete`가 false이고 `chain.rows`의 실제 값이 0이므로 완료시간 비교와 `chain`을 숨긴다.

## 완료 조건

1. 완료된 실행을 고르면 필수 5개가 보인다.
2. 예시 입력으로 가장 많이 늘어난 곳이 MRG-02 작업 +9분, 전체 차이가 +5분 30초로 나온다.
3. `fake-unreal.mjs` 실적은 "비교 불가"와 이유가 보인다.
4. 실행 중이거나 실적이 없을 때 오류 없이 안내 문구가 보인다.
5. 실제 Unreal 60대 실행 하나로 확인하고, 화면의 완료 시각이 실행 이력 표와 같다.
6. `package.json`의 `test` 목록에 `src/runDiff.test.js`를 넣고 기존 테스트, lint, 빌드가 통과한다.

## 알아 둘 점

- **셀에 들어가는 시간은 작업과 구분되지 않는다.** FactoryRun은 코어가 작업을 시작시킨 시각을 `vehicle.cellIn`으로, 화면에서 작업이 실제로 끝난 시각을 `vehicle.cellOut`으로 남긴다. 그래서 대기 칸에서 셀로 들어가 자리 잡는 시간이 `origins`의 `kind: 'work'`에 들어간다. 셋업이 있는 방문도 같다. 셀에서 나가는 주행은 다음 `move`에 들어간다.
- 그래서 `work`가 늘었다고 작업이 느려졌다고 쓰지 않는다. 화면 이름은 "작업(셀 진입 포함)"으로 한다. 나누어 보려면 셀에 자리 잡은 시각을 Unreal이 따로 보내야 한다. 지금 사건 형식에는 없다.
- FactoryRun은 지금 `agv.blockStart`를 보내지 않는다. AGV 정체는 이동시간이 늘어난 것으로 나타난다.
- 사건에는 전략 이름만 있고 규칙 버전은 없다. 버전은 Unreal 로그로 확인한다.
- 처음 바뀐 결정 뒤에는 다른 계획이 실행된 것이라, 뒤쪽 차의 차이를 한 가지 지연 탓으로 돌릴 수 없다.
- 병목은 셀당 (작업 + 셋업) ÷ 전체 완료시간이 가장 큰 공정이다.
