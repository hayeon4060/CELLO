# API 명세서

> **2026-12-21 계약 상태:** 이 파일의 v0.8 상세는 재설계 이전 이력이다. [Confluence 3-4. API 명세서](https://ll51994060.atlassian.net/wiki/spaces/CELLO/pages/7012405)의 상단 목표 계약과 CELLO-46/163을 우선한다. 특히 아래의 `releaseSeq`·`releaseAt`은 Unreal 실행 명령으로 구현하지 않는다. 최종 요청·응답 JSON은 아직 확정되지 않았다.

> **2026-12-23 CELLO-27 구현 반영:** 대시보드·미리보기 응답의 `cellCounts {working, setup, blocked, idle}`와 실제 Unreal 실적 집계 계약은 이 문서의 최신 항목이다. DB에는 집계값을 별도로 저장하지 않고 `run_batch` 원본 사건에서 계산한다.

> 상태: 초안 v0.8 (2026-12-17). 화면설계서·목업 v0.8과 같은 흐름을 기준으로 한다.
>
> v0.8 정합: 밤 배치·모든 경우의 수 계산을 없애고 "계산하기" 때 바로 계산(1초 안)한다. 목적별 추천안 4개 + FIFO를 안 비교 표로 보여 준다. 셀 배정 규칙은 백엔드·Unreal 공통 약속(대기 짧은 셀 → 셋업 없는 셀 → 가까운 셀)으로 고정한다. ERP는 납기일이 있는 하루 생산계획을 보낸다. 05:50 선택 마감 후 기본 목적 안을 자동 배포한다. 이 내용은 API 초안 v0.7에 먼저 반영됐으며, v0.8에서 화면설계서와 버전·용어를 맞췄다.
>
> 이전 이력: v0.7 즉시 계산·안 비교 표·고정 셀 규칙·하루 생산계획·배포. v0.6 밤 배치·조건 필터·카드 5개·공장 1개 재생. v0.5 셀 종류 코드, 차 번호, D1 06:00 시작. v0.4 시뮬레이션 공통 규칙 및 역할 범위. v0.3 목업 피드백. v0.2 프론트 설계 확정사항. 이전 초안은 백엔드 담당 작성.
> 관련 문서: [01_시스템_구성도](01_시스템_구성도.md), [03_페이지별_기능_명세서](03_페이지별_기능_명세서.md), [04_DB_설계서](04_DB_설계서.md), [06_Unreal_연동_명세서](06_Unreal_연동_명세서.md)
>
> 용어: 납기 = 계획 줄의 `dueDate`(시각이 있으면 `dueAt`). 22:00(근무 종료)은 모든 차의 목표. 안은 **안 비교 표**의 한 줄(FIFO + 목적별 4개)이다. "1등" 대신 **목적별 추천안**이라고 부른다.
>
> 고장(셀 정지) 기능은 1차 범위에서 뺐다. 관련 필드·값은 넣지 않는다.
>
> 필드 이름·id 규칙은 04 DB 설계서(다른 팀원 작성)가 나오면 그쪽에 맞춰 고친다. 이 문서의 값은 예시다.

## 1. 공통 규칙

| 항목 | 규칙 |
|---|---|
| 주소 | `http://<시연 PC>:8080/api/...` |
| 형식 | JSON, UTF-8, 필드 이름은 camelCase |
| 시각 | 달력 시각은 ISO-8601, 한국 시간(`+09:00`). 실행 안의 시각은 시작부터 흐른 초 `t` (06 문서 §3.1). **기준은 하나**: 생산일 06:00(작업지시의 `startAt`)이 시뮬레이션 0초이고, 응답마다 `startAt`을 함께 줘서 화면이 `startAt + t`로 달력 시각을 그린다. "D1" = `startAt`의 날짜 |
| 시간 길이 | 초 단위 정수, 이름 끝에 `Sec` |
| 목록 | `?page=0&size=50` (기본 50). 응답은 `{ "items": [...], "page": 0, "size": 50, "total": 123 }` |
| 오래 걸리는 작업 | 1차에는 없다(스케줄 계산도 1초 안, 동기 응답). 나중에 생기면 `202 Accepted` + id, 상태 조회나 WebSocket으로 끝을 알린다 |
| 인증 | 1차는 없음 (시연 LAN 전용). 대신 쓰기 요청에 `X-User` 헤더(로그인 이름)를 붙이면 배포·실행 이력에 누가 했는지 남긴다 |
| 납기 기준 | 계획 줄마다 `dueDate`(필수), `dueAt`(선택). 비교 기준 시각 = `dueAt`, 없으면 `dueDate` 22:00. 충족은 **차량마다** `완료 ≤ 기준 시각`. `minSlackSec` = 모든 차의 (기준 시각 − 완료) 중 가장 작은 값(음수면 초과). 이와 별개로 22:00을 넘기는 차 수 = `overLimitCount` |
| 계산 규칙 | 백엔드 추정과 Unreal 실행은 **docs/01 §4.1 "시뮬레이션 공통 규칙"** 을 똑같이 따른다(대기 짧은 셀에 셋업 포함, 블로킹, 첫 사용 셋업 0, 투입 조건 = 빈 AGV + 첫 셀 자리, 동시 사건 순서). 이 API의 숫자는 모두 이 규칙으로 계산한 값이다 |
| 역할 범위 | 우리 시스템은 MES다(스케줄링 포함). 하루 생산계획(대수·차종·납기)은 ERP가 정한다. 생산계획 수신·기준정보, 스케줄 계산·조건·안 선택·배포는 MES(웹+백엔드). Unreal은 작업지시(투입 순서·시각)를 받아 약속한 셀 배정 규칙으로 실행하고 실적을 보내는 것까지 |

### 1.1 id 규칙 (예시)

| 대상 | 예 |
|---|---|
| 계획 줄 | `SO-24121501` |
| 차량 | `SO-24121501-01` = 계획 번호 + `-` + 2자리 순번 (줄 1개 = 차 여러 대) |
| 계산 | `CALC-20261215-003` |
| 안 | `S-20261215-003-MAKESPAN` (계산 id + 목적) |
| 미리보기 | `PV-20261215-001` |
| 실행 | `R-20261215-001` |
| 운영 실행 | `OP-20261215-001` |

### 1.2 오류 응답

```json
{ "code": "SCHEDULE_NOT_FOUND", "message": "스케줄을 찾을 수 없어요", "details": {} }
```

| HTTP | code (예) | 언제 |
|---|---|---|
| 400 | `BAD_REQUEST` | 필수 값 없음, 형식 오류 |
| 404 | `*_NOT_FOUND` | id 없음 |
| 409 | `BUSY` | Unreal이 이미 운영 실행 중 (미리보기는 운영 중에 못 함) |
| 409 | `INVALID_STATE` | 지금 상태에서 안 되는 요청 (예: 끝난 실행에 실적 전송) |
| 500 | `INTERNAL` | 서버 오류 |

## 2. 전체 흐름과 API

```
[기준정보] ─┐
[가상 ERP] → (00시 자동) 하루 생산계획 받기
          → (아침) 조건 설정 → 계산하기(1초 안) → 안 비교 표(FIFO + 목적별 추천 4개)
          → 표에서 고른 안을 Unreal 공장 1개로 실행해 보기(선택)
          → 05:50까지 운영 배포 (안 고르면 기본 목적 안 자동 배포)
          → 운영 실행(Unreal 공장 1개) → 대시보드 → 통계·리포트
```

| 영역 | 주 사용자 | 절 |
|---|---|---|
| 기준정보 | 프론트(기준정보 화면), Unreal(레이아웃) | §3 |
| 가상 ERP·생산계획 | 프론트(대시보드 생산 현황 탭, 스케줄 오늘 계획 창) | §4 |
| 스케줄 계산·조건·안 비교 | 프론트(스케줄 최적화) | §5 |
| 안 실행 미리보기 | 프론트, Unreal | §6 |
| 실행·실적 (Unreal 연동) | Unreal | §7 |
| 운영 배포 | 프론트, 백엔드 스케줄러(자동 배포) | §8 |
| 운영 실행 (시작·중지·완료) | 프론트(대시보드), Unreal | §9 |
| 대시보드 | 프론트 | §10 |
| 통계·리포트 | 프론트 | §11 |
| 실시간 (WebSocket) | 프론트 | §12 |

## 3. 기준정보

### 3.1 차종·옵션

차종 코드 `A`~`H`(8종), 옵션 `ADAS` / `SUNROOF` / `SEAT` — 홍인기님 기준표(컨플루언스 "공장 · 셀 구성")를 따른다. 파워트레인은 HEV = A·D·E·G, EV = B·C·F·H (셋업 계산에 씀). 모든 차종이 5개 공정을 다 거친다. 차종 표시 이름(특히 D)은 미정이라 `name`은 바꿀 수 있게 둔다.

| 요청 | 설명 |
|---|---|
| `GET /api/master/models` | 차종 목록 (공정 경로 포함) |
| `GET /api/master/models/{model}` | 차종 1개 |
| `PUT /api/master/models/{model}` | 차종 수정 |
| `GET /api/master/options` | 옵션 목록 |

```json
{
  "model": "C",
  "name": "C 차종",
  "powertrain": "EV",
  "processFlow": ["TR", "CM", "FX", "FN", "IN"],
  "options": ["SUNROOF", "ADAS", "SEAT"]
}
```

- 화면의 저장: `PUT /api/master`에 바뀐 항목만 한 번에 보낸다(`newModel`, `stdTimes`, `cellTypes`, `operation`). 전부 저장되거나 하나도 저장되지 않고 버전은 한 번만 오른다.
- 새 차종 추가: `POST /api/master/models` (기준정보 화면의 "새 차종 추가"). 차종을 지우는 기능은 1차에 없다.

### 3.2 표준 작업시간 — 차종 × 옵션 × 셀 종류

**옵션에 따라 셀 작업시간이 조금씩 달라진다.** 그래서 표준시간을 "차종 기본 시간 + 옵션별 추가 시간"으로 둔다.

| 요청 | 설명 |
|---|---|
| `GET /api/master/std-times` | 전체 표준시간 표 |
| `PUT /api/master/std-times` | 표 수정 (전체 교체) |

```json
{
  "base": [
    { "model": "C", "cellType": "TR", "sec": 2400 },
    { "model": "C", "cellType": "FX", "sec": 1800 }
  ],
  "optionAdd": [
    { "option": "ADAS", "cellType": "FX", "model": null, "sec": 600 },
    { "option": "ADAS", "cellType": "IN", "model": null, "sec": 240 },
    { "option": "SUNROOF", "cellType": "TR", "model": null, "sec": 360 },
    { "option": "SEAT", "cellType": "FN", "model": null, "sec": 240 }
  ]
}
```

- 현재 기준값(홍인기님 표): ADAS = 유연 +10분·검차 +4분, 선루프 = 트림 +6분, 시트 = 파이널 +4분. 계획 줄 1개에 옵션 조합 1개.

- 차 1대의 셀 종류별 표준시간 = `base(차종, 셀 종류)` + 그 차에 붙은 옵션들의 `optionAdd` 합.
- `optionAdd.model`이 `null`이면 모든 차종에 적용, 값이 있으면 그 차종에만 적용(같은 옵션·셀 종류에 둘 다 있으면 차종 지정이 우선).
- 빼는 시간(음수)도 허용한다.
- **계산은 백엔드 한 곳에서만 한다.** 작업지시에 차마다 계산된 표준시간(`stdSec`)을 담아 보내므로 Unreal은 옵션 규칙을 몰라도 된다(§7.2). 백엔드 추정과 Unreal이 같은 값을 쓰게 하려는 것.
- 표 구조는 04 DB 설계서가 나오면 맞춘다. (예: 옵션 조합별 시간을 따로 두는 방식이면 그 방식으로)

### 3.3 셀·운영 설정

| 요청 | 설명 |
|---|---|
| `GET /api/master/cell-types` | 셀 종류 (셋업 시간, 기본 버퍼) |
| `GET /api/master/cells` | 셀 목록 (종류, 위치) |
| `GET /api/master/operation` | AGV 대수·속도, 근무 시간, 작업시간 편차 %(1차 0, Unreal 검증 후 Unreal에서만 켬. 백엔드 추정은 항상 평균), 시드, 버퍼, 선택 마감, 기본 목적, 점수 가중치 |
| `PUT /api/master/...` | 각각 수정 |
| `GET /api/master/layout` | Unreal용 레이아웃 전체 (셀 위치·종류, AGV, 경로 그래프, 셋업 시간). 06 문서 §4의 `/api/runs/{runId}/layout`과 같은 내용 |

```json
{
  "cellType": "CM",
  "name": "샤시 메리지",
  "defaultBuffer": 3,
  "setup": { "samePowertrainSec": 300, "diffPowertrainSec": 600 }
}
```

- 셋업은 **앞차와 차종이 다를 때만** 생긴다(같은 차종이면 0, 셀을 처음 쓸 때도 0).
- 현재 기준값: 샤시 메리지 = 같은 파워트레인 5분 / HEV↔EV 10분, 유연 = 차종이 바뀌면 6분(`samePowertrainSec` = `diffPowertrainSec` = 360), 트림·파이널·검차 = 0.
- 셋업 시간은 Unreal이 레이아웃(`/layout`)으로 받아 같은 값을 쓴다.

```json
{
  "agvCount": 12,
  "agvSpeedMps": 1.0,
  "shifts": [{ "start": "06:00", "end": "14:00" }, { "start": "14:00", "end": "22:00" }],
  "workTimeVariationPct": 0,
  "seed": 42,
  "bufferSize": 3,
  "selectDeadline": "05:50",
  "defaultObjective": "MAKESPAN",
  "scoreWeights": { "balanceBeta": 1.0, "setupWeight": 1000 }
}
```

- 시뮬레이션은 **D1 06:00 시작**, 2교대 06:00~14:00 / 14:00~22:00. Unreal은 작업지시의 `startAt`을 그대로 쓴다.
- 셀 종류 코드: `TR` 트림, `CM` 샤시 메리지, `FX` 유연, `FN` 파이널, `IN` 검차. `stdSec`·`bufferSize`·`cellType` 키 모두 이 코드.
- 셀 배정 규칙은 설정이 아니라 **백엔드·Unreal 약속**이다: 대기 짧은 셀 → 셋업 없는 셀 → 가까운 셀 (§5.4). `cellRules`·`powertrainDedicated` 필드는 현재 규격에 없다.
- `selectDeadline`: 아침 선택 마감(기본 05:50). `defaultObjective`: 마감까지 안 고르면 자동 배포할 목적(기본 `MAKESPAN`). 기준정보 화면 "AGV·운영·아침 선택"에서 바꾼다.
- 1차 기본값: AGV 12대, 버퍼 셀당 3칸(맵 고정, 사용자 설정 없음), 작업시간 편차 0%. 편차는 백엔드–Unreal 일치를 확인한 뒤 Unreal에서만 켠다.

### 3.4 기준정보 버전

- 기준정보를 저장할 때마다 `masterVersion`이 1 오른다. `GET /api/master/version` → `{ "masterVersion": 8, "savedAt": "...", "savedBy": "하연" }`.
- 저장(`PUT`) 응답에 `affected`를 준다: 이 변경 전에 만든 계산 결과·배포 작업지시 개수. 화면은 저장 전 확인창에 쓴다(`PUT ...?dryRun=true`면 저장 없이 `affected`와 바뀌는 값만 돌려줌).
- 이미 만든 계산 결과·작업지시는 **만들 때의 버전 값**을 계속 쓴다(계산 응답의 `basis`). 기준정보가 바뀌면 그날 계산 결과는 `outdated: true`.

## 4. 가상 ERP·생산계획

> 현재 규격: ERP는 발주(PO)가 아니라 **하루 생산계획**을 보낸다. 발주 묶기는 ERP 일이라 MES에는 없다.

가상 ERP는 백엔드 안의 별도 모듈로 만든다(실제 ERP 대신 생산계획 데이터를 내 주는 역할). 데이터는 팀원이 만들어 주는 더미 데이터를 넣어 둔다.

| 요청 | 설명 |
|---|---|
| `GET /api/erp/production-plans?date=` | (가상 ERP) 그날 생산계획 |
| `POST /api/production-plans/import` | `{ "planDate": "2026-12-15" }` ERP에서 받아 MES에 저장. 매일 00:00 자동, 화면의 "ERP 다시 받기"도 이것 |
| `GET /api/production-plans/{planDate}` | 그날 계획 줄 목록 + 합계 |
| `GET /api/production-plans/{planDate}/lines/{lineId}` | 계획 줄 1개 (차량 목록 포함) |

계획 줄 = **차종 1개 + 옵션 조합 1개 + 수량 + 납기일**. 수량만큼 차가 생기고, 같은 줄의 차는 같은 납기를 쓴다.

```json
{
  "lineId": "SO-24121506",
  "planDate": "2026-12-15",
  "model": "F",
  "options": ["ADAS"],
  "qty": 8,
  "dueDate": "2026-12-16",
  "dueAt": null,
  "status": "IN_PRODUCTION",
  "progress": { "completed": 0, "total": 8 },
  "vehicles": ["SO-24121506-01", "SO-24121506-02"]
}
```

- `dueDate`(필수): 이 줄의 납기일. `dueAt`(선택): ERP가 시각까지 주면 그 시각. **비교 기준 시각** = `dueAt`, 없으면 `dueDate`의 근무 종료(22:00).
- 납기가 생산일보다 뒤인 줄(예: 내일 납기)이 섞이면 "납기 여유 최대"와 "생산성 최대"의 답이 달라진다(§5).
- 22:00(근무 종료)은 납기와 별개로 **모든 차의 목표**다. 넘긴 시간은 `overtimeSec`로 전달하고 화면에는 22:00 대비 `+N분`으로 표시한다.

가져오기 응답:

```json
{ "planDate": "2026-12-15", "lines": 10, "vehicles": 60, "revision": 1, "errors": [{ "lineId": "SO-24121511", "reason": "알 수 없는 차종 X09" }] }
```

계획 줄 상태 `status`:

| 값 | 화면 | 언제 |
|---|---|---|
| `PLANNED` | 계획됨 | 받은 뒤(아직 투입 전) |
| `IN_PRODUCTION` | 생산 중 | 운영 실행에서 그 줄의 첫 차가 투입됨 |
| `DONE` | 완료 | 그 줄의 차가 모두 생산 완료 |

- ERP가 같은 날 계획을 다시 보내면 `revision`이 올라가고, 줄마다 `changes`(이전/현재 값, 수신 시각)를 남긴다. 이미 계산한 결과는 `outdated: true`가 되고, 화면은 "계산하기"를 다시 누르게 한다.
- 운영 중인 줄이 바뀌면 `needsReplan: true` 표시만 한다(1차 자동 재계획 없음).

## 5. 스케줄 계산 · 조건 · 안 비교

> v0.8 현재 규격: 밤 배치로 모든 경우의 수를 계산하지 않는다. **정예림님 흐름도의 배정 로직**으로 목적마다 안 1개를 바로 만든다(60대 기준 1초 안). 화면에서 "계산하기"를 누르면 그때 계산한다.

### 5.1 요청

| 요청 | 설명 |
|---|---|
| `POST /api/production-plans/{planDate}/calculations` | 조건으로 바로 계산 → `200` + 안 비교 결과(아래). 동기 처리 |
| `GET /api/calculations/{calcId}` | 지난 계산 결과 다시 보기 (조건·기준 버전 포함) |
| `GET /api/calculations/latest?planDate=` | 그날 마지막 계산 (화면 처음 열 때) |
| `GET /api/schedules/{scheduleId}` | 안 1개 상세: 차별 투입 순서·시각, 예상 완료, 셀별 예상 가동률 |

계산 요청 (모두 선택 사항, 빼면 기본값):

```json
{
  "objectives": ["MAKESPAN", "SLACK", "SETUP", "BALANCE"],
  "limits": {
    "latestCompleteAt": "21:30",
    "minSlackMin": 60,
    "maxSetupCount": 25,
    "maxCellUtilSpreadPct": 10
  }
}
```

| 목적 | 화면 | 한도 (조건) |
|---|---|---|
| `MAKESPAN` | 생산성 최대 | `latestCompleteAt` 마지막 완료 ≤ |
| `SLACK` | 납기 여유 최대 | `minSlackMin` 가장 빠듯한 차의 여유 ≥ |
| `SETUP` | 공정 전환 최소 | `maxSetupCount` 전환 횟수 ≤ |
| `BALANCE` | 자원 부하 균형 | `maxCellUtilSpreadPct` 셀 가동률 편차 ≤ |

- 체크를 끈 목적은 `objectives`에서 빼고, 그 안은 만들지 않는다.
- FIFO 기준안은 늘 같이 계산한다(비교 기준, 한도 검사 안 함).

### 5.2 응답 (안 비교)

```json
{
  "calcId": "CALC-20261215-003",
  "planDate": "2026-12-15",
  "calculatedAt": "2026-12-15T05:12:40+09:00",
  "elapsedMs": 420,
  "basis": { "masterVersion": 3, "planRevision": 1, "vehicles": 60 },
  "rows": [
    { "key": "FIFO", "label": "FIFO 기준안", "scheduleId": "S-20261215-003-FIFO", "status": "OK",
      "kpi": { "overLimitCount": 7, "overtimeSec": 2400, "lastCompleteAt": "22:40", "minSlackSec": -2400, "setupCount": 38, "setupSec": 13920, "cellUtilSpreadPct": 12.4 } },
    { "key": "MAKESPAN", "label": "생산성 최대", "scheduleId": "S-20261215-003-MAKESPAN", "status": "OK", "isDefault": true,
      "kpi": { "overLimitCount": 0, "overtimeSec": 0, "lastCompleteAt": "20:35", "minSlackSec": 5100, "setupCount": 24, "setupSec": 9600, "cellUtilSpreadPct": 8.1 } },
    { "key": "SLACK", "label": "납기 여유 최대", "scheduleId": "S-20261215-003-SLACK", "status": "OK",
      "kpi": { "overLimitCount": 0, "overtimeSec": 0, "lastCompleteAt": "21:15", "minSlackSec": 8400, "setupCount": 27, "setupSec": 10680, "cellUtilSpreadPct": 6.4 } },
    { "key": "SETUP", "label": "공정 전환 최소", "scheduleId": "S-20261215-003-SETUP", "status": "OK",
      "kpi": { "overLimitCount": 0, "overtimeSec": 0, "lastCompleteAt": "21:10", "minSlackSec": 3000, "setupCount": 14, "setupSec": 5520, "cellUtilSpreadPct": 7.2 } },
    { "key": "BALANCE", "label": "자원 부하 균형", "scheduleId": "S-20261215-003-BALANCE", "status": "LIMIT_FAILED", "failed": ["maxCellUtilSpreadPct"],
      "kpi": { "overLimitCount": 0, "overtimeSec": 0, "lastCompleteAt": "20:55", "minSlackSec": 3900, "setupCount": 22, "setupSec": 8880, "cellUtilSpreadPct": 3.2 } }
  ]
}
```

- `overLimitCount`: 22:00(근무 종료)을 넘기는 차 수. 화면 "넘김".
- `overtimeSec`: 마지막 완료가 22:00을 넘긴 초(넘기지 않으면 0). 화면에는 근무 방식에 대한 판단 없이 `+N분`으로만 표시한다.
- `minSlackSec`: 모든 차의 (비교 기준 시각 − 예상 완료) 중 가장 작은 값, 음수면 납기 초과. 화면 "여유".
- `cellUtilSpreadPct`: 셀 12개 예상 가동률의 최대 − 최소(%p). 화면 "편차".
- `status`: `OK` / `LIMIT_FAILED`(자기 한도를 못 맞춤, `failed`에 어떤 한도인지). 화면은 그 줄을 흐리게 하고 "조건 미달"로 표시하지만 선택은 막지 않는다.
- 두 목적의 안이 같은 투입 순서면 `sameAs: "MAKESPAN"`을 붙인다(억지로 다른 안을 만들지 않는다).
- `GET /api/schedules/{scheduleId}` 상세에는 화면 "선택안" 구역용 값이 있다: `lineOrder`(계획 줄 투입 순서, 예 `["SO-24121502", "SO-24121504", ...]`), `cellUtil`(`{ "TR1": 0.86, ..., "IN2": 0.79 }`), 차별 `releaseAt`·`plannedCompleteAt`.

### 5.3 배정 로직 (정예림님 흐름도)

차 1대씩, "지금 배정할 수 있는 차 × 후보 셀" 중 점수가 가장 좋은 조합을 골라 배정하고 공장 상태를 갱신한다. 미배정 차가 없을 때까지 반복.

1. 후보 거르기: 그 공정을 할 수 없는 셀, 쓸 수 없는 셀은 뺀다.
2. 조합마다 계산 (모두 평균 작업시간, 편차 0):
   - 시작 = max(셀이 비는 시각, 차 도착 시각)
   - 셋업 = 직전 차와 차종(파워트레인)이 다르면 §3.3 셋업 시간, 같으면 0, 셀 첫 사용 0
   - 완료 `f` = 시작 + 셋업 + 작업시간(차종·옵션, §3.2)
   - 후속 대기 `w` = 다음 공정 셀들의 예상 대기
   - 여유 = 비교 기준 시각 − (`f` + 남은 공정 표준시간 합)
3. 여유 < 0 이면 납기 위험 표시, 그 차를 먼저 고른다.
4. 목적별 점수(작을수록 좋음):

| 목적 | 점수 |
|---|---|
| `MAKESPAN` | `f + w` |
| `SLACK` | 여유가 가장 작은 차를 먼저 고르고, 셀은 `f + w` 최소 |
| `SETUP` | `셋업 × 큰 가중치 + f` |
| `BALANCE` | `f + β × (그 셀 누적 작업 − 같은 종류 셀 평균)` |
| `FIFO` | 계획 줄 순서 그대로, 셀은 아래 공통 규칙 |

5. 점수가 같으면: 대기 짧은 셀 → 셋업 없는 셀 → 가까운 셀 → 셀 번호 작은 셀. 같은 입력이면 늘 같은 결과.

- β, 큰 가중치 등은 기준정보 운영 설정에 고정값으로 둔다(1차 β = 1).
- 계산 결과 숫자는 정예림님 계산기(`MES/backend/plan`, Unreal과 일치 확인)로 한 번 더 돌려 확정한다.

### 5.4 셀 배정 규칙 (백엔드·Unreal 약속)

- **작업지시에는 투입 순서·투입 시각만 담는다. 차별 셀 지정이나 규칙은 보내지 않는다.**
- 백엔드 계산과 Unreal 실행은 같은 셀 배정 규칙을 약속으로 쓴다: **대기 짧은 셀 → 셋업 없는 셀 → 가까운 셀** (기준정보·작업지시에 `cellRules` 필드 없음. 문서 약속으로만 둔다).
- Unreal은 차가 도착한 그 순간의 실제 상태로 이 규칙대로 셀을 고른다. 그래서 AGV 겹침 대기 같은 실제 상황에 대응하고, 결과가 계산값과 조금 다를 수 있다(= 계획 vs 실적).
- 규칙을 바꿀 때는 백엔드와 Unreal 구현을 같이 바꾼다(1차는 고정).

### 5.5 선택 마감·자동 배포

- 매일 선택 마감(기본 05:50, §3.3 `selectDeadline`)까지 배포된 안이 없으면 백엔드가 **기본 목적(§3.3 `defaultObjective`, 기본 `MAKESPAN`) 안을 자동 배포**한다(§8, `deployedBy: "AUTO"`).
- 자동 배포는 그날 마지막 계산 결과를 쓴다. 계산이 없거나 `outdated`면 기본 조건으로 먼저 계산한다.
- 자동 배포 사실은 대시보드 알림과 통계(배포 방식)에 남는다.
- 기본 목적 안에 납기에 늦는 차가 있으면 자동 배포하지 않고 `approvalRequired` 알림을 남긴다. 사람이 승인하고 배포한다.

## 6. 안 실행 미리보기 (Unreal 공장 1개)

안 비교 표에서 줄을 누르면 그 안을 Unreal 공장 1개로 실제 실행해 본다.

| 요청 | 설명 |
|---|---|
| `POST /api/previews` | `{ "scheduleId": "..." }` → `previewId` + `runId`. 이미 미리보기 중이면 그것을 멈추고 새로 시작 |
| `GET /api/previews/{previewId}` | 상태(`READY`/`RUNNING`/`PAUSED`/`COMPLETED`/`ABORTED`/`FAILED`) + 아래 `live` |
| `POST /api/previews/{previewId}/abort` | 중지 |

```json
"live": {
  "t": 13320,
  "estLastCompleteAt": "20:35",
  "projectedLastCompleteAt": "20:43",
  "agvWaitSec": 960,
  "inProgress": 12,
  "cellCounts": { "working": 8, "setup": 1, "blocked": 1, "idle": 2 }
}
```

- `estLastCompleteAt`: 계산값(§5). `projectedLastCompleteAt`: 지금까지 실적 속도로 다시 예상한 마지막 완료. `agvWaitSec`: AGV 겹침 대기 누적. 화면 Unreal 위 정보 상자에 쓴다.
- 미리보기는 확인용이다. 배포에 미리보기가 꼭 필요하지는 않다(§8).
- 끊김 처리는 그대로: 영상 끊김 = 계속, 보고 10초 끊김 = `ABORTED`(`REPORT_LOST`), Unreal 오류 = `FAILED`, 30초 안에 시작 안 하면 `FAILED`(`START_TIMEOUT`).

## 7. 실행·실적 (Unreal 연동)

06 문서 §4~5의 요청을 그대로 구현한다. 미리보기(§6)와 운영 실행(§9) 모두 같은 "실행(run)"으로 다룬다.

| 요청 | 호출자 | 설명 |
|---|---|---|
| `GET /api/runs/{runId}` | 프론트 | 실행 상태 |
| `GET /api/runs/{runId}/work-orders` | Unreal | 작업지시 |
| `GET /api/runs/{runId}/layout` | Unreal | 레이아웃·기준정보 |
| `POST /api/runs/{runId}/start` | Unreal | 실행 시작 |
| `POST /api/runs/{runId}/actuals` | Unreal | 실적 묶음 (`seq` 중복 무시) |
| `POST /api/runs/{runId}/complete` | Unreal | 실행 완료 |
| `GET /api/runs/{runId}/actuals?fromSeq=` | Unreal, 프론트 | 저장된 사건 (다시 보기) |
| `GET /api/runs/{runId}/kpi` | 프론트 | 실적 KPI (진행 중이면 그 시점까지) |

### 7.1 실행 상태

`READY` → `RUNNING`(↔ `PAUSED`) → `COMPLETED` / `ABORTED` / `FAILED`

- 실적 묶음에 시계 정보를 함께 보낸다(06 문서에 추가): `{ "seq": 15, "t": 14400, "paused": false, "speed": 10, "events": [...] }`. 일시정지 중에도 2초마다 빈 묶음을 보내 연결이 살아 있음을 알린다.

### 7.2 작업지시 — 06 문서 §4에 더하는 것

차마다 **옵션**과 **셀 종류별 표준시간**을 담는다(§3.2 계산 결과).

```json
{
  "vehicleId": "SO-24121503-01",
  "lineId": "SO-24121503",
  "model": "C",
  "options": ["SEAT"],
  "stdSec": { "TR": 2580, "CM": 1500, "FX": 1800, "FN": 2340, "IN": 900 },
  "dueAt": "2026-12-15T22:00:00+09:00",
  "releaseSeq": 7,
  "releaseAt": 1800,
  "plan": { "completeT": 25200 }
}
```

- Unreal의 셀 작업시간 = `stdSec[셀 종류]` × 편차(시드 기반). 필요 없는 공정은 `stdSec`에 없다.
- `dueAt`은 계획 줄의 비교 기준 시각(§4)을 그대로 넣는다.
- **셀 지정·셀 규칙 필드는 없다.** Unreal은 약속한 규칙(대기 짧은 셀 → 셋업 없는 셀 → 가까운 셀)으로 그 순간 셀을 고른다(§5.4).
- 실행 종류 `mode`: `preview`(미리보기) / `operation`(운영 실행). Unreal 동작은 같고, 둘 다 공장 1개만 쓴다.

## 8. 운영 배포

> 현재 규격: "채택"을 **배포**로 부른다. 안 비교 표에서 고른 안을 "이 안을 운영에 배포"로 확정한다. 미리보기(§6)는 필요 없다.

| 요청 | 설명 |
|---|---|
| `GET /api/schedules/{scheduleId}/deploy-preview` | 배포 확인창용: 안 이름, 차량 수, 22:00 넘김 대수, 22:00 대비 완료 차이(`overtimeSec`), 기준정보 버전, `outdated` |
| `POST /api/schedules/{scheduleId}/deploy` | **운영에 배포** → 작업지시 확정, 계획 줄 상태 유지(`PLANNED`) |
| `GET /api/deployments?planDate=` | 그날 배포 정보(누가·언제·수동/자동) |
| `GET /api/runs/{runId}/plan-vs-actual?sort=diff&limit=20` | 차별 계획 vs 실적, 차이 큰 순 + 원인 |

배포 요청·응답:

```json
{ "note": "생산성 최대로 배포" }
```

```json
{ "deploymentId": "DP-20261215-001", "scheduleId": "S-20261215-003-MAKESPAN", "planDate": "2026-12-15", "deployedAt": "2026-12-15T05:41:00+09:00", "deployedBy": "김관리", "method": "MANUAL" }
```

- `deployedBy`는 헤더 `X-User`. 자동 배포(§5.5)는 `deployedBy: "AUTO"`, `method: "AUTO"`.
- FIFO 기준안도 배포할 수 있다. 22:00 넘김 차가 있으면 확인창에 빨간 경고만 띄우고 막지는 않는다. 납기에 늦는 차가 있으면 승인해야 배포된다(`APPROVAL_REQUIRED`, docs/19 §1).
- 그날 이미 배포한 안이 있고 운영이 시작 전이면 새 배포로 바꿀 수 있다(이전 배포는 `REPLACED`). 운영이 시작됐으면 `409 INVALID_STATE`.
- **배포와 운영 실행은 별개 단계다.** 배포 = 작업지시 확정까지. 운영은 근무 시작(06:00)에 §9로 시작한다.

차별 계획 vs 실적 항목:

```json
{
  "vehicleId": "SO-24121503-01",
  "planCompleteT": 25200,
  "actualCompleteT": 30000,
  "diffSec": 4800,
  "causes": [
    { "kind": "queue", "cellId": "TR-02", "sec": 3000 },
    { "kind": "agvBlock", "sec": 1800 }
  ]
}
```

- 원인은 **실적 사건으로 확인되는 시간만** 넣는다(계획보다 늘어난 셀 앞 대기, AGV 정체 구간 합 등). 근거가 없는 차이는 `unexplainedSec`로 따로 두고 원인으로 단정하지 않는다.

원인 `kind`: `queue`(셀 앞 대기 증가) / `agvBlock`(AGV 정체) / `workTime`(작업시간 편차) / `cellBlock`(블로킹) / `releaseWait`(투입 대기) / `setup`(예상 못 한 셋업).

## 9. 운영 실행

배포한 안을 Unreal **공장 1개**로 실제 운영처럼 돌리고, 대시보드에서 현황을 본다.

| 요청 | 설명 |
|---|---|
| `POST /api/operations` | 운영 실행 만들기 `{ "scheduleId": "..." }` → `operationId` + `runId` |
| `GET /api/operations/current` | 지금 운영 상태. 운영 중이 아니어도 `200`으로 상태를 준다(아래) |
| `POST /api/operations/{operationId}/stop` | **운영 중지**. 실행을 멈추고 `STOPPED`로 끝냄. Unreal에는 데이터 채널로 중지 신호. 응답에 미출고 차 수를 준다 |
| `GET /api/operations/{operationId}/stop-preview` | 중지 확인창용: 미완료 차량 수, 영향받는 계획 줄 |
| `GET /api/operations/{operationId}` | 운영 실행 정보·상태 |
| `GET /api/operations?page=` | 운영 이력 |

```json
{
  "operationId": "OP-20261215-001",
  "scheduleId": "S-20261215-001-112",
  "runId": "R-20261215-010",
  "status": "RUNNING",
  "startAt": "2026-12-15T06:00:00+09:00",
  "seed": 42
}
```

운영 상태 `status`:

| 값 | 뜻 |
|---|---|
| `STARTING` | 만들어짐, Unreal 시작 대기 |
| `START_FAILED` | 30초 안에 Unreal이 시작을 안 알림, 또는 Unreal 오류. 다시 시작할 수 있음 |
| `RUNNING` / `PAUSED` | 운영 중 / 일시정지 |
| `COMPLETED` | **마지막 차 출고가 보고되면 자동으로** 완료. 사용자가 누르는 완료 버튼은 없다 |
| `STOPPED` | 사용자가 중지 (정상 완료와 구분) |
| `FAILED` | 실행 중 Unreal 오류 |

- 응답에 `lastReportAt`을 준다. 끊김 처리는 미리보기와 같다(영상 끊김은 계속, 보고 10초 끊김은 `STOPPED` + `reason: "REPORT_LOST"`, Unreal 오류는 `FAILED`).

`GET /api/operations/current` — 운영 중이 아닐 때:

```json
{ "state": "IDLE", "reason": "NO_DEPLOYED_PLAN", "operation": null }
```

| `state` | `reason` | 대시보드 표시 |
|---|---|---|
| `IDLE` | `NO_DEPLOYED_PLAN` | 배포된 안 없음 → 스케줄 최적화로 안내 |
| `IDLE` | `READY` | 배포된 안 있음, 운영 시작 전 → 시작 버튼 |
| `RUNNING` | — | 운영 중 (`operation`에 위 객체) |
| `STARTING` / `START_FAILED` | — | 시작 중 / 시작 실패 + 다시 시작 버튼 |
| `PAUSED` | — | 일시정지 |
| `IDLE` | `LAST_COMPLETED` / `LAST_STOPPED` | 직전 운영이 끝남 (결과 링크) |

- 배포된 안만 운영 실행할 수 있다. 아니면 `409 INVALID_STATE`.
- 다른 운영 실행이 `STARTING`·`RUNNING`·`PAUSED`이면 새 운영 실행은 `409 BUSY`.
- Unreal은 미리보기와 운영 실행을 동시에 하지 않는다(`409 BUSY`).
- Unreal 쪽 시작 신호는 데이터 채널 `operation.start {operationId}`(06 문서에 추가 필요). Unreal은 `GET /api/operations/{operationId}`로 `runId`를 받아 §7 요청을 그대로 쓴다.

## 10. 대시보드

| 요청 | 설명 |
|---|---|
| `GET /api/dashboard/summary?planDate=` | 화면 한 장에 필요한 값 묶음. `planDate`(선택)를 빼면 오늘 계획, 없으면 가장 최근에 받은 계획의 날짜 |
| `GET /api/dashboard/alerts?limit=20` | 최근 알림, 최근 것부터. `limit` 1~100 (벗어나면 `400`) |

> **구현 상태 (2026-12-22, `feat/mes-dashboard-api`):** 배포·운영·실적·대시보드·통계를 백엔드에 구현했다. 실제 요청·응답 모양은 [docs/19](19_운영_실적_대시보드_API.md)가 기준이며 아래 예시와 다르다(`summary`는 `planDate`를 받지 않고, `planVehicles`·`lastCalc`·`lastResult`·`nearestDue`는 주지 않는다). `limit`이 1~100을 벗어나면 가까운 값으로 맞춘다. 00시 ERP 자동 수신 알림은 서버 메모리에 최근 100개만 두고 `/topic/alerts`로도 보낸다.

```json
{
  "pipeline": {
    "planDate": "2026-12-15",
    "planVehicles": 60,
    "lastCalc": { "calcId": "CALC-20261215-003", "outdated": false },
    "deployment": { "scheduleId": "S-20261215-003-MAKESPAN", "label": "생산성 최대", "method": "MANUAL", "deployedAt": "2026-12-15T05:41:00+09:00" }
  },
  "operationState": { "state": "RUNNING", "reason": null },
  "operation": {
    "operationId": "OP-20261215-001",
    "status": "RUNNING",
    "t": 14400,
    "progress": { "completed": 26, "inProgress": 9, "waiting": 25, "total": 60 },
    "forecast": { "lastCompleteAt": "21:20", "planLastCompleteAt": "20:35", "overLimitCount": 0 },
    "dueRisk": [{ "vehicleId": "SO-24121506-01", "dueAt": "2026-12-15T22:00:00+09:00", "expectedLateSec": 0, "behindPlanSec": 2700 }],
    "cells": [{ "cellId": "TR-01", "state": "WORKING", "queue": 1, "util": 0.82, "vehicleId": "SO-24121505-01", "remainingSec": 0 }],
    "cellCounts": { "working": 8, "setup": 1, "blocked": 1, "idle": 2 },
    "bottleneckCell": "CM-01"
  },
  "lastResult": { "onTimeRate": 1.0, "avgCellUtil": 0.74 },
  "nearestDue": { "lineId": "SO-24121506", "dueAt": "2026-12-15T22:00:00+09:00" }
}
```

- 운영 중이 아니면 `operation`은 `null`이고, `operationState`에 §9의 `state`·`reason`을 준다.
- `cellCounts`: 레이아웃의 모든 셀을 `working` / `setup` / `blocked` / `idle`로 한 번씩 센다. 네 값의 합은 전체 셀 수다. `vehicle.setup`부터 같은 셀의 `vehicle.cellIn` 전까지 `setup`이며, 우선순위는 `blocked → setup → working → idle`이다.
- `cells[].state`: 기존 화면 호환을 위해 `IDLE` / `WORKING` / `BLOCKED`를 유지한다. 셋업 중인 셀도 여기서는 `WORKING`이고 정확한 셋업 수는 `cellCounts.setup`을 사용한다.
- 현재 `cells[].remainingSec`는 `0`이다. 표준시간을 이용한 남은 시간 계산은 아직 구현하지 않았으므로 화면은 값 없음으로 표시한다.
- 알림 종류: `dueRisk`(납기 위험) / `behindPlan`(계획보다 늦음) / `autoDeployed`(05:50 자동 배포) / `cellBlock`(블로킹) / `releaseWait`(투입 대기) / `agvBlock`(긴 정체) / `erpImported`(00시 ERP 자동 수신 성공) / `erpImportFailed`(자동 수신 실패) / `approvalRequired`(자동 배포 안 함, 승인 필요) / `autoDeployFailed`(자동 배포 실패).
- 알림 항목: `{ "id": "AL-1", "kind": "erpImportFailed", "at": "00:00", "text": "...", "lineId": null }` (`at`은 한국 시간 HH:mm, `lineId`는 관련 계획 줄이 있을 때만).
- 납기 위험 판단(1차): 남은 공정의 표준시간 합으로 예상 완료를 다시 계산해 납기를 넘으면 위험.

## 11. 통계·리포트

| 요청 | 설명 |
|---|---|
| `GET /api/stats/runs?from=&to=&type=&status=` | 실행 이력. `type` = `preview`(미리보기) / `operation`(운영 실행), `status`로 완료·중지·실패 구분. 배포 정보(고른 목적, 누가·언제, 수동/자동)도 함께 |
| `GET /api/stats/estimate-accuracy?from=&to=` | 계획(추정)과 실적(Unreal) 차이 추이. 지표를 나눠서 준다: `completeDiffMin`(전체 완료 시각 차이, 분), `lateCountDiff`(지연 대수 차이), `vehicleCompleteDiffAvgMin`(차별 완료 시각 차이 평균, 분). 정상 완료한 실행만 |
| `GET /api/stats/cell-util?from=&to=` | 셀 가동률, 병목이 자주 생긴 셀 |
| `GET /api/stats/lead-time?from=&to=&groupBy=model` | 차종별 리드타임 |
| `GET /api/reports/runs/{runId}.csv` | 리포트 내보내기. 1차는 실행 1개의 차별 계획 vs 실적 CSV만 |

## 12. 실시간 — WebSocket

| 항목 | 내용 |
|---|---|
| 주소 | `ws://<시연 PC>:8080/ws` (STOMP) |
| 구독 | `/topic/runs/{runId}/kpi`(운영 실행·미리보기), `/topic/previews/{previewId}`(§6 `live`), `/topic/operations/current`, `/topic/production-plans/{planDate}`(ERP 재수신·`outdated`), `/topic/alerts` |
| 주기 | KPI는 실적 묶음을 받을 때마다, 최대 초당 2회 |

```json
{ "type": "run.kpi", "runId": "R-20261215-003", "t": 14400, "completed": 18, "lateCount": 0, "bottleneckCell": "CM-01" }
```

## 13. 미정 사항

> 2026-12-18 확정: ERP 생산계획에 납기일(`dueDate`)이 오고 시각(`dueAt`)은 선택. 자원 부하 균형(`BALANCE`)은 유지한다.

| 항목 | 비고 |
|---|---|
| id·필드 이름, 표준시간 표 구조 | **DB 담당에게 요청**(2026-12-18). DB 설계서가 나오면 API 필드 이름을 맞춤 |
| 배정 로직 점수 가중치(β, 셋업 가중치) | 샘플로 돌려 보고 정함. 기존 전체 탐색 결과와 한 번 비교 |
| 데이터 채널 `operation.start` 추가 | 06 문서 수정, 정예림님과 합의 |
| 06 문서의 셀 규칙·작업지시 필드 | `cellRules` 빼고 약속 규칙(대기 → 셋업 → 거리)으로 고침. 정예림님과 합의 |
| 추정 엔진 = 정예림님 `MES/backend/plan` 계산기(Unreal과 일치 확인됨). 백엔드는 그 위에 API·배정 로직 | 합칠 때 패키지 구조 맞춤 |
| 납기 위험 판단 방식 | 1차는 남은 표준시간 합, 필요하면 바꿈 |
| ERP 계획 변경이 생산 중 줄에 들어올 때 처리 | 1차는 표시(`needsReplan`)만. 재계획은 2차 |
| 실적 묶음 시계 정보(`t`, `paused`, `speed`), 일시정지 중 빈 묶음 | 06 문서에 추가, 정예림님과 합의 |
| WebSocket 방식(STOMP vs 순수 WebSocket) | 프론트와 합의 |
| 차종 D 표시 이름 | G70 / 아반떼 중 확인 (홍인기님) |
