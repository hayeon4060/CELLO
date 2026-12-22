# v0.6 후보 고정 (12/23, 개발 데이터만 보고 고정, holdout 전)

이 문서가 들어 있는 커밋이 v0.6 후보 고정 커밋이다. 커밋 SHA 40자리가 holdout 시드다. 이 커밋 뒤로 후보·파라미터·하한 방법을 바꾸지 않는다.
개발 결과가 목표에 못 미쳐도 후보를 고치지 않고 고정했다(12/23 02:20 지시).

## 후보
- v0.6 후보 = MAKESPAN 전략만 다르다. FIFO·SLACK·SETUP·BALANCE는 v0.5(0.5.0-draft)와 같다.
- 규칙: 같은 입력으로 v0.5 계획(MAKESPAN, 0.5.0-draft)과 끝부분 재배치 계획(MAKESPAN, 0.5.0-draft, 파라미터 bnRefine=1)을 둘 다 계산한다.
  재배치 계획이 위반 0, 전 차량 완료, 지연 대수·총 지연이 v0.5 계획 이하이고 완료시간이 더 짧으면 그것을, 아니면 v0.5 계획을 쓴다.
  (원래 구현 ba67b67 RefineV06과 같은 규칙. 이 커밋의 BottleneckPlan bnRefine=1 경로가 그 구현이다. bnRefine=2는 쓰지 않는다.)
- 규칙 버전 문자열은 따로 만들지 않았다. 서버·Unreal에는 이식하지 않았다(main 병합·이식은 별도 승인).

## 실행 (검증 전용 도구, 규칙 동작 없음)
```
cd MES/backend/plan
javac -encoding UTF-8 -d out src/cello/plan/*.java
java -cp out cello.plan.EvalV06 <시나리오 폴더> <출력 폴더> --agv 12 --buffer 3 --map <map_hong_factoryrun 폴더> --speed 40
```
- 출력 한 줄 JSON: fifo, v05, v06 각각 makespanSec, vehicles, completed, uph, setupCount, setupTotalSec, lateCount, totalTardinessSec, violations, utilSpreadPct, msCold, msWarm5(5회), msWarmMedian5, 그리고 v06_used(v0.5 | bnRefine=1).
- 사건 파일: <출력>/<시나리오>.FIFO.events.json, .V05.events.json, .V06.events.json.
- 회귀 기록용 FIFO(0.4)·MAKESPAN 0.3·0.4·0.5: `java -cp out cello.plan.FinalEvalV05 <출력 폴더> <맵 폴더> <시나리오 폴더>...`
- 다른 전략 계산시간: `java -cp out cello.plan.Bench60 <시나리오> 0.5.0-draft 5 --agv 12 --buffer 3 --map <맵> --speed 40`

## 계산시간 측정 기준 (판정용)
- 같은 JVM에서 첫 1회(msCold)를 따로 적고, 이어서 5회 잰 값의 중앙값(msWarmMedian5)으로 판정한다.
- 범위: FIFO·v0.5 = 계획 계산(PlanSim 생성~끝). v0.6 = 계획 계산 2회 + 둘 중 고르는 데 필요한 KPI 계산 2회. 입력 읽기, 제약 검사, 사건 파일 쓰기는 뺀다.
- 다른 무거운 작업이 없을 때 잰다. 환경(CPU, 코어 수, JDK)과 동시 부하를 함께 적는다.
- 같은 코드·같은 입력도 컨테이너에 따라 약 1.3배 차이가 났다(common_60 v0.6: 12/22 20:31 KST 1.60~1.67초, 12/23 02:35 KST 2.00~2.38초, 둘 다 다른 작업 없음).

## 판정 하한 (문제 M)
```
java -cp out cello.plan.ExportInstance <시나리오 폴더> <입력.json> --agv 12 --buffer 3 --map <맵> --speed 40
python3 opt/v06/judge_lb.py <입력.json>
```
- 하한 = max(bounds.makespan_lb, cell_bound.cell_partition_lb(d, "MRG")). cell_partition_lb가 None이면 makespan_lb만. solver를 쓰지 않아 제한시간·workers가 없다.
- opt/exact/cell_bound.py는 exp/exact-engine 75d874375c3568b1089633a95bc3e61c97ad7823에서 그대로 복사(sha256 283d7c9a004b94276a3db6eca00dd526bf9beaca2d4ba04710321109c240ae94).
- window_bound와 납기 제약(문제 D) 하한은 판정에 쓰지 않는다(시간 제한에 따라 값이 바뀜 / 문제 D 전용).
- 하한이 강해져 줄어든 Gap은 알고리즘 개선으로 적지 않는다.

## 10대 정확해
- `python3 opt/v06/cp_exact.py <입력.json> 600 4` (CP-SAT 전체 모델 M, 제한 600초, 4 workers). status가 OPTIMAL일 때만 최적값으로 쓴다. 아니면 "미입증".

## 독립 검사기
- `python3 opt/exact/verify_schedule.py <입력.json> <사건.json>` → errors가 빈 목록이어야 한다(exp/exact-engine 75d8743에서 그대로 복사, sha256 debad5e01c5e05eb3b29aeda6505f9785fad67a7109b5633de6b0e721d319c3d).
