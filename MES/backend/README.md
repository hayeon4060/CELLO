# MES 백엔드

CELLO MES API의 Spring Boot 기반이다. Jira CELLO-22와 CELLO-66에 맞춰 Java 21, Gradle, HTTP API, STOMP 연결을 준비한다.

## 실행

JDK 21을 설치하고 JAVA_HOME을 해당 JDK로 지정한다.

```powershell
cd MES/backend
.\gradlew.bat bootRun
```

서버는 8080 포트에서 실행된다. GET http://localhost:8080/api/health는 status: UP을 반환한다. 테스트는 .\gradlew.bat test로 실행한다.

## 연결

- REST API 기본 경로: /api
- STOMP 연결: ws://localhost:8080/ws, 발행 경로 /app, 구독 경로 /topic
- CORS 기본 허용 출처: http://localhost:*, http://127.0.0.1:*
- 다른 프론트 출처가 필요하면 CELLO_ALLOWED_ORIGIN_PATTERNS 환경 변수에 쉼표로 구분해 지정한다. REST와 STOMP에 함께 적용된다.
- 서비스 예외 응답: { "code": "...", "message": "...", "details": {} }

## 계약 상태

현재 Jira의 전략·규칙 버전·주문 풀 기반 계약이 기존 docs/05_API_명세서.md의 확정 투입 순서·시각 계약보다 최신이다. 계산 규칙과 실행 DTO는 CELLO-46, CELLO-163 합의 후 추가한다. 기존 로컬 초안의 estimate.model은 오래된 계약을 전제로 해서 이 브랜치에 포함하지 않았다.

plan/은 별도 순수 Java 코드이며 이 Spring Boot 앱에 연결하지 않았다.

## 현재 구현된 API

- `/api/master/models`, `/models/{model}`, `/options`, `/std-times`, `/cell-types`, `/operation`, `/version`: 기준정보 조회. 차종 추가 및 차종·표준시간·셀 종류·운영 설정 수정 가능. 수정 요청에 `?dryRun=true`를 붙이면 변경 전후와 `affected`를 보고 저장하지 않는다.
- `GET /api/erp/production-plans?date=...`: 해당 날짜의 ERP JSON 파일 조회. 데이터 생성은 별도 담당 영역이다.
- `POST /api/production-plans/import`: `{"planDate":"2026-12-15"}`로 ERP 파일을 검증해 MES에 수신. `GET /api/production-plans/{planDate}`와 `/lines/{lineId}`로 조회한다. 잘못된 줄은 `errors`에 남기고, 재수신하면 `revision`이 증가한다.

ERP 파일 기본 위치는 백엔드 실행 디렉터리의 `erp-sample/production-plan-YYYY-MM-DD.json`이다. `CELLO_ERP_SAMPLE_DIR`로 위치를 바꿀 수 있다. 루트 객체는 `{"planDate":"YYYY-MM-DD","lines":[{"lineId":"SO-...","model":"A","options":["ADAS"],"qty":3,"dueDate":"YYYY-MM-DD","dueAt":null}]}` 형태다. 파일이 없으면 `ERP_PLAN_NOT_FOUND`를 반환한다.

한국 시간 매일 00:00에 당일 ERP 파일을 자동 수신한다. `CELLO_ERP_IMPORT_CRON`으로 시각을 변경할 수 있고, `-`로 설정하면 자동 수신을 끈다. 파일이 없거나 잘못되면 로그에 남기고 서버는 계속 실행한다.

현재 기준정보와 수신한 계획은 **서버 메모리**에 보관된다. 재시작 시 수정·수신 내용은 초기화된다. DB 스키마(04 문서)가 작성 중이어서 영속 저장은 후속 작업이다. 계산·전략 배포·Unreal 실행·실적 KPI는 CELLO-46/163/43 계약과 구현이 필요하며 이 API가 계산 결과를 만들어 내는 것처럼 응답하지 않는다.
