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
