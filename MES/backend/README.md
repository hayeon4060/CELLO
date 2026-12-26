# MES 백엔드

CELLO MES API의 Spring Boot 기반이다. Jira CELLO-22와 CELLO-66에 맞춰 Java 21, Gradle, HTTP API, STOMP 연결을 준비한다.

## PostgreSQL 포함 로컬 실행

JDK 21과 Docker Desktop을 설치하고 `JAVA_HOME`을 JDK 21로 지정한다. 처음 한 번은 다음 명령으로 PostgreSQL을 시작하고 백엔드를 실행한다.

```powershell
cd MES/backend
.\scripts\start-local.ps1
```

스크립트는 `.env.example`을 `.env`로 복사하고 PostgreSQL이 준비될 때까지 기다린 뒤 백엔드를 실행한다. 로컬 외 환경에서는 `.env`의 `CELLO_DB_PASSWORD`를 반드시 바꾸며 `.env`는 Git에 추적되지 않는다.

백엔드가 뜨면 다른 PowerShell에서 연결을 확인한다.

```powershell
cd MES/backend
.\scripts\verify-local.ps1
```

`GET http://localhost:8080/api/health`의 `status` 및 `database`가 모두 `UP`이면 정상이다. 테스트는 PostgreSQL 설치 없이 H2에서 돌아간다.

```powershell
.\gradlew.bat test
```

### 기존 PostgreSQL에 연결

Docker 대신 기존 PostgreSQL을 쓰려면 DB와 사용자를 만든 뒤 다음 환경 변수를 설정하고 `.\gradlew.bat bootRun`을 실행한다.

```powershell
$env:CELLO_DB_URL = 'jdbc:postgresql://localhost:5432/cello'
$env:CELLO_DB_USERNAME = 'cello'
$env:CELLO_DB_PASSWORD = '<password>'
.\gradlew.bat bootRun
```

Flyway가 최초 기동 시 `db/migration` 스키마와 기준정보를 자동 적용한다. 기준정보 변경과 ERP 생산계획 수신 결과는 서버를 재시작해도 유지된다.

제공하는 Docker PostgreSQL의 기본 호스트 포트는 기존 PostgreSQL(5432)과 Windows가 Hyper-V·WSL용으로 잡아 두는 49152 이상 포트를 피해 `15432`다. 그래도 막히면 `netsh int ipv4 show excludedportrange protocol=tcp`로 확인하고 `.env`의 `CELLO_DB_PORT`·`CELLO_DB_URL`을 바꾼다. 기존 DB는 실제 포트에 맞게 `CELLO_DB_URL`을 지정한다.

## 연결

- REST API 기본 경로: /api
- STOMP 연결: ws://localhost:8080/ws, 발행 경로 /app, 구독 경로 /topic
- CORS 기본 허용 출처: http://localhost:*, http://127.0.0.1:*
- 다른 프론트 출처가 필요하면 CELLO_ALLOWED_ORIGIN_PATTERNS 환경 변수에 쉼표로 구분해 지정한다. REST와 STOMP에 함께 적용된다.
- 서비스 예외 응답: { "code": "...", "message": "...", "details": {} }

다른 PC에서 웹이나 Unreal STOMP를 연결할 때는 서버 실행 전에 해당 PC의 웹 출처를 추가한다. 예:

```powershell
$env:CELLO_ALLOWED_ORIGIN_PATTERNS = 'http://localhost,http://localhost:*,http://127.0.0.1,http://127.0.0.1:*,http://192.168.0.10:5173'
```

Unreal STOMP 클라이언트는 `/topic/runs/active`를 구독하고 CONNECT에 `x-cello-client:unreal` 및 `heart-beat:5000,5000`을 넣는다. 알림은 `runId`, `kind`, `status`를 담은 변경 신호이며, 수신 직후 `GET /api/runs/active`로 확정된 실행을 다시 읽는다. 운영 시작·미리보기 시작·중지 및 실행 상태 변경 알림은 DB 커밋 뒤 전송된다. 연결 직후와 알림 누락 시에도 같은 GET을 사용하고, 기존 2초 조회 방식도 계속 동작한다. `/api/operations/current`의 `unrealSilentSec`는 마지막 Unreal STOMP heartbeat 이후의 초이며, 웹 접속이나 HTTP 조회로 갱신되지 않는다. 웹은 10초를 넘거나 값이 없으면 연결되지 않은 것으로 표시한다.

## 계약 상태

API 모양은 [docs/05](../../docs/05_API_명세서.md)(기준정보·생산계획·계산)와 [docs/19](../../docs/19_운영_실적_대시보드_API.md)(배포·운영·실적·통계)가 기준이다. 백엔드는 전략, 규칙 버전, 파라미터, 필수 주문만 넘기고 투입 순서와 시각은 Unreal이 정한다.

`plan/src` 순수 Java 계산기는 Spring 빌드에 포함된다. MES는 `MesBridge`에 주문·공장 자원을 JSON으로 전달한다. 계산 KPI는 Java 예측값이다. Unreal 실행 실적으로 만든 KPI는 실행이 끝난 뒤 따로 저장한다.

## 현재 구현된 API

- `PUT /api/master`: 기준정보 화면의 저장. 바뀐 항목만 한 번에 저장한다.
- `/api/master/models`, `/models/{model}`, `/options`, `/std-times`, `/cell-types`, `/operation`, `/version`: 기준정보 조회. 차종 추가 및 차종·표준시간·셀 종류·운영 설정 수정 가능. 수정 요청에 `?dryRun=true`를 붙이면 변경 전후와 `affected`를 보고 저장하지 않는다.
- `GET /api/erp/production-plans?date=...`: 해당 날짜의 ERP JSON 파일 조회. 데이터 생성은 별도 담당 영역이다.
- `POST /api/production-plans/import`: `{"planDate":"2026-12-15"}`로 ERP 파일을 검증해 MES에 수신. `GET /api/production-plans/{planDate}`와 `/lines/{lineId}`로 조회한다. 잘못된 줄은 `errors`에 남기고, 재수신하면 `revision`이 증가한다.
- `POST /api/production-plans/{planDate}/calculations`: 수신한 계획으로 FIFO와 목적별 4개 전략을 계산한다. 빈 객체 `{}`는 기본 5개 전략이다. `strategies`와 `requiredOrderIds`를 지정할 수 있고, 필수 주문 ID는 계획의 `lineId`다.
- `GET /api/calculations/{calcId}`, `GET /api/calculations/latest?planDate=...`: 계산 결과와 입력 지문(`inputHash`), 기준정보 버전·계획 revision 및 `outdated` 상태를 조회한다.
- `GET /api/schedule-rules`: 공장 공통으로 기억한 계산 조건을 조회한다. 저장 전이나 삭제 후에는 404를 반환한다. `PUT /api/schedule-rules`는 `{objectives, limits, ruleVersion}`을 저장하거나 덮어쓰고, `DELETE /api/schedule-rules`는 기억을 끄며 204를 반환한다. 조건은 PostgreSQL에 저장되어 서버 재시작 후에도 남는다.

`selectDeadline`(기본 05:50)까지 배포가 없으면 서버가 오늘 계획을 `defaultObjective` 안으로 자동 배포한다. 납기에 늦는 차가 있으면 배포하지 않고 대시보드 알림만 남긴다. 확인 주기는 `CELLO_AUTO_DEPLOY_CRON`이고 `-`로 두면 끈다.

ERP 파일 기본 위치는 백엔드 실행 디렉터리의 `erp-sample/production-plan-YYYY-MM-DD.json`이다. `CELLO_ERP_SAMPLE_DIR`로 위치를 바꿀 수 있다. 루트 객체는 `{"planDate":"YYYY-MM-DD","lines":[{"lineId":"SO-...","model":"A","options":["ADAS"],"qty":3,"dueDate":"YYYY-MM-DD","dueAt":null}]}` 형태다. 파일이 없으면 `ERP_PLAN_NOT_FOUND`를 반환한다.

한국 시간 매일 00:00에 당일 ERP 파일을 자동 수신한다. `CELLO_ERP_IMPORT_CRON`으로 시각을 변경할 수 있고, `-`로 설정하면 자동 수신을 끈다. 파일이 없거나 잘못되면 로그에 남기고 서버는 계속 실행한다.

계산 지도 기본 위치는 `../../UNREAL/TestData/map_hong_factoryrun`(`MES/backend`에서 실행할 때)이며 `CELLO_PLAN_MAP_DIR`로 바꿀 수 있다. 지도 CSV가 없으면 계산 요청은 실패한다.

기준정보와 수신한 계획은 PostgreSQL에 영속 저장된다. 계산 결과는 아직 **서버 메모리**에 보관되어 재시작 시 초기화된다. 배포·실행·실적은 PostgreSQL에 남는다.

배포·운영·Unreal 실적·대시보드·통계 API는 [docs/19](../../docs/19_운영_실적_대시보드_API.md)에 있다. Unreal 없이 시험하려면 `node scripts/fake-unreal.mjs http://localhost:8080 300`을 켜 둔다. 00시 ERP 자동 수신 알림은 서버 메모리에만 남아 재시작하면 사라진다.

`GET /api/dashboard/summary`의 현재 운영 `operation`과 오늘 실행 기록 `today`, 그리고 `/topic/previews/{runId}`의 `live`에 `cellCounts: {working, setup, blocked, idle}`이 있다. 네 값의 합은 레이아웃의 전체 셀 수이며, 아직 사건이 없는 셀은 `idle`이다. `vehicle.setup`부터 해당 셀의 `vehicle.cellIn` 전까지는 `setup`으로 센다. 기존 `cells[].state`는 유지한다.

팀 공통 주문서는 `production-plan-2026-12-22.json`(24줄 60대)이다. 웹은 오늘 날짜로 열리므로 이 주문서를 보려면 웹의 `.env.local`에 `VITE_PLAN_DATE=2026-12-22`를 넣는다(docs/20). 샘플 화면용 ERP 계획 `production-plan-2026-12-15.json`(10줄 60대, 프론트 목업과 같은 줄)은 `src/main/resources/erp-sample`에 들어 있어 `CELLO_ERP_SAMPLE_DIR`에 파일이 없을 때 쓰인다. 처음에는 웹의 스케줄 최적화에서 "12/22 계획 ›" → "다시 받기"를 누르거나 `POST /api/production-plans/import {"planDate":"2026-12-22"}`로 한 번 받아 둔다.
