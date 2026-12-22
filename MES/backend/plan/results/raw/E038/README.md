# 실행 요청 전달 구조 계측 (2026-12-22)
**모의 Unreal(Node) 측정이다. 실제 Unreal, 화면, 영상은 없다.** 레벨 다시 열기 1.9초는 인기 님 로그 값을 흉내 낸 대기다.
- 서버: main e61da46(PR 57까지)에 이벤트·대기 응답 시제품을 더한 사본. 저장소에는 올리지 않았다. 조회 방식(poll_*)은 main의 `GET /runs/active`를 그대로 부른다.
- 환경: 클라우드 컨테이너 4코어 15GB, PostgreSQL 16, Java 21, 모두 같은 기계(네트워크 지연 거의 0). 공통 60대(2026-12-22), v0.5.
- `latency.mjs`: 같은 요청을 여섯 방식이 함께 관찰. 원시 `lat1~4.csv`(서버 4대 × 50회 = 200회). 값은 ▶에 해당하는 POST 시작부터 감지까지(ms), POST 처리 시간 포함. 재계산 `python3 stats.py lat*.csv`
- `load.mjs`: 요청이 없을 때 방식별 25초씩 2회, `load.csv`(60초로 환산).
- `faults.mjs`: 장애·중복·연속 요청. `f_*.json`, `l_*.json`(ms는 레벨 1.9초를 뺀 값).
  - `f_poll2·f_stomp·f_longpoll`의 `종료된 실행 무시`, `서버 재시작 뒤 새 요청` 실패 2건씩은 **시험 코드 잘못**이다(없는 중지 주소를 부름, 서버 재시작으로 사라진 계산 결과를 다시 계산하지 않음). 고친 뒤 다시 잰 결과가 `l_*.json`이다. `f_poll0.5.json`은 고친 코드로 전부 돌렸다.
  - `순차 전환`의 ms는 로드 직후 조회와 시점이 맞물려 짧게 나오므로 지연 비교에 쓰지 않는다. 지연은 `lat*.csv`를 쓴다.
- 레벨 재로딩 단축, MAKESPAN 병목 계획 중복 제거와 섞지 않은 통신 구간만의 값이다.
## 실제 Unreal 측정 때 서버 접속 기록 켜기(코드 변경 없음, 동작 확인함)
`--server.tomcat.basedir=<폴더> --server.tomcat.accesslog.enabled=true "--server.tomcat.accesslog.pattern=%{yyyy-MM-dd'T'HH:mm:ss.SSS}t %m %U %s %D" --server.tomcat.accesslog.buffered=false`
기록 시각은 응답이 끝난 때이고 마지막 값은 처리 시간(마이크로초)이다. 요청 시각 = `POST /api/previews` 시각 - 처리 시간. 감지 시각 = 그 POST가 끝난 뒤 첫 `GET /api/runs/active` 시각.
