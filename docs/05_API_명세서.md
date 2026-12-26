# API 명세서

> 상태: v0.9 (2026-12-24). 지금 백엔드에 있는 API만 남기고 다시 썼다. 재설계 이전(v0.8) 상세는 git 이력에서 본다.
> 이 문서는 공통 규칙, 기준정보, 생산계획, 계산, 조건을 다룬다. **배포, 미리보기, 운영, Unreal 실적, 대시보드, 통계는 [19_운영_실적_대시보드_API](19_운영_실적_대시보드_API.md)** 에 있다.
> 관련 문서: [01_시스템_구성도](01_시스템_구성도.md), [03_페이지별_기능_명세서](03_페이지별_기능_명세서.md), [04_DB_설계서](04_DB_설계서.md), [11_전략_명세_파라미터_계약](11_전략_명세_파라미터_계약.md)
> 팀이 함께 정하는 목표 계약은 [Confluence 3-4. API 명세서](https://ll51994060.atlassian.net/wiki/spaces/CELLO/pages/7012405)에 있다.

## 1. 공통 규칙

| 항목 | 규칙 |
|---|---|
| 주소 | `http://<서버 PC>:8080/api/...` |
| 형식 | JSON, UTF-8, 필드 이름은 camelCase |
| 시각 | 달력 시각은 ISO-8601, 한국 시간(`+09:00`). 실행 안의 시각 `t`는 생산일 06:00부터 흐른 초 |
| 시간 길이 | 초 단위, 이름 끝에 `Sec` |
| 목록 | 쪽을 나누지 않고 전부 준다 |
| 인증 | 없음(시연용). 쓰기 요청의 `X-User` 헤더(URL 인코딩한 이름)로 누가 했는지 남긴다 |
| 납기 기준 | 계획 줄의 `dueAt`, 없으면 `dueDate` 22:00. 이보다 늦게 끝나는 차가 **납기 지연**(`lateCount`)이다 |
| 22시 이후 | 생산일 22:00보다 늦게 끝나는 차 수. 계산 KPI에서는 `vehicles − completedWithin16h`, 배포 뒤 응답에서는 `overLimitCount` |

### 1.1 id 규칙

| 대상 | 예 |
|---|---|
| 계획 줄 | `SO-26122201` |
| 차량 | `SO-26122201-01` = 계획 번호 + 2자리 순번 |
| 계산 | `CALC-` + UUID |
| 배포 | `DP-20261223-001` |
| 실행 | `R-20261222-046` |

셀 id는 Unreal과 계산기가 `TRIM-02`, 웹 응답이 `TR-02`, 화면 표시가 `TR2`다.

### 1.2 오류 응답

```json
{ "code": "SCHEDULE_RULES_NOT_FOUND", "message": "저장된 스케줄 조건이 없어요", "details": {} }
```

| HTTP | code (예) | 언제 |
|---|---|---|
| 400 | `BAD_REQUEST` | 필수 값 없음, 형식 오류 |
| 404 | `*_NOT_FOUND` | id나 날짜에 맞는 것이 없음 |
| 409 | `INVALID_STATE` | 지금 상태에서 안 되는 요청 |
| 409 | `BUSY` | 운영 중이라 할 수 없음 |
| 409 | `OUTDATED` | 계산 뒤에 계획이나 기준정보가 바뀜 |
| 409 | `APPROVAL_REQUIRED` | 납기에 늦는 안이라 승인이 필요함 |

## 2. 전체 흐름

```
[가상 ERP] → 매일 00:00 하루 생산계획 받기 (§4)
          → 조건 적용: 안 5개 계산 (§5)
          → 미리보기: 고른 안을 Unreal에서 돌려 보기 (docs/19)
          → 05:50까지 배포, 없으면 자동 배포 (docs/19)
          → 운영 시작 → Unreal 실적 → 대시보드·통계 (docs/19)
```

서버 상태 확인은 `GET /api/health` → `{ "status": "UP", "database": "UP", "service": "cello-mes-backend" }`.

## 3. 기준정보

| 요청 | 설명 |
|---|---|
| `PUT /api/master` | 화면의 저장. 바뀐 항목(`newModel`, `stdTimes`, `cellTypes`, `operation`)만 한 번에 보낸다. 전부 저장되거나 하나도 저장되지 않는다 |
| `GET /api/master/models`, `GET /api/master/models/{model}` | 차종 |
| `POST /api/master/models`, `PUT /api/master/models/{model}` | 차종 추가, 수정 |
| `GET /api/master/options` | 옵션 코드 목록 `["ADAS", "SEAT", "SUNROOF"]` |
| `GET` · `PUT /api/master/std-times` | 표준 작업시간 |
| `GET` · `PUT /api/master/cell-types` | 셀 종류와 셋업 시간 |
| `GET` · `PUT /api/master/operation` | AGV, 근무 시간, 선택 마감, 기본 목적 |
| `GET /api/master/version` | `{ "masterVersion", "savedAt", "savedBy" }` |

- 저장할 때마다 `masterVersion`이 1 오르고, 응답은 `{ masterVersion, savedAt, affected: { calculations, deployments } }`다.
- 항목별 `POST`·`PUT`에 `?dryRun=true`를 붙이면 저장하지 않고 `{ affected, before, after }`만 돌려준다.
- 저장하면 그 전 계산은 `outdated: true`가 된다. 이미 배포한 안과 실행은 만들 때의 값을 그대로 쓴다.

차종:

```json
{ "model": "A", "name": "중형 SUV", "powertrain": "HEV", "processFlow": ["TR", "CM", "FX", "FN", "IN"], "options": ["ADAS", "SUNROOF", "SEAT"] }
```

표준 작업시간. 차 1대의 시간은 `base` + 붙은 옵션의 `optionAdd` 합이다. `model`이 `null`이면 모든 차종에 적용한다.

```json
{
  "base": [{ "model": "A", "cellType": "CM", "sec": 1680 }],
  "optionAdd": [{ "option": "ADAS", "cellType": "FX", "model": null, "sec": 600 }]
}
```

셀 종류. 셋업은 앞차와 차종이 다를 때만 생기고, 셀을 처음 쓸 때는 0이다.

```json
{ "cellType": "CM", "name": "샤시 메리지", "count": 2, "column": 2, "defaultBuffer": 3, "setup": { "samePowertrainSec": 300, "diffPowertrainSec": 600 } }
```

운영 설정. 화면에서는 `agvSpeedMps`, `selectDeadline`, `defaultObjective`만 고친다.

```json
{
  "agvCount": 12, "agvSpeedMps": 0.4,
  "shifts": [{ "start": "06:00", "end": "14:00" }, { "start": "14:00", "end": "22:00" }],
  "workTimeVariationPct": 0, "seed": 42, "bufferSize": 3,
  "selectDeadline": "05:50", "defaultObjective": "MAKESPAN",
  "scoreWeights": { "balanceBeta": 1.0, "setupWeight": 1000 }
}
```

## 4. 가상 ERP·생산계획

| 요청 | 설명 |
|---|---|
| `GET /api/erp/production-plans?date=` | 가상 ERP가 가진 그날 계획(JSON 파일) |
| `POST /api/production-plans/import` | `{ "planDate": "2026-12-22" }`. ERP에서 받아 저장한다. 매일 00:00에 자동으로 하고, 화면의 "다시 받기"도 이것이다 |
| `GET /api/production-plans/{planDate}` | 그날 계획 줄 목록, 합계, 예상 |
| `GET /api/production-plans/{planDate}/lines/{lineId}` | 계획 줄 1개. 차량별 상태 포함 |

계획 조회 응답:

```json
{
  "planDate": "2026-12-22", "revision": 4, "receivedAt": "2026-12-22T14:30:59+09:00",
  "items": [{
    "lineId": "SO-26122201", "planDate": "2026-12-22", "model": "H", "options": ["ADAS"], "qty": 2,
    "dueDate": "2026-12-23", "dueAt": "2026-12-23T14:00:00+09:00",
    "status": "PLANNED", "progress": { "completed": 0, "total": 2 },
    "vehicles": ["SO-26122201-01", "SO-26122201-02"], "needsReplan": false,
    "planCompleteAt": "09:11", "forecastCompleteAt": "09:11"
  }],
  "total": { "lines": 24, "vehicles": 60, "completed": 0 },
  "forecast": null
}
```

- `status`: `PLANNED` 계획됨 / `IN_PRODUCTION` 생산 중 / `DONE` 완료 / `STOPPED` 중지.
- `forecast`와 줄마다의 `planCompleteAt`, `forecastCompleteAt`은 배포한 안이 있을 때만 있다. 뜻은 docs/19 §1.
- `dueAt`의 날짜는 한국 시간으로 `dueDate`와 같아야 한다. 다르면 그 줄은 `errors`에 들어가고 저장되지 않는다. 새벽 납기도 된다.
- 다시 받으면 `revision`이 오르고 그 전 계산은 `outdated: true`가 된다.

받기 응답:

```json
{ "planDate": "2026-12-22", "lines": 24, "vehicles": 60, "revision": 1, "errors": [{ "lineId": "SO-26122299", "reason": "알 수 없는 차종 X" }] }
```

## 5. 스케줄 계산

| 요청 | 설명 |
|---|---|
| `POST /api/production-plans/{planDate}/calculations` | 안을 계산해 바로 돌려준다. 다섯 안이면 몇 초 걸린다 |
| `GET /api/calculations/{calcId}` | 지난 계산 |
| `GET /api/calculations/latest?planDate=` | 그날 마지막 계산 |

요청. 빈 객체 `{}`면 다섯 안을 기본값으로 계산한다.

```json
{
  "strategies": [{ "strategyId": "MAKESPAN", "ruleSetVersion": "0.5.0-draft", "params": {} }],
  "requiredOrderIds": ["SO-26122215"]
}
```

| `strategyId` | 화면 |
|---|---|
| `FIFO` | FIFO 기준안 |
| `MAKESPAN` | 생산성 최대 |
| `SLACK` | 납기 여유 최대 |
| `SETUP` | 공정 전환 최소 |
| `BALANCE` | 자원 부하 균형 |

- `ruleSetVersion`과 `params`에 쓸 수 있는 값은 docs/11 §3, 규칙은 docs/09가 기준이다.
- `requiredOrderIds`는 꼭 지킬 주문이고 계획의 `lineId`를 쓴다.
- 화면의 한도(21:30까지 완료 등)는 보내지 않는다. 웹이 표시할 때만 쓴다.

응답:

```json
{
  "calcId": "CALC-93034b69-…", "planDate": "2026-12-22", "calculatedAt": "2026-12-23T21:32:46+09:00",
  "basis": { "masterVersion": 1, "planRevision": 4, "vehicles": 60 },
  "inputHash": "8df59398…", "outdated": false,
  "rows": [{
    "strategyId": "FIFO", "ruleSetVersion": "0.5.0-draft", "params": {}, "requiredOrderIds": [], "status": "OK",
    "kpi": { "vehicles": 60, "makespanSec": 70147, "lateCount": 11, "completedWithin16h": 47, "minSlackSec": -24017, "setupCount": 85, "setupTotalSec": 34080, "cellUtilSpreadPct": 19.5 },
    "late": [{ "lineId": "SO-26122215", "vehicles": 3, "maxLateSec": 4107 }],
    "required": null, "violations": []
  }]
}
```

- KPI 필드의 뜻은 docs/11 §5. 예시는 일부만 적었다.
- `late`: 납기에 늦는 주문. `required`: 꼭 지킬 주문을 골랐을 때의 결과. `violations`가 있는 안은 배포할 수 없다.
- 계산 결과는 서버 메모리에 있어 서버를 다시 켜면 다시 계산해야 한다. 배포와 실행은 필요한 값을 DB에 복사해 두므로 남는다.

### 5.1 조건 기억하기

| 요청 | 설명 |
|---|---|
| `GET /api/schedule-rules` | 기억한 조건. 없으면 404 |
| `PUT /api/schedule-rules` | 저장하거나 덮어쓴다. 공장 전체가 함께 쓰는 한 건이다 |
| `DELETE /api/schedule-rules` | 기억을 끈다. 204 |

```json
{
  "objectives": ["MAKESPAN", "SLACK", "SETUP", "BALANCE"],
  "limits": { "latestCompleteAt": "21:30", "minSlackMin": 60, "maxSetupCount": 25, "maxCellUtilSpreadPct": 10 },
  "ruleVersion": "0.5.0-draft"
}
```

## 6. 실시간 알림 (STOMP)

주소는 `ws://<서버 PC>:8080/ws`다.

| 구독 | 내용 |
|---|---|
| `/topic/runs/active` | Unreal이 돌릴 실행이 바뀜 `{ runId, kind, status }`. 받은 뒤 `GET /api/runs/active`로 다시 읽는다 |
| `/topic/operations/current` | 운영 상태가 바뀜 |
| `/topic/runs/{runId}/kpi` | 운영 진행 `{ t, completed, status }` |
| `/topic/previews/{previewId}` | 미리보기 진행 `{ live }` |
| `/topic/production-plans/{planDate}` | 그날 계획을 새로 받음 |
| `/topic/alerts` | 자동 배포, ERP 수신 같은 새 알림 |
