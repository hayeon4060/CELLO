# 15. MES 연동 계약 (확정 / 제안 / 미정 구분)

작성: 통합 세션(정예림). 하연 님(Spring)·유성 님(DB) 영역은 **합의 전에는 수정하지 않았다.** 아래 "제안"은 그분들이 확인하기 전까지 확정이 아니다.

## 1. 확정된 것 (이미 있는 문서·코드)
| 항목 | 근거 |
|---|---|
| 전략 지시서 `{strategyId, ruleSetVersion, params, requiredOrderIds}` | docs/11 §2 |
| 전략 5종, 규칙 버전 `0.3.0-draft`, 파라미터 이름 검증(모르는 이름·다른 버전 거부) | docs/09, 11. Unreal `CELLOSimLoader::ParseStrategy` |
| 예상 KPI·실행 KPI 필드 이름(같은 이름으로 1:1 비교) | docs/11 §5 |
| 실적 묶음 형식(`seq`, `events`), 같은 `seq` 두 번 오면 무시, 완료 요청 `{status,endT,lastSeq}` | docs/06 §5 |
| 작업지시 `GET /api/runs/{runId}/work-orders`, `GET /api/runs/{runId}/layout` | docs/06 §4 |

## 2. 이 브랜치에서 만든 것 (우리 담당 영역, 검증 완료)
`MES/backend/plan` (패키지 `cello.plan`, 순수 Java, Spring 없음). 하연 님이 부르는 **입구**이다.

| 클래스 | 역할 |
|---|---|
| `MesBridge.calculate(workOrdersJson, layoutJson, mapRoot, opt, strategyJsons)` | 파일 없이 MES JSON으로 전략별 예상 KPI·제약 위반·필수 주문 판정 계산. 결과에 `runId`, `inputHash` 포함 |
| `MesBridge.inputHash` | 주문·레이아웃·조건의 SHA-256. 예상 KPI와 실행 KPI를 같은 입력으로 짝짓는 열쇠 |
| `MesBridge.instruction(runId, inputHash, strategyJson)` | Unreal에 줄 지시서. **투입 순서·시각은 담지 않는다**(기존 재생 구조로 돌아가지 않음) |
| `ActualsLedger` (`MesBridge.newLedger`) | 실적 접수: 같은 `seq` 재전송 무시(DUPLICATE), 순서 뒤바뀜 보관(GAP)과 빠진 `seq` 보고(`missing()`), 완료 시 `lastSeq`까지 다 받았는지 확인, `plan.*`·`preview.*` 예정 사건 거부 |
| `ActualsLedger.executedKpi()` | 받은 확정 사건으로 실행 KPI 계산(예상 KPI와 같은 `KpiCalculator`) |
| `KpiCompare.compare(expected, executed)` | 필드별 차이·비율, 동일 여부 |

## 3. 제안 (하연 님과 합의 필요 — 미확정)
1. 계산 입구를 어디에 둘지. 하연 님은 12-18 DM에서 `com.varion.cello.mes.estimate`를 요청했으나, 이 계산기는 `MES/backend/plan`에 독립 모듈로 있고 Spring에 연결되지 않았다. **연결 방식(Gradle 모듈 의존 vs 소스 복사)은 미정.**
2. 계산 API 모양(제안): `POST /api/runs/{runId}/calculate` 본문 `{strategies:[지시서...], conditions:{agv,buffer,map,speedCmPerSec}}` → `MesBridge.calculate` 결과(`results[]` 안에 `strategy`, `kpi`, `violations`, `required`). 현재 `ProductionPlanController`에는 계획 가져오기·조회뿐이며 실행(run)·계산·실적 API는 없다.
3. 전략 선택 저장: 사용자가 고른 지시서를 `runId`와 함께 저장하고 `GET /api/runs/{runId}/strategy`로 Unreal이 받는다(제안).
4. 실적 수신 `POST /api/runs/{runId}/actuals`는 `ActualsLedger.accept`를 그대로 쓰면 된다. 응답에 `ACCEPTED/DUPLICATE/GAP`과 `missing`을 돌려 주면 Unreal이 재전송할 수 있다(제안).
5. 비교 조회 `GET /api/runs/{runId}/kpi-compare` → `{expected, executed, compare}`(제안).

## 4. DB (유성 님 — 미확정)
저장해야 할 항목(docs/11 §5): 전략 ID, 규칙 버전, 파라미터 JSON, 필수 주문 목록, 예상 KPI, 실행 KPI, 계산 시각. **추가로 `inputHash`(입력 지문)를 저장하면** 같은 입력끼리만 비교할 수 있다(제안). DM(15:12)에 대한 답은 아직 없다.

## 5. 아직 정하지 못한 것
- 지시서와 work-orders를 한 번에 줄지(지시서 안에 주문 풀 포함) 따로 줄지.
- 실적 전송 주기·재시도 규칙의 구체 값(docs/06은 1초 또는 200개).
- `ruleSetVersion` 운영: v0.3·v0.4 병행 여부(docs/14 §6).
