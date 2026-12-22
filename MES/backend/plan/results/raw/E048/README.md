# E048 병목 중심 탐색 전후 비교

- 문제: 완료시간 최소화, 지연 대수와 총 지연은 v0.5 이하. 개발 데이터만 사용, 오프라인.
- 원본: 브랜치 exp/exact-engine a723f5c의 `MES/backend/plan/results/exact/README.md`, `results/exact/raw/guided/`. 결과 커밋 d8556df.
- `common_60.baseline600.json`: 기존 방식 600초(4 workers). `common_60.D.run2.*`: 고친 guided.py로 다시 실행한 1,200초.
- `d*.D.*`: 고친 guided.py로 개발 주문 4개를 최대 600초 실행. 기존 방식의 값은 `../E041/cp1800_checkpoints.jsonl`의 600초 시점이며 2 workers다. 병목 중심 탐색은 4 workers라 두 방식의 계산 자원이 다르다.
- `*.verify.json`(독립 일정 검사기)과 `*.check.json`(Java CheckPlan)은 이 기록을 만들며 다시 검사한 결과다. 일정 5개 모두 오류와 위반이 0건이다.
- 공통 60대의 증명 실행은 E047에 있다. 하한 강화와 해 개선은 따로 센다.
