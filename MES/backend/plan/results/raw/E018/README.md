# v0.5 Java–Unreal 코어 정합 원시 기록 (2026-12-22)
- 코드: feat/unreal-rule-v05 193404d, Java는 main 8ab19de.
- 방법: UNREAL/Source/CELLO/Sim과 Tests 소스를 Unreal 엔진 없이 g++로 컴파일(UE 형식은 시험용 대체 헤더). **Unreal 에디터·FactoryRun 실행 결과가 아니다.**
- strategy_v03_v04_109.log: 0.3 51개·0.4 58개, 차이 0건. strategy_v05_38.log: 0.5 38개, 차이 0건. feedback_v05.log: 완료 확인 방식 지연 0 비교 29개, 차이 0건.
- e2e-60/: 60대 공통 주문서, 규칙 0.5.0-draft, 배포별 work-orders(orders)·layout·서버 예상 사건(plan)·코어 사건(events). R-20261222-002~006은 시험용 DB의 실행 번호이며 팀 PC의 번호와 무관하다.
- 109개 로그는 계획 계산의 속도 개선 전에 돌린 것이다. 개선은 0.5 MAKESPAN에서만 쓰는 파일에만 있고, 그 뒤 38개를 다시 돌렸다.
