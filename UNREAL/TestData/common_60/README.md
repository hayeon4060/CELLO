# common_60

팀 공통 60대 주문서(12/22 생산분)를 서버 없이 돌리는 사본. FactoryRun의 연습용 계획 기본값이다.

- 원본은 `MES/backend/src/main/resources/erp-sample/production-plan-2026-12-22.json`이다. 원본을 바꾸면 서버의 `/api/runs/{runId}/work-orders` 응답으로 이 폴더도 다시 만든다.
- 차량 번호, 차종, 옵션, 납기는 서버가 보내는 작업지시와 같다. 납기는 임시 가정이다.
- 조건: 셀 12개, AGV 12대, 0.4 m/s, 버퍼 3칸, `map_hong_factoryrun`.
- `strategy.json`은 공통 기본 규칙(0.5.0-draft, MAKESPAN)이다. 실행 옵션 `-CELLOStrategy=SLACK`으로 전략만 바꿀 수 있다.
