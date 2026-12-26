# 19. 배포·운영·실적·대시보드 API

작성: 이하연 (2026-12-22). 3-4 API 명세서(Confluence 7012405, 재설계본)와 docs/11 전략 계약에 맞춰, 그동안 비어 있던 배포~통계 API를 정했다.
코드: `MES/backend/src/main/java/com/varion/cello/mes/run/`, 테이블: `db/migration/V3__runs_and_deployments.sql`(뒤에 V4, V6, V7로 칸 추가). 기준정보·생산계획·계산 API는 docs/05에 있다.

## 0. 흐름

```
계산(POST /production-plans/{d}/calculations) → 배포(POST /production-plans/{d}/deployments)
 → 운영 시작(POST /operations) → Unreal이 GET /runs/active 로 받아 실행
 → Unreal 실적(POST /runs/{runId}/start · actuals · complete) → 대시보드·통계
```

- 백엔드는 **전략 ID·규칙 버전·파라미터·필수 주문**만 넘긴다. 투입 순서·시각은 Unreal이 정한다(docs/11).
- 계산 결과는 아직 메모리에 있다. 그래서 배포·실행을 만들 때 그 전략의 **예상 KPI·예상 사건·차량 목록**을 DB로 복사해 둔다. 서버를 재시작해도 배포·실행·실적·통계는 남는다(계산은 다시 해야 함).
- 시각 `t`는 06:00(D1)부터 흐른 초. 화면 시각 `HH:mm`은 자정을 넘으면 `24:10`처럼 이어서 센다.
- 셀 id: Unreal·계산기는 `TRIM-02`, 화면 응답은 `TR-02`로 바꿔 준다.
- 오류 모양은 공통: `{ "code", "message", "details" }`. 409 `INVALID_STATE` / `BUSY` / `OUTDATED`, 400 `BAD_REQUEST`, 404 `*_NOT_FOUND`.

## 1. 웹 → 백엔드

| 요청 | 본문 / 쿼리 | 응답 | 오류 |
|---|---|---|---|
| `POST /api/production-plans/{d}/deployments` | `{calcId, strategyId, ruleSetVersion?, params?, requiredOrderIds?, approved?}` · 헤더 `X-User`(URL 인코딩) | `{deploymentId, calcId, strategyId, label, ruleSetVersion, params, requiredOrderIds, planDate, deployedAt, deployedBy, method, approvedLateCount}` | 409 INVALID_STATE(운영 중·규칙 위반 전략), 409 APPROVAL_REQUIRED(납기에 늦는 차가 있는데 `approved: true`가 없음), 409 OUTDATED, 400(계산에 없는 전략·버전 다름) |
| `GET /api/deployments?planDate=` | | 배포 목록(오래된 순, 마지막이 현재) | |
| `POST /api/previews` | `{calcId, strategyId, …}` | `{previewId, runId, status:"READY", live:{t, estLastCompleteAt, projectedLastCompleteAt, agvWaitSec}}` | 409 BUSY(운영 중) |
| `POST /api/operations` | `{deploymentId}` | `{operationId, runId, deploymentId, status:"READY"}` | 409 INVALID_STATE(최신 배포 아님), 409 BUSY(이미 운영 중) |
| `GET /api/operations/current` | | `{state, reason, operation, unrealSilentSec}` — Unreal의 마지막 요청 뒤 지난 초, 한 번도 없으면 `null` | |
| `GET /api/operations/{id}/stop-preview` | | `{notCompleted, lines}` | |
| `POST /api/operations/{id}/stop` | | `{status:"STOPPED", notCompleted}` | 409 INVALID_STATE |
| `GET /api/dashboard/summary` | | `{pipeline:{planDate, deployment}, operationState, operation, today}` | |
| `GET /api/dashboard/alerts?limit=20` | | `[{id, kind, at, text}]` 최근 것이 위 | |
| `GET /api/runs/{runId}/plan-vs-actual?limit=` | | `[{vehicleId, model, planCompleteT, actualCompleteT, diffSec, causes:[{kind, cellId?, sec}], unexplainedSec}]` 늦은 순 | |
| `GET /api/stats/runs?from=&to=&type=` | | 실행 목록. `type` = `operation`(기본, 운영) / `preview`(안별 시뮬레이션) | |
| `GET /api/stats/estimate-accuracy?from=&to=` | | `[{runId, planDate, status, completeDiffMin, lateCountDiff, vehicleCompleteDiffAvgMin}]` | |
| `GET /api/stats/cell-util?from=&to=&runId=` | | `{cells:[{cellId, planUtil, actualUtil}]}` | |
| `GET /api/stats/lead-time?from=&to=&runId=` | | `[{model, count, planMin, actualMin}]` | |

`stats/cell-util`과 `stats/lead-time`은 `runId`를 주면 그 실행, 없으면 기간 안의 가장 최근 운영을 본다(하루에 운영이 여러 번일 수 있다).

`GET /api/production-plans/{date}`의 `forecast`: 배포가 없으면 null, 있으면 `{source, planLastCompleteAt, planOverLimitCount, lastCompleteAt, overLimitCount}`. `source` = `OPERATION`(이 배포의 운영 실적) / `PREVIEW`(같은 안을 끝까지 돌린 미리보기 기록) / `CALCULATION`(계산값) / `STOPPED`(운영 중지, 뒤 두 값은 null). 줄마다 `planCompleteAt`, `forecastCompleteAt`이 같은 기준으로 붙는다. 운영이 중지되면 만들던 줄의 `status`는 `STOPPED`로 나온다. 줄 상세(`/lines/{lineId}`)의 `vehicles`는 `[{vehicleId, state}]`이고 `state` = `DONE/IN_PROGRESS/STOPPED/WAITING`.

예외 승인: 납기에 늦는 차가 있는 안은 `approved: true`를 보내야 배포된다. 승인한 사람과 시각은 `deployedBy`·`deployedAt`, 그때 예상한 지연 대수는 `approvedLateCount`에 남는다(승인이 필요 없었으면 null). 22:00만 넘고 납기는 지키는 안은 승인 대상이 아니다.

자동 배포: 기준정보의 `selectDeadline`(기본 05:50)까지 그날 배포가 없으면 `defaultObjective` 안을 `method: "AUTO"`로 배포한다. 그날 마지막 계산을 쓰고, 없거나 오래됐으면 다시 계산한다. 납기에 늦는 안은 배포하지 않고 `approvalRequired` 알림을, 다른 이유로 못 하면 `autoDeployFailed` 알림을 남긴다. 마감 뒤 10분 안에 서버가 켜져 있어야 한다. 끄려면 `CELLO_AUTO_DEPLOY_CRON=-`.

`stats/runs`의 `kpi`: `{expected, executed}`. 둘 다 docs/11 §5의 KPI이고 `executed`는 완료한 실행에만 있다. `requiredOrderIds`, `approvedLateCount`도 함께 준다.

계산 응답 `rows[].late`: 납기에 늦는 주문 `[{lineId, vehicles, maxLateSec}]`. `rows[].required`는 필수 주문을 골랐을 때만 있다(docs/11 §5).

`operationState.state` / `reason`: `READY·RUNNING·PAUSED`(운영 중) / `IDLE` + `READY`(배포됨, 시작 전)·`NO_DEPLOYED_PLAN`·`LAST_STOPPED`·`LAST_COMPLETED` / `START_FAILED` + `LAST_FAILED`.

`operation`(대시보드): `operationId, runId, status, t, startAt, speed, agvActive, agvCount, lastReportAt, progress{completed,inProgress,waiting,total}, forecast{lastCompleteAt, planLastCompleteAt, overLimitCount, overtimeSec}, dueRisk[], cells[{cellId, state(WORKING/BLOCKED/IDLE), queue, util, vehicleId, remainingSec}], cellCounts{working,setup,blocked,idle}, cellUtilAvg, bottleneckCell, agvs[{agvId, vehicleId, from, to, progress}]`. `agvs`는 지금 움직이는 AGV만 준다.

`cellCounts`는 레이아웃의 모든 셀을 한 번씩 세므로 네 값의 합이 전체 셀 수다. 사건이 없는 셀은 `idle`, `vehicle.setup`부터 같은 셀의 `vehicle.cellIn` 전까지는 `setup`이다. 한 셀이 겹치는 경우 `blocked → setup → working → idle` 순으로 센다. 기존 계약을 깨지 않기 위해 셋업 중인 셀도 `cells[].state`에서는 `WORKING`이며, 셋업 여부·수는 `cellCounts`를 기준으로 한다.

`today`(대시보드): 운영 중이 아닐 때, **오늘 배포안을 끝까지 돌린 기록을 실제 시계의 지금 시각까지만** 본 것. 모양과 `cellCounts` 계산 규칙은 `operation`과 같다. 배포안으로 돌린 운영이 먼저고, 없으면 같은 안의 미리보기 중 먼저 끝난 것을 쓴다. 배포안이나 끝난 기록이 없으면 null. 공장의 하루는 06:00에 바뀐다. 이때 알림도 같은 시각까지만 준다. 끝난 기록이라 `forecast`는 예측이 아니라 실제로 끝난 값이다.

- 예상 마지막 완료: 지금까지 k대가 나왔으면 계획의 k번째 완료 시각과의 차이(지연)를 남은 차에 그대로 더한다(간이 추정).
- 알림: 2분 이상 블로킹·AGV 정체, 계획보다 10분 이상 늦음. 뒤이어 00시 ERP 자동 수신 결과(`erpImported`·`erpImportFailed`).
- 원인(plan-vs-actual): 실제에서 **계획보다 더 기다린** 셀 앞 대기(queue)·AGV 정체(agvBlock)·셋업(setup)·블로킹(cellBlock), 1분 미만은 뺀다.

## 2. Unreal → 백엔드 (docs/06 §4~5 그대로)

| 요청 | 용도 |
|---|---|
| `GET /api/runs/active` | 지금 돌릴 실행. 운영이 미리보기보다 우선. 없으면 **204**. 몇 초마다 물어본다. 응답 `{runId, kind(OPERATION/PREVIEW), status, planDate, startAt, strategy:{strategyId, ruleSetVersion, params, requiredOrderIds}, workOrdersUrl, layoutUrl}` |
| `GET /api/runs/{runId}/work-orders` | 주문 풀(차량 목록·표준시간·버퍼·AGV 수) + `strategy`. `releaseSeq`는 계획 줄 순서일 뿐 지시가 아니다 |
| `GET /api/runs/{runId}/layout` | 셀·공정 순서·셋업 규칙 |
| `POST /api/runs/{runId}/start` | 실행 시작 → RUNNING |
| `POST /api/runs/{runId}/actuals` | `{seq, events:[…], speed?, paused?}` → `{result: ACCEPTED/DUPLICATE, missing:[빠진 seq]}`. 같은 seq는 무시. 마지막 차 `vehicle.completed`를 받고 빠진 묶음이 없으면 자동 COMPLETED |
| `POST /api/runs/{runId}/complete` | `{status: completed/aborted/failed, endT, lastSeq}` → 빠진 seq가 있으면 `{result:"GAP", missing}`(닫지 않음) |
| `GET /api/runs/{runId}/actuals` | 저장된 묶음(다시 보기용) |
| `GET /api/runs/{runId}/plan-events` | 계산기의 예상 사건(비교·시험용) |

웹소켓(STOMP `/ws`) 알림: `/topic/runs/active`(Unreal이 돌릴 실행이 바뀜), `/topic/alerts`(새 알림), `/topic/production-plans/{planDate}`(계획을 새로 받음), `/topic/operations/current`, `/topic/runs/{runId}/kpi` `{t, completed, status}`, `/topic/previews/{previewId}` `{live}`. 미리보기의 `live`에도 `cellCounts`가 포함된다.

## 3. 테이블 (V3)

- `deployment`: 배포 한 건. 계산 결과 줄(전략·버전·파라미터·필수 주문·예상 KPI)과 예상 사건·차량 목록 복사본.
- `sim_run`: 실행 한 건(`kind` OPERATION/PREVIEW). 상태 READY→RUNNING(↔PAUSED)→COMPLETED/STOPPED/FAILED, 마지막 t·seq·보고 시각.
- `run_batch`: Unreal 실적 묶음 원본(`run_id, seq` 기본키, 사건 JSON). 집계는 읽을 때 다시 계산한다.
- V4 추가 칸: `deployment`와 `sim_run`에 `calculated_at`(예상 KPI를 계산한 시각), `input_hash`(계산 입력의 지문), `sim_run`에 `executed_kpi_json`(실행 KPI). 실행 KPI는 실행이 끝나거나 중지될 때 예상 KPI와 같은 계산기로 만들고 필드 이름도 같다. 중간에 중지한 실행은 `finished`가 false다. 실적이 없거나, 계산 뒤에 계획·기준정보가 바뀌어 지문이 `input_hash`와 다르면 비워 둔다. V4 전에 만든 행은 비어 있다.
- V6 추가 칸: `deployment`와 `sim_run`에 `workorder_json`, `layout_json`(계산 때의 작업지시와 레이아웃). 나중에 기준정보를 바꿔도 배포한 안과 실행은 달라지지 않는다.
- V7 추가 칸: `deployment`에 `approved_late_count`(승인한 납기 지연 대수).

운영 실적이 들어오면 `production_plan_line.completed/status`도 맞춰 바꾼다(대시보드 생산 현황 탭의 진행 막대).

셀 상태 집계는 `run_batch.events_json`에서 조회 시 계산하므로 별도 칼럼·테이블과 새 Flyway 마이그레이션이 필요 없다.

## 4. 시험 (Unreal 없이)

`node MES/backend/scripts/fake-unreal.mjs http://localhost:8080 60 1.05` — `/runs/active`를 보고, 예상 사건을 1.05배 늦춰 60배속으로 실적을 보낸다. 대시보드·통계 화면 점검과 시연 준비용이다(실제 AGV 정체 등은 없다).

프론트 목업 API는 `cellCounts: {working: 8, setup: 1, blocked: 1, idle: 2}`를 사용한다. 실제 연결에서는 Unreal의 `vehicle.setup`·`vehicle.cellIn`·`vehicle.cellOut`·블로킹 사건으로 같은 필드를 만든다.

## 5. 아직 안 한 것

- 셀 고장과 작업 지연: Unreal은 `cell.down`·`cell.up`·`vehicle.workPaused` 같은 사건을 보내지만(docs/21 §4) 서버는 원본만 저장하고 화면과 KPI에 쓰지 않는다. 고장이 있던 실행은 멈춘 시간도 가동 시간으로 센다.
- 실행 일시정지·배속을 웹에서 바꾸는 API — 지금은 Pixel Streaming 명령(`sim.pause`/`sim.speed`/`sim.fastForward`)으로만.
