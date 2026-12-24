# Unreal 연동 명세서 (Pixel Streaming)

> 상태: 초안 v0.4 (2026-12-14) — "백엔드 탐색 + Unreal 검증" 역할 분담, 공장 4개 동시 비교 반영
> 관련 문서: [01_시스템_구성도](01_시스템_구성도.md), [05_API_명세서](05_API_명세서.md), [04_DB_설계서](04_DB_설계서.md)
>
> ⚠️ 플러그인·함수 이름은 UE 5.8 기준으로 **1차 연결 테스트 때 실제 엔진에서 확인**한다.
> 버전마다 이름이 바뀐 적이 있으므로(Pixel Streaming → Pixel Streaming 2), 이 문서의 이름과 다르면 이 문서를 고친다.

## 1. 범위

| 연결 | 방향 | 수단 | 내용 |
|---|---|---|---|
| A. 영상 | Unreal → 브라우저 | Pixel Streaming (WebRTC) | 3D 가상 공장 화면 |
| B. 데이터 채널 | 브라우저 ↔ Unreal | Pixel Streaming 데이터 채널 | UI 명령, 진행·선택 이벤트 (§6) |
| C. 작업지시 | 백엔드 → Unreal | REST (Unreal이 조회) | 실행할 스케줄 (§4) |
| D. 실적 보고 | Unreal → 백엔드 | REST (Unreal이 전송) | 실행 결과 사건 기록 (§5) |

역할 원칙은 01 문서 §4: **백엔드는 계획(탐색·작업지시·실적 분석), Unreal은 실행(검증).**

## 2. 전체 흐름

```mermaid
sequenceDiagram
    actor U as 사용자
    participant FE as 프론트엔드
    participant BE as 백엔드
    participant UE as Unreal

    U->>FE: 주문 기간 선택, "스케줄 탐색"
    FE->>BE: 스케줄 탐색 요청
    BE->>BE: 후보 수백 개 추정 계산 → 납기 충족 기준으로 슬롯 4개 안 제안
    BE-->>FE: 후보별 예상 완료·납기 지연·가동률
    U->>FE: 비교할 안 최대 4개 선택, "가상 공장에서 비교 실행"
    FE->>BE: 비교 실행 생성 (scheduleId 1~4개, 시드, 옵션)
    BE-->>FE: compareId + 슬롯별 runId (상태=대기)
    FE->>UE: [데이터 채널] compare.start {compareId}
    UE->>BE: GET 비교 실행, GET 레이아웃, GET 작업지시 (슬롯별 runId)
    BE-->>UE: JSON
    UE->>BE: POST 실행 시작 (슬롯별)
    UE-->>FE: [데이터 채널] compare.started {compareId}
    loop 실행 중
        UE->>UE: 공장 4개를 같은 시계로 고정 간격 진행 (실제 작업시간, 셀 앞 대기, AGV 주행·정체, 고장은 2차)
        UE->>BE: POST 실적 묶음 (슬롯별 runId, 주기적)
        BE-->>FE: [WebSocket] 실시간 KPI
        UE-->>FE: [데이터 채널] sim.tick {t} (초당 4회)
    end
    UE->>BE: POST 실행 완료 (슬롯별, 끝나는 대로)
    UE-->>FE: [데이터 채널] run.completed {slot, runId}
    UE-->>FE: [데이터 채널] compare.completed {compareId} (모든 슬롯 끝)
    BE->>BE: KPI 확정, 계획 vs 실적, 안끼리 비교 계산
    FE->>BE: 계획 vs 실적 / 안 비교 조회
```

## 3. 실행 규칙 (Unreal 가상 공장)

### 3.1 시간

| 항목 | 규칙 |
|---|---|
| 시뮬 시각 `t` | 실행 시작부터 흐른 초(실수). 달력 시각은 작업지시의 `startAt` + `t` |
| 진행 단위 | **고정 간격 `stepSec`** (기본 1초). 한 프레임에 배속만큼 여러 스텝을 돌린다 |
| 배속 | 1, 5, 10, 30, 60 + `max`(화면 갱신 최소화, 가능한 한 빠르게) |
| 결정성 | 같은 작업지시 + 같은 `seed` → 배속·FPS와 상관없이 같은 실적 |

### 3.2 공장 4개 (슬롯)

| 항목 | 규칙 |
|---|---|
| 구성 | 한 레벨에 같은 공장 4개. 레이아웃 데이터로 셀·AGV·경로를 **슬롯마다 한 벌씩** 만들고, 슬롯마다 위치를 띄워 둔다(예: 2×2 배치) |
| 슬롯 | `slot` 1~4. 비교 실행에서 비어 있는 슬롯은 빈 공장으로 둔다 |
| 시계 | 4개 공장이 **시계 하나**를 공유. 일시정지·배속도 함께 |
| 시드 | 4개 공장이 같은 `seed`를 쓰되, 난수 흐름은 공장마다 따로 → 공장끼리 서로 영향 없음 |
| id | 셀·AGV·차량 id는 공장 안에서만 유일(`TRIM-02`는 4개 공장에 다 있음). 공장을 가리킬 땐 `slot`을 함께 쓴다 |
| 실적 | 슬롯마다 자기 `runId`로 따로 보고 (§5) |

### 3.3 백엔드 지시를 따르는 것

- 차 **투입 순서와 투입 시각**(`releaseAt`, 없으면 앞 차 투입 직후)
- 차–AGV 짝은 주지 않는다. AGV는 **대수만** 받고, 투입 지점의 빈 AGV에 먼저 돌아온 순서로 싣는다(§3.4). 실린 AGV로 출고까지 간다.
- **셀 선택 규칙 우선순위**(`cellRules`): §3.4의 규칙을 이 순서로 적용한다.
- AGV 대수, 버퍼 크기(셀당 0~3): 작업지시에 담긴 값을 그대로 쓴다.
- 공정 순서는 차종 기준정보(`processFlow`)를 따른다. 필요 없는 공정은 건너뛴다.

백엔드는 차마다 셀을 미리 정하지 않고, 셀별 작업 순서도 주지 않는다.

### 3.4 Unreal이 정하는 것

| 항목 | 1차 규칙 |
|---|---|
| **셀 선택** | 차가 앞 공정을 마칠 때, 다음 공정의 같은 종류 셀 중 `cellRules` 순서로 고름 (아래 표). 고장·정지 셀 제외 |
| 셀 앞 작업 순서 | **먼저 도착한 차부터** |
| 셀 작업시간 | 차종·셀 종류 표준시간 × 편차(시드 기반, 범위는 작업지시 `variation`). **편차는 Unreal에서만** 넣는다(백엔드는 평균값) |
| 셋업 시간 | 셀이 직전과 다른 차종을 받으면 셀 종류별 셋업 시간(기준정보)을 **작업 시작 바로 직전**에 붙임. 셀을 **처음 쓸 때는 0** |
| 고장 (**2차**) | 셀별 MTBF·MTTR(기준정보)로 시드 기반 발생. 끄는 옵션 있음. 1차 구현에서는 제외 |
| AGV 주행 경로 | 경로 그래프(노드·간선) 최단 경로, 가감속·회전 → 실제 이동시간 |
| 교차로 정체 | 간선·노드 점유로 충돌 회피. 앞 AGV가 점유 중이면 대기 → 정체 시간으로 기록 |
| 셀 앞 대기 | 셀 입구 버퍼(셀당 0~3, 백엔드 지정)에서 AGV에 실린 채 대기. 셀 선택(셀이 정해진) 순간 그 셀의 버퍼 자리를 예약하고, 이동 중인 차도 자리를 차지한 것으로 센다 |
| 블로킹 | 고른 셀이 작업 중이고 버퍼도 꽉 찼으면 차는 AGV에 실린 채 **지금 셀에 남아 그 셀을 막는다**. 버퍼 0이면 다음 셀이 빌 때까지 지금 셀이 막힘. 막힌 시간은 실적에 기록 |
| AGV 싣기 | 투입 시각에 투입 지점의 빈 AGV 중 **먼저 돌아온 AGV**에 싣고, 출고까지 그 AGV로 감 |
| 투입 조건 | 투입 시각이 됐어도 **빈 AGV**와 **첫 공정 셀의 자리**(비어 있는 셀 또는 버퍼 여유, `cellRules`로 고름)가 **둘 다** 있어야 투입. 아니면 기다림(투입 대기) |
| 동시 사건 순서 | 같은 시각의 사건은 작업 완료 → 막혀 있던 차 빠져나감(블로킹 해제) → 셀 도착 → 작업 시작(셋업 포함) → 새 차 투입 순서. 같은 종류끼리는 `releaseSeq`가 빠른 차부터 |
| AGV 복귀 | 출고 후 빈 AGV가 투입 지점으로 이동 (주행·정체 규칙 동일) |

셀 선택 규칙 (`cellRules`, 기본 순서):

| 코드 | 규칙 | 비교 값 |
|---|---|---|
| `noSetup` | 셋업 없는 셀 | 그 셀이 직전에 작업한 차종 = 이 차 차종이거나, 아직 한 번도 안 쓴 셀이면 우선 |
| `shortestWait` | 대기 짧은 셀 | 현재 작업 남은 시간 + 셀 앞 대기 차들의 (표준시간 + 셋업 시간) + 이 차가 받을 셋업 시간. **셋업 포함** |
| `nearest` | 가까운 셀 | 현재 위치에서 경로 그래프 거리 |

앞 규칙으로 같으면 다음 규칙, 그래도 같으면 셀 id 순. 선택은 차가 앞 셀을 나서는 순간(첫 공정은 투입 순간) 한 번 하고, 이동 중에는 바꾸지 않는다(1차 규칙).

> 위 규칙(셋업 포함 대기, 블로킹, 첫 사용 셋업 0, 투입 조건, 동시 사건 순서)은 백엔드 추정식도 **똑같이** 따른다 (01 문서 §4.1 시뮬레이션 공통 규칙).

## 4. 작업지시 (백엔드 → Unreal)

먼저 비교 실행 정보를 받는다: `GET /api/compares/{compareId}` (상세는 05 문서)

```json
{
  "compareId": "C-20261214-001",
  "seed": 42,
  "slots": [
    { "slot": 1, "runId": "R-20261214-001", "label": "기준안" },
    { "slot": 2, "runId": "R-20261214-002", "label": "완료 최단안" },
    { "slot": 3, "runId": "R-20261214-003", "label": "여유 최대안" },
    { "slot": 4, "runId": "R-20261214-004", "label": "셀·AGV 부하 균형안" }
  ]
}
```

그다음 슬롯마다 작업지시를 받는다: `GET /api/runs/{runId}/work-orders`

```json
{
  "runId": "R-20261214-001",
  "scheduleId": "S-20261214-OPT",
  "startAt": "2026-12-15T08:00:00+09:00",
  "seed": 42,
  "stepSec": 1,
  "vehicles": [
    {
      "vehicleId": "V-0007",
      "orderId": "O-1203",
      "model": "M03",
      "dueAt": "2026-12-15T17:00:00+09:00",
      "releaseSeq": 7,
      "releaseAt": 1800,
      "plan": { "completeT": 25200 }
    }
  ],
  "cellRules": ["noSetup", "shortestWait", "nearest"],
  "agvCount": 12,
  "bufferSize": { "TRIM": 2, "MRG": 1, "FLEX": 1, "FINAL": 2, "INSP": 1 },
  "variation": { "workTimePct": 10, "breakdown": false }
}
```

- 셀 id·셀 종류·차종 코드는 04 DB 설계서 기준. 위 값은 예시(`TRIM` 트림, `MRG` 샤시 메리지, `FLEX` 유연, `FINAL` 파이널, `INSP` 검차).
- `bufferSize`는 셀 종류별 입구 버퍼(셀 1개당 대기 가능 대수, **0~3**). 최적화로 바꿔 보는 값이다.
- `variation.breakdown`은 2차 기능. 1차에는 항상 `false`. 일치 검증(§10)에서는 `workTimePct`도 0으로 둔다.
- 차마다 AGV 번호는 주지 않는다(`agvCount`만).
- 차종별 공정 순서(`processFlow`), **차종 × 옵션 × 셀** 표준 작업시간, 셀 종류별 셋업 시간은 기준정보로, 레이아웃과 함께 받는다.
- `plan.completeT`는 백엔드 추정 완료 시각. Unreal은 쓰지 않고, 디버깅·화면 표시용.
- 레이아웃(셀 위치·종류, AGV 목록·속도, 경로 그래프, MTBF·MTTR, 차종별 공정 순서·표준시간, 셀 종류별 셋업 시간)은 `GET /api/runs/{runId}/layout`으로 따로 받는다. 비교 실행의 4개 안은 같은 레이아웃을 쓴다.
- 작업지시의 `seed`는 비교 실행의 `seed`와 같다.

## 5. 실적 보고 (Unreal → 백엔드)

### 5.1 요청

| 용도 | 요청(안) | 시점 |
|---|---|---|
| 실행 시작 | `POST /api/runs/{runId}/start` | 작업지시 로드 후 첫 스텝 전 |
| 실적 묶음 | `POST /api/runs/{runId}/actuals` | 실제 시간 1초마다 또는 사건 200개마다 (먼저 오는 쪽) |
| 실행 완료 | `POST /api/runs/{runId}/complete` | 모든 차 완료 또는 중단 |

실적 묶음 형식:

```json
{
  "seq": 15,
  "events": [
    { "t": 1800.0, "kind": "vehicle.released", "vehicleId": "V-0007", "agvId": "AGV-03" },
    { "t": 9120.0, "kind": "vehicle.cellIn",   "vehicleId": "V-0007", "cellId": "TRIM-02" },
    { "t": 11760.0, "kind": "vehicle.cellOut", "vehicleId": "V-0007", "cellId": "TRIM-02" },
    { "t": 11760.0, "kind": "vehicle.cellSelected", "vehicleId": "V-0007", "cellId": "MRG-01", "rule": "shortestWait" },
    { "t": 11760.0, "kind": "agv.depart", "agvId": "AGV-03", "vehicleId": "V-0007", "from": "TRIM-02", "to": "MRG-01" },
    { "t": 11790.0, "kind": "agv.blockStart", "agvId": "AGV-03", "nodeId": "N-14" },
    { "t": 11815.0, "kind": "agv.blockEnd", "agvId": "AGV-03", "nodeId": "N-14" },
    { "t": 11850.0, "kind": "agv.arrive", "agvId": "AGV-03", "vehicleId": "V-0007", "cellId": "MRG-01" },
    { "t": 19800.0, "kind": "vehicle.completed", "vehicleId": "V-0007" },
    { "t": 19800.0, "kind": "agv.returnStart", "agvId": "AGV-03" },
    { "t": 19960.0, "kind": "agv.returnEnd", "agvId": "AGV-03" }
  ]
}
```

| kind | 의미 |
|---|---|
| `vehicle.releaseWait` | 투입 시각이 됐지만 빈 AGV나 첫 공정 셀 자리가 없어 기다리는 중 (`reason`: `noAgv` / `noCellSpace`) |
| `vehicle.released` | 차 투입. 실린 AGV 번호(`agvId`)를 함께 기록 |
| `vehicle.cellSelected` | 다음 셀 선택 (`cellId`, 적용된 규칙 `rule`) |
| `vehicle.queueIn` | 셀 앞 대기 시작 |
| `vehicle.setup` | 셋업 시작 (`cellId`, `fromModel`, `toModel`, `durationSec`) |
| `vehicle.cellIn` / `vehicle.cellOut` | 셀 작업 시작 / 끝 |
| `vehicle.blockStart` / `vehicle.blockEnd` | 작업을 마쳤지만 다음 셀·버퍼가 꽉 차서 지금 셀을 막고 있음 / 풀림 (`cellId`) |
| `vehicle.completed` | 마지막 셀(검차) 완료 → 출고 |
| `agv.depart` / `agv.arrive` | 차를 실은 AGV 셀 출발 / 도착 |
| `agv.returnStart` / `agv.returnEnd` | 출고 후 빈 AGV 복귀 시작 / 투입 지점 도착 |
| `agv.blockStart` / `agv.blockEnd` | 정체 시작 / 끝 |
| `cell.down` / `cell.up` | 셀 정지(고장 등) / 복구 (2차) |

- 위 예시는 1차 범위(고장 없음). 2차에서 고장을 켜면 `cell.down` / `cell.up`이 추가된다.
- `seq`는 1부터 증가. 백엔드는 같은 `seq`를 두 번 받으면 무시한다(재전송 안전).
- 전송 실패 시 Unreal은 묶음을 버퍼에 쌓아 두고 재시도한다. 실행은 멈추지 않는다.
- 차가 실제로 간 셀은 `vehicle.cellSelected`와 `vehicle.cellIn`으로 남는다. 백엔드는 이걸로 셀별 처리 순서·부하를 계산한다.
- Unreal은 **원시 사건만** 보낸다. 가동률·리드타임·납기 지연은 백엔드가 계산한다.

완료 요청:

```json
{ "status": "completed", "endT": 86400.0, "lastSeq": 412 }
```

`status`: `completed` / `aborted`(사용자 중단) / `failed`(오류).

### 5.2 다시 보기

끝난 비교 실행은 슬롯마다 `GET /api/runs/{runId}/actuals`로 저장된 사건을 받아 4개 공장을 함께 **재생**한다. 이때는 계산하지 않으므로 구간 이동(`sim.seek`)이 된다.

## 6. 데이터 채널 메시지 (브라우저 ↔ Unreal)

### 6.1 공통 형식

```json
{ "type": "sim.speed", "payload": { "x": 10 }, "reqId": "a1b2" }
```

| 필드 | 필수 | 설명 |
|---|---|---|
| `type` | ✓ | `영역.동작` 형식 |
| `payload` | ✓ | 없으면 `{}` |
| `reqId` | | 붙이면 Unreal이 `ack`/`error`에 같은 값을 돌려준다 |

- 프론트: 플레이어 라이브러리의 UI 입력 전송(`emitUIInteraction`), 응답 리스너(`addResponseEventListener`).
- Unreal: Pixel Streaming 2 입력 컴포넌트의 입력 이벤트(`OnInputEvent`)로 받고, 응답 전송 함수로 보낸다.

### 6.2 웹 → Unreal

| type | payload | 설명 |
|---|---|---|
| `compare.start` | `{ "compareId": "..." }` | 슬롯별 작업지시를 받아 공장 4개 **동시 실행** 시작 |
| `compare.abort` | `{}` | 실행 중단 (남은 슬롯 완료 요청을 `aborted`로 보냄) |
| `replay.load` | `{ "compareId": "..." }` | 끝난 비교 실행 **다시 보기** |
| `sim.pause` / `sim.resume` | `{}` | 일시정지 / 계속 |
| `sim.speed` | `{ "x": 10 }` | 배속. `1` `5` `10` `30` `60` `"max"` |
| `sim.fastForward` | `{ "on": true }` | 빨리 감기 켜기 / 끄기. 화면을 기다리지 않고 계산을 몰아서 돌려 실행을 끝까지 보낸다(순서·시각·KPI는 보통 재생과 같다). 실행이 끝나면 Unreal이 스스로 끈다. 실행이 시작되기 전이나 끝난 뒤에 켜면 다음에 시작하는 실행에 적용된다. 서버에서 실행을 멈추면 꺼진다 |
| `sim.seek` | `{ "t": 3600 }` | 구간 이동. **다시 보기에서만** |
| `camera.preset` | `{ "name": "grid" }` / `{ "name": "overview", "slot": 2 }` | `grid`(4개 공장 한눈에) / 공장별 프리셋. 목록은 레이아웃 확정 후 고정 |
| `camera.focus` | `{ "slot": 2, "targetType": "cell", "id": "TRIM-02" }` | `cell` / `vehicle` / `agv` |
| `camera.sync` | `{ "on": true }` | 한 공장에서 본 위치를 4개 공장에 똑같이 (같은 셀을 나란히 비교) |
| `highlight.set` | `{ "slot": 2, "targetType": "cell", "ids": ["TRIM-02"], "style": "bottleneck" }` | `slot` 생략 시 4개 공장 모두. `bottleneck` / `selected` / `warning` |
| `highlight.clear` | `{}` | |
| `overlay.toggle` | `{ "kind": "path", "on": true }` | `path`(AGV 경로) / `label` / `heat`(가동률 색) / `block`(정체 지점) |

### 6.3 Unreal → 웹

| type | payload | 시점 |
|---|---|---|
| `ue.ready` | `{ "buildVersion": "0.1.0" }` | 명령 받을 준비 완료 |
| `ack` / `error` | `{ "reqId", "code", "message" }` | 명령 처리 결과 |
| `compare.started` | `{ "compareId" }` | 실행 시작 |
| `run.completed` | `{ "slot", "runId", "status" }` | 슬롯 하나 끝 (`completed`/`aborted`/`failed`) |
| `compare.completed` | `{ "compareId" }` | 모든 슬롯 끝 |
| `sim.tick` | `{ "t", "playing", "speed", "mode": "run" \| "replay", "done": [1, 3] }` | 초당 4회. `done`은 끝난 슬롯 |
| `sim.state` | `{ "fastForward": true }` | 빨리 감기가 바뀔 때와 1초마다. 붙어 있는 모든 화면에 보낸다. 다음 실행에 켜기로 해 둔 동안에도 `true`다 |
| `select` | `{ "slot", "targetType", "id" }` | 3D 화면 클릭 |

KPI는 데이터 채널로 보내지 않는다. 웹은 백엔드(WebSocket)에서 받는다.

### 6.4 오류 코드

| code | 의미 |
|---|---|
| `BAD_MESSAGE` | JSON 파싱 실패, 필수 필드 없음 |
| `UNKNOWN_TYPE` | 정의되지 않은 type |
| `RUN_NOT_FOUND` | 백엔드에 해당 runId 없음 |
| `BACKEND_UNREACHABLE` | 백엔드 호출 실패 |
| `BUSY` | 이미 다른 비교 실행 중 |
| `NOT_ALLOWED` | 실행 중 `sim.seek` 등 현재 모드에서 안 되는 명령 |

## 7. Unreal 쪽 구성

### 7.1 플러그인·모듈

| 항목 | 내용 |
|---|---|
| 플러그인 | Pixel Streaming 2 (`CELLO.uproject`의 `Plugins`) |
| 모듈 의존성 | Pixel Streaming 2 입력 모듈, `HTTP`, `Json`, `JsonUtilities` (`CELLO.Build.cs`) |
| 커밋 | `build: Pixel Streaming 2 플러그인과 HTTP, Json 모듈 추가` |

### 7.2 C++ 클래스 (안)

`UNREAL/Source/CELLO/` 아래 시스템별 폴더, 1클래스 1파일.

| 클래스 | 위치 | 역할 |
|---|---|---|
| `UCELLOWebBridgeComponent` | `Web/` | 데이터 채널 수신 → JSON 파싱 → 명령 분배, 웹으로 이벤트 전송 |
| `UCELLOBackendClient` | `Web/` | 레이아웃·작업지시·실적 조회, 실적 전송(버퍼·재시도) |
| `ACELLOSimDirector` | `Sim/` | 공장 4개 공통 시계(고정 간격, 배속, 일시정지), 실행/다시 보기 모드, 슬롯 배정 |
| `ACELLOFactory` | `Sim/` | 공장 1개(슬롯). 레이아웃으로 셀·AGV·경로 생성, 자기 난수 흐름, 자기 `runId` 실적 보고 |
| `UCELLOActualsRecorder` | `Sim/` | 공장마다 1개. 사건 기록 → 묶음 만들기 |
| `ACELLOCell` | `Cells/` | 셀 1개. 도착순 대기열, 입구 버퍼, 직전 차종(셋업 판정), 작업시간, 고장·복구, 상태 색 |
| `UCELLOCellSelector` | `Cells/` | 공장마다 1개. `cellRules` 순서로 다음 셀 선택 |
| `ACELLOVehicle` | `Vehicles/` | 차량 1대. 차종 메시, 경로(셀 순서) 진행 상태 |
| `ACELLOAgv` | `Logistics/` | AGV 1대. 전담 차를 싣고 경로 따라 이동(가감속·회전), 점유·정체, 출고 후 복귀 |
| `UCELLOAgvRouter` | `Logistics/` | 공장마다 1개. 배차 결정은 하지 않음(이름도 Router): 투입 지점 빈 AGV 줄(먼저 돌아온 순)에서 차를 싣게 하고, 다음 셀까지 최단 경로를 내줌, 노드·간선 점유 관리 |
| `ACELLOCameraDirector` | `Viz/` | 카메라 프리셋(4개 한눈에 / 공장별)·포커스·동기화, 부드러운 전환 |

### 7.3 실행 방식

- 시연은 **패키지 빌드(Development)**. 에디터 PIE는 개발 확인용.
- 실행 인자 예시 (이름은 5.8에서 확인):
  ```
  CELLO.exe -PixelStreamingURL=ws://127.0.0.1:8888 -RenderOffscreen -ResX=1920 -ResY=1080 -ForceRes -CELLOBackendUrl=http://127.0.0.1:8080
  ```
- 백엔드 주소는 실행 인자로 받는다. 저장소에 기계별 주소를 적지 않는다.

## 8. 화질·지연 기준

| 항목 | 목표 |
|---|---|
| 해상도 | 1920×1080 고정 |
| 렌더링 FPS (시연 PC, **공장 4개**) | 30 이상 |
| 최대 배속 (공장 4개 동시) | 하루치 실행이 **10분 이내** (1차 테스트에서 측정해 기록) |
| 지연 (LAN, 클릭→화면 반응) | 체감상 거슬리지 않는 수준, 1차 테스트에서 측정해 기록 |
| 비트레이트 | `-PixelStreamingEncoderCodec=VP8 -PixelStreamingEncoderMaxQuality=70`. 1080p에서 약 3.5 Mbps, 웹 수신 초당 55장 이상(12-23 측정, RTX 4050 노트북, 같은 PC). 품질 제한이 없으면 30 Mbps를 넘어 초당 20장쯤으로 떨어진다. H264는 메모리가 계속 늘어 쓰지 않는다 |

공장 4개라 액터 수가 4배다. 셀·차량·AGV는 단순한 메시와 인스턴싱을 쓰고, `grid` 시점에서는 세부 표시(이름표 등)를 줄인다.

지연을 덜 느끼게 하는 설계: 카메라는 프리셋·포커스 버튼 중심, Unreal 쪽 부드러운 전환, 버튼·패널·차트는 전부 React.

## 9. 동시 접속

- 스트리머(Unreal)는 1개, 비교 실행도 한 번에 1개(`BUSY`). 그 안에서 공장 4개가 동시에 돈다. 여러 브라우저가 붙으면 같은 화면을 본다.
- 조작은 1차에 "시연자 PC 1대만" 운영 규칙으로 처리한다.

## 10. 1차 연결 테스트 (PoC)

| 단계 | 완료 기준 |
|---|---|
| 1 | Pixel Streaming 2 플러그인 켜고, 테스트 레벨을 Epic 기본 플레이어 페이지로 송출 |
| 2 | 테스트 레벨: **공장 4개** × (셀 모형 30개 이상 + 차량 10대 + AGV 5대) (실제 규모와 비슷하게) |
| 3 | React 빈 페이지에 플레이어 내장 |
| 4 | 버튼 → `camera.preset` → Unreal 카메라 이동, 3D 클릭 → `select` → React에 표시 |
| 5 | 가짜 작업지시 JSON 4개로 공장 4개 동시 실행 → 슬롯별 실적 JSON 파일로 기록, 배속을 바꿔도 결과가 같은지, 공장끼리 서로 영향이 없는지 확인 |
| 6 | 같은 LAN의 다른 PC에서 접속해 지연·화질 확인, §8 표에 측정값 기록 |
| 7 | **백엔드–Unreal 일치 검증**: 작은 고정 시나리오를 편차 0·고장 끔으로 실행 → 백엔드 추정과 셀 선택·처리 순서가 같은지, 시간 차이가 정체·주행분뿐인지 확인 (01 문서 §4.6). 이후 양쪽을 고칠 때마다 다시 실행 |

결과가 나쁘면 예비안(Unreal 앱 + WebView) 전환을 검토한다. 테스트 레벨은 `UNREAL/Content/Maps/Dev/<담당자>/`에 만든다(AGENTS.md 레벨 규칙).

## 11. 미정 사항

| 항목 | 비고 |
|---|---|
| 카메라 프리셋 목록, 공장 4개 배치(2×2 / 1×4) | 공장 레이아웃 확정 후 |
| 셀·차량·AGV id 규칙, 차종 코드 | 04 DB 설계서와 맞춤 |
| 셀 종류별 셋업(차종 교체) 시간 | **새 기준정보.** 04 DB 설계서에 추가, 값은 팀이 정함 |
| 셀 선택 규칙 추가 여부 (예: 납기 급한 차 우선) | 1차 실행 결과 보고 결정 |
| 교차로 정체 규칙 상세(우선순위, 교착 방지) | 1차 테스트 후 |
| 최적화 알고리즘·평가 기준 | 별도 문서 |
| 시그널링 서버 버전 | UE 5.8과 맞는 PixelStreamingInfrastructure 브랜치 |
