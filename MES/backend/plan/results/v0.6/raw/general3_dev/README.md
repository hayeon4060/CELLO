# general-3 개발 데이터 FIFO vs v0.6 후보 (12/23)
- 데이터: chore/dataset-quality e89de888ff8d6b0e2851f81125c829820d0f23b7 MES/backend/plan/testdata_general (development 32, stress 12). 파일 수정 없음.
- 조건: AGV 12, 버퍼 3, map_hong_factoryrun, 40cm/s(공통 기준). 실행: EvalV06(freeze.md). 측정: 클라우드 컨테이너 Intel Xeon 2.3GHz 4 vCPU, OpenJDK 21.0.13, 순차 실행, 다른 무거운 작업 없음.
- eval.jsonl: 시나리오별 FIFO·v0.5·v0.6 KPI와 계산시간(첫 회 + 5회). eval_try1_timing_included_validator.jsonl: 첫 실행(KPI 같음, 시간에 제약 검사가 들어가 판정용 아님).
- lb.jsonl: 판정 하한(judge_lb.py). verify.jsonl: FIFO·v0.6 사건의 독립 검사기 결과(오류 0/88). events.tgz: FIFO·V05·V06 사건 파일.
- stress 12개는 개발 평균과 따로 본다. g02·g27은 납기 성능 주장에 쓰지 않는다(데이터셋 스레드).
