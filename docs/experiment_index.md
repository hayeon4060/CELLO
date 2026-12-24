# 실험 색인과 개선 전후 비교

`MES/backend/plan/scripts/build_experiment_index.py`가 `results/experiment_master.csv`에서 만든다. 직접 고치지 않는다. 비교 대상은 `results/experiment_comparisons.json`에서 정한다.

- **검증 종류**를 섞어 비교하지 않는다. 정확 모델, Java 예측, 코어 독립 시험, 모의 서버 시험, 실제 Unreal 실행은 서로 다른 근거다.
- **검증 상태:** 검증 완료(정한 범위의 시험을 마침), 부분 검증(일부 환경이나 조건만 확인), 미검증(실제 환경에서 재지 않음), 목표 미달(정한 목표에 이르지 못함).
- 변화율은 (개선 후 - 개선 전) ÷ 개선 전이다. 짝이 있는 비교는 짝마다 구한 변화율의 평균이다.
- 전후 값은 같은 조건에서 비교할 수 있는 것만 짝을 지었다. 나빠진 경우의 수도 함께 적는다.

## 개선 전후 비교

### C01. AGV 통로 정지 수정(PR 55, 홍인기) 전후

- **사례:** P21 / **검증 종류:** 실제 Unreal 실행 / **검증 상태:** 부분 검증
- **개선 전:** 수정 전 (E029, 미기록) / **개선 후:** PR 55 뒤 (E032, 미기록)
- **범위:** 공통 60대, 전략 5개, 각 1회. 개선 전 5회, 개선 후 5회
- **환경:** 개선 전 미기록, 개선 후 미기록
- **한계:** 배속(300배와 1200배)과 서버 연결 조건이 달라 PR 55만의 효과로 볼 수 없음. 균형 전략과 납기 전략도 함께 빨라졌고 완료시간 전략과 FIFO는 같음
- **문서:** `docs/portfolio_p21.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `makespan_sec` 평균 | 66,865 s (60,725~71,357) | 66,240 s (60,725~71,357) | -0.92% | 3 / 0 / 2 |
| `setup_count` 평균 | 49.20 회 (15~84) | 47.60 회 (15~84) | -4.55% | 2 / 0 / 3 |
| `setup_time_sec` 평균 | 19,920 s (5,520~33,720) | 19,332 s (5,520~33,720) | -4.21% | 2 / 0 / 3 |
| `completed_vehicle_count` 평균 | 60 대 | 60 대 | +0.00% | 0 / 0 / 5 |

### C02. 코어 막힘 알림 전후: 도착 알림 하나가 오지 않을 때

- **사례:** P21 / **검증 종류:** 코어 독립 시험 / **검증 상태:** 부분 검증
- **개선 전:** 5초 뒤 도착 처리 (E046, 9ede14a) / **개선 후:** 막힘 알림 (E046, 9ede14a)
- **범위:** 공통 60대, 전략 5개. 개선 전 5회, 개선 후 5회
- **환경:** 개선 전 core-gpp-stub, 개선 후 core-gpp-stub
- **한계:** 코어만 g++로 실행. Unreal 빌드와 실행, 화면 연결은 하지 않음. 도착이 확인되지 않은 1대는 완료로 만들지 않음
- **문서:** `docs/portfolio_p21.md`, `results/raw/E046/README.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `completed_vehicle_count` 평균 | 19.60 대 (19~21) | 59 대 | +201.51% | 5 / 0 / 0 |
| `false_arrival_count` 평균 | 1 건 | 0 건 | -100.00% | 5 / 0 / 0 |
| `core_hold_sec` 평균 | 19,923 s (19,820~19,995) | 5 s | -99.97% | 5 / 0 / 0 |
| `constraint_violation_count` 평균 | 0 건 | 0 건 | 계산 안 함 | 0 / 0 / 5 |

### C03. 코어 막힘 알림 전후: 작업 완료 알림 하나가 오지 않을 때

- **사례:** P21 / **검증 종류:** 코어 독립 시험 / **검증 상태:** 부분 검증
- **개선 전:** 5초 뒤 도착 처리 (E046, 9ede14a) / **개선 후:** 막힘 알림 (E046, 9ede14a)
- **범위:** 공통 60대, 전략 5개. 개선 전 5회, 개선 후 5회
- **환경:** 개선 전 core-gpp-stub, 개선 후 core-gpp-stub
- **한계:** C02와 같음
- **문서:** `docs/portfolio_p21.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `completed_vehicle_count` 평균 | 15.20 대 (15~16) | 56.40 대 (56~58) | +271.17% | 5 / 0 / 0 |

### C04. 코어 막힘 알림 전후: 버퍼 0~2칸에 여러 지연이 겹칠 때

- **사례:** P21 / **검증 종류:** 코어 독립 시험 / **검증 상태:** 부분 검증
- **개선 전:** 5초 뒤 도착 처리 (E046, 9ede14a) / **개선 후:** 막힘 알림 (E046, 9ede14a)
- **범위:** 공통 60대, 전략 5개 × 버퍼 3가지. 개선 전 15회, 개선 후 15회
- **환경:** 개선 전 core-gpp-stub, 개선 후 core-gpp-stub
- **한계:** 완료시간은 15개 중 7개에서 늘어남. 최악은 버퍼 0칸 셋업 전략 83,207초 → 88,270초, 지연 6대 → 7대
- **문서:** `docs/portfolio_p21.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `delay_propagation_max_sec` 최대 | 921 s | 5 s | -99.46% | 15 / 0 / 0 |
| `false_arrival_count` 평균 | 92.53 건 (90~95) | 0 건 | -100.00% | 15 / 0 / 0 |
| `core_hold_sec` 평균 | 22,973 s (20,649~25,487) | 805.20 s (732~882) | -96.48% | 15 / 0 / 0 |
| `makespan_sec` 평균 | 70,302 s (62,544~83,207) | 70,555 s (61,697~88,270) | +0.28% | 8 / 7 / 0 |
| `tardy_vehicle_count` 평균 | 2.73 대 (0~11) | 2.73 대 (0~11) | +0.00% | 1 / 1 / 13 |
| `constraint_violation_count` 평균 | 0 건 | 0 건 | 계산 안 함 | 0 / 0 / 15 |

### C05. 일정 검사기: 시간을 고의로 틀린 일정을 잡는가

- **사례:** P25 / **검증 종류:** 검사기 시험 / **검증 상태:** 검증 완료
- **개선 전:** Java 검사기 (E045, 0a5b7b2) / **개선 후:** 시간 대조 검사기 (E045, 0a5b7b2)
- **범위:** 60대 정확 모델 일정 10개 × 오류 3가지. 개선 전 30회, 개선 후 30회
- **환경:** 개선 전 container-4vcpu-ortools9.15.6755, 개선 후 container-4vcpu-ortools9.15.6755
- **한계:** 이 세 가지 오류에 대한 결과이며 모든 오류 유형의 탐지율이 아님. 기준 시간은 Java가 내보낸 입력에서 읽음
- **문서:** `docs/portfolio_cases.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `checker_error_count` 오류를 보고한 일정 | 0 / 30개 | 30 / 30개 | 계산 안 함 | 짝 비교 아님 |

### C06. 일정 검사기: 바른 일정을 오류로 보지 않는가

- **사례:** P25 / **검증 종류:** 검사기 시험 / **검증 상태:** 검증 완료
- **개선 전:** Java 검사기 (E045, 0a5b7b2) / **개선 후:** 시간 대조 검사기 (E045, 0a5b7b2)
- **범위:** v0.5 일정 135개와 정확 모델 일정 10개. 개선 전 145회, 개선 후 145회
- **환경:** 개선 전 container-4vcpu-ortools9.15.6755, 개선 후 container-4vcpu-ortools9.15.6755
- **한계:** 이전 버전과 다른 주문의 일정은 다시 검사하지 않음
- **문서:** `docs/portfolio_cases.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `checker_error_count` 오류를 보고한 일정 | 0 / 145개 | 0 / 145개 | 계산 안 함 | 짝 비교 아님 |

### C07. 정확 모델이 찾은 해와 v0.5: 개발 주문 4개, 1,800초

- **사례:** P14, P04 / **검증 종류:** 정확 모델의 해(최적 증명 없음) / **검증 상태:** 목표 미달
- **개선 전:** v0.5 규칙 (E020, 3c8c526) / **개선 후:** CP-SAT 1,800초 (E041, f13b502)
- **범위:** 60대 개발 주문 4개. 납기를 v0.5보다 악화시키지 않는 조건. 개선 전 4회, 개선 후 4회
- **환경:** 개선 전 cloud-xeon2.1-4c-jdk, 개선 후 container-4vcpu-ortools9.15.6755
- **Solver 상태(개선 후):** FEASIBLE, 최적 증명 0/4
- **한계:** 4개 모두 전역 최적 증명 실패. 오프라인에서 1,800초 동안 찾은 해이므로 운영 성과가 아님. 계산시간은 측정 환경이 달라 변화율을 내지 않음
- **문서:** `docs/portfolio_core.md`, `results/raw/E041/README.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `makespan_sec` 평균 | 63,817 s (62,967~64,707) | 63,407 s (62,717~64,337) | -0.64% | 4 / 0 / 0 |
| `tardy_vehicle_count` 평균 | 5 대 (0~7) | 4.75 대 (0~7) | -5.00% | 1 / 0 / 3 |
| `total_tardiness_sec` 평균 | 28,562 s (0~78,919) | 28,444 s (0~78,919) | -0.42% | 1 / 0 / 3 |
| `constraint_violation_count` 평균 | 0 건 | 0 건 | 계산 안 함 | 0 / 0 / 4 |
| `runtime_ms` 평균 | 196.74 ms (187.37~204.75) | 1,800,075 ms (1,800,000~1,800,100) | 계산 안 함 | 0 / 4 / 0 |

### C08. 정확 모델이 찾은 해와 v0.5: 공통 60대, 300초

- **사례:** P14, P04 / **검증 종류:** 정확 모델의 해(최적 증명 없음) / **검증 상태:** 부분 검증
- **개선 전:** v0.5 규칙 (E017, 8ab19de) / **개선 후:** CP-SAT 300초(기존 모델) (E042, 0a5b7b2)
- **범위:** 공통 60대 1개. 개선 전 1회, 개선 후 1회
- **환경:** 개선 전 cloud-xeon2.1-4c-jdk, 개선 후 container-4vcpu-ortools9.15.6755-py3.13
- **Solver 상태(개선 후):** FEASIBLE, 최적 증명 0/1
- **한계:** 전역 최적은 증명하지 못함. 주문 하나의 결과
- **문서:** `docs/portfolio_core.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `makespan_sec` 평균 | 60,447 s | 59,417 s | -1.70% | 1 / 0 / 0 |
| `tardy_vehicle_count` 평균 | 0 대 | 0 대 | 계산 안 함 | 0 / 0 / 1 |
| `constraint_violation_count` 평균 | 0 건 | 0 건 | 계산 안 함 | 0 / 0 / 1 |

### C09. 정확 모델 축소 전후: 6~10대 12개, 150초

- **사례:** P04 / **검증 종류:** 정확 모델 최적 증명 / **검증 상태:** 부분 검증
- **개선 전:** 기존 모델 (E043, 0a5b7b2) / **개선 후:** 축소 모델 (E043, 0a5b7b2)
- **범위:** 소형 주문 12개, 완료시간만 최소화. 개선 전 12회, 개선 후 12회
- **환경:** 개선 전 container-4vcpu-ortools9.15.6755-py3.13, 개선 후 container-4vcpu-ortools9.15.6755-py3.13
- **Solver 상태(개선 후):** FEASIBLE, OPTIMAL, 최적 증명 11/12
- **한계:** 60대에서는 최적 증명 0건이고 해가 나아지는 이득도 확인되지 않음. 증명하지 못한 풀이의 시간은 제한시간 150초로 들어감
- **문서:** `docs/portfolio_core.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| 최적을 증명한 수 | 6 / 12개 | 11 / 12개 | +83.33% | 짝 비교 아님 |
| `makespan_sec` 평균 | 13,223 s (10,267~15,487) | 13,223 s (10,267~15,487) | +0.00% | 0 / 0 / 12 |
| `runtime_ms` 평균 | 91,042 ms (1,800~150,000) | 42,167 ms (200~150,000) | -54.31% | 11 / 0 / 1 |

### C10. 실행 요청 감지: 2초 조회와 이벤트 방식

- **사례:** P24 / **검증 종류:** 모의 서버 시험 / **검증 상태:** 미검증
- **개선 전:** 2초 HTTP 조회 (E040, 미기록) / **개선 후:** 저장 확정 뒤 STOMP 이벤트 (E040, 미기록)
- **범위:** 모의 Unreal, 요청 102회씩. 개선 전 108회, 개선 후 112회
- **환경:** 개선 전 container-4vcpu-mock-unreal-2, 개선 후 container-4vcpu-mock-unreal-2
- **한계:** 실제 Unreal과 전체 전환시간은 재지 않음. 0.15초 간격 연속 3건 요청에서는 이벤트 방식이 레벨을 한 번 더 엶
- **문서:** `docs/portfolio_cases.md`, `results/raw/E040`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `request_detect_ms` 평균 | 1,071 ms (34~2,013) | 32.21 ms (22~106) | -96.99% | 짝 비교 아님 |
| `request_detect_ms` p95 | 1,878 ms | 59 ms | -96.86% | 짝 비교 아님 |
| `status_request_per_min` 평균 | 30 회/분 | 0 회/분 | -100.00% | 짝 비교 아님 |
| `db_query_per_min` 평균 | 60 회/분 | 0 회/분 | -100.00% | 짝 비교 아님 |
| `server_cpu_core_pct` 평균 | 0.57 % (0.50~0.63) | 0.28 % (0.27~0.30) | -49.96% | 짝 비교 아님 |
| `burst_reload_count` 평균 | 1 회 | 2 회 | +100.00% | 짝 비교 아님 |

### C11. v0.6 후보와 v0.5의 계산시간과 완료시간: 공통 60대

- **사례:** P14 / **검증 종류:** Java 예측 / **검증 상태:** 부분 검증
- **개선 전:** v0.5 (E039, f13b502) / **개선 후:** v0.6 후보(고정 전) (E039, f13b502)
- **범위:** 공통 60대, 완료시간 전략. 개선 전 10회, 개선 후 3회
- **환경:** 개선 전 Xeon2.3-4c-jdk21.0.13.1-idle, 개선 후 Xeon2.3-4c-jdk21.0.13.1-idle
- **한계:** 후보가 더 느리고 이 주문의 완료시간은 같음. v0.5는 새 JVM 5회와 예열 뒤 5회의 실행별 값, 후보는 JVM 3개의 5회 중앙값이라 계산시간의 변화율은 내지 않음
- **문서:** `docs/portfolio_core.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `runtime_ms` 중앙값 | 1,262 ms (744.10~1,377) | 1,601 ms (1,599~1,667) | 계산 안 함 | 짝 비교 아님 |
| `makespan_sec` 평균 | 60,447 s | 60,447 s | +0.00% | 짝 비교 아님 |

### C12. 병목 중심 탐색으로 확인한 최적값과 v0.5: 공통 60대

- **사례:** P14, P04 / **검증 종류:** 정확 모델의 해 / **검증 상태:** 부분 검증
- **개선 전:** v0.5 규칙 (E017, 8ab19de) / **개선 후:** CP-SAT 병목 중심 탐색 (E047, 19230d1)
- **범위:** 공통 60대 1개, 납기를 v0.5보다 악화시키지 않는 조건. 같은 방법으로 2회 실행. 개선 전 1회, 개선 후 1회
- **환경:** 개선 전 cloud-xeon2.1-4c-jdk, 개선 후 container-4vcpu-ortools9.15.6755-py3.13
- **Solver 상태(개선 후):** FEASIBLE, 최적 증명 1/1(OPTIMAL 0, 하한 일치 1)
- **한계:** 찾은 해와 증명 하한이 59,297초로 같아 이 문제의 전역 최적으로 본다. 해와 하한을 따로 구해 맞춘 것이라 솔버 상태는 FEASIBLE로 남김. 주문 하나의 결과이고, 납기 제약이 없는 문제의 최적값은 아직 모름. 오프라인에서 606초가 걸려 운영 성과가 아님
- **문서:** `docs/portfolio_p14.md`, `results/raw/E047`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `makespan_sec` 평균 | 60,447 s | 59,297 s | -1.90% | 1 / 0 / 0 |
| `tardy_vehicle_count` 평균 | 0 대 | 0 대 | 계산 안 함 | 0 / 0 / 1 |
| `constraint_violation_count` 평균 | 0 건 | 0 건 | 계산 안 함 | 0 / 0 / 1 |

### C13. 정확 모델이 찾은 해와 v0.6 후보: 개발 주문 4개

- **사례:** P14 / **검증 종류:** Java 예측 / **검증 상태:** 부분 검증
- **개선 전:** v0.6 후보(고정 전) (E035, ba67b67) / **개선 후:** CP-SAT 1,800초 (E041, f13b502)
- **범위:** 60대 개발 주문 4개. 납기를 v0.5보다 악화시키지 않는 조건. 개선 전 4회, 개선 후 4회
- **환경:** 개선 전 미기록, 개선 후 container-4vcpu-ortools9.15.6755
- **Solver 상태(개선 후):** FEASIBLE, 최적 증명 0/4
- **한계:** CP-SAT의 해는 최적이 증명되지 않은 최선 해라 최적해와의 격차가 아님. v0.5 근처에서 찾은 해여서 실제 최적값은 더 작을 수 있음
- **문서:** `docs/portfolio_p14.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `makespan_sec` 평균 | 63,744 s (62,967~64,707) | 63,407 s (62,717~64,337) | -0.53% | 4 / 0 / 0 |
| `tardy_vehicle_count` 평균 | 5 대 (0~7) | 4.75 대 (0~7) | -5.00% | 1 / 0 / 3 |
| `total_tardiness_sec` 평균 | 28,488 s (0~78,619) | 28,444 s (0~78,919) | -0.15% | 1 / 1 / 2 |

### C14. 병목 중심 탐색 전후: 공통 60대

- **사례:** P04, P14 / **검증 종류:** 정확 모델의 해와 하한 / **검증 상태:** 부분 검증
- **개선 전:** 기존 방식 600초 (E048, d8556df) / **개선 후:** 병목 중심 탐색 606초 (E047, 19230d1)
- **범위:** 공통 60대 1개, 4 workers, 납기를 v0.5보다 악화시키지 않는 조건. 개선 전 1회, 개선 후 1회
- **환경:** 개선 전 container-4vcpu-ortools9.15.6755-py3.13, 개선 후 container-4vcpu-ortools9.15.6755-py3.13
- **Solver 상태(개선 후):** FEASIBLE, 최적 증명 1/1(OPTIMAL 0, 하한 일치 1)
- **한계:** 처음 버전(19230d1)은 두 번 모두 증명했으나(606초, 1,020초), 고친 버전은 1,200초에 59,309초에서 멈춤(E048). 매번 10분 안에 증명된다고 쓰지 않는다. 주문 1개의 결과
- **문서:** `docs/portfolio_core.md`, `results/raw/E048/README.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `makespan_sec` 평균 | 59,417 s | 59,297 s | -0.20% | 1 / 0 / 0 |
| `objective_lower_bound` 평균 | 59,167 objective | 59,297 objective | +0.22% | 1 / 0 / 0 |

### C15. 병목 중심 탐색 전후: 개발 주문 4개

- **사례:** P04, P14 / **검증 종류:** 정확 모델의 해와 하한 / **검증 상태:** 목표 미달
- **개선 전:** 기존 방식 600초 시점(2 workers) (E048, f13b502) / **개선 후:** 병목 중심 탐색 최대 600초(4 workers) (E048, d8556df)
- **범위:** 60대 개발 주문 4개, 납기를 v0.5보다 악화시키지 않는 조건. 개선 전 4회, 개선 후 4회
- **환경:** 개선 전 container-4vcpu-ortools9.15.6755, 개선 후 container-4vcpu-ortools9.15.6755-py3.13
- **Solver 상태(개선 후):** FEASIBLE, 최적 증명 0/4
- **한계:** 해가 좋아진 주문은 없고 3개는 나빠짐. 하한만 2개에서 오름. 새 방식이 계산 자원을 더 많이 썼는데도 해는 낫지 않음. 원인은 순서 후보를 하한에 가까운 병목 분할에서만 만든 도구 결함이며 아직 고치지 않음
- **문서:** `docs/portfolio_core.md`, `results/raw/E048/README.md`

| 지표 | 개선 전(범위) | 개선 후(범위) | 변화율 | 나아짐 / 나빠짐 / 같음 |
|---|---|---|---|---|
| `makespan_sec` 평균 | 63,482 s (62,717~64,337) | 63,647 s (62,787~64,637) | +0.26% | 0 / 3 / 1 |
| `objective_lower_bound` 평균 | 61,537 objective (61,387~61,807) | 61,627 objective (61,387~61,867) | +0.15% | 2 / 0 / 2 |

## 데이터셋 품질 점검

알고리즘 성능이 아니라 주문서 데이터의 점검이다. 항목별 값은 `results/dataset_quality.csv`, 과정과 한계는 `docs/portfolio_p26.md`에 있다.

| 데이터셋 | 생성본 | 상태 | 항목 | 통과 | 조건부 | 미달 |
|---|---|---|---|---|---|---|
| orders-v1 | 초안 1 | 폐기 | 39 | 38 | 0 | 1 |
| orders-v1 | 최종본 | 동결 | 41 | 40 | 1 | 0 |

## 전체 실험

`브랜치 미기록`은 커밋이 어느 브랜치에서 나왔는지 적어 두지 않은 실험이고, `미기록`은 당시 기록에 없는 항목이다. 지표의 뜻과 단위는 `results/experiment_schema.json`에 있다.

| 실험 | 날짜(KST) | 내용 | 검증 종류 | 버전 | 브랜치·커밋 | 주문·시나리오 | 대수 | 제약조건 | 실행 | 환경 | Solver·최적 증명 | 원시 자료 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| E001 | 2026-12-22 | v0.1 회귀 벡터 재현 | Java 예측 | v0.1 | feat/calc-strategies a232a03 | day100, small, v2_due50 외 2개 | 8~100 | AGV 12, 버퍼 3 | 25 | cloud-xeon2.1-4c-jdk | 해당 없음 | results/raw/v01.jsonl |
| E002 | 2026-12-22 | v0.2 탐색값·기본값 평가 재현 | Java 예측 | v0.2 | feat/calc-strategies 9b6adf8 | day100, u1_group3, u2_verify3 외 12개 | 60~100 | AGV 12, 버퍼 3 | 120 | cloud-xeon2.1-4c-jdk | 해당 없음 | results/raw/v02.jsonl |
| E003 | 2026-12-22 | v0.3 평가 재현 | Java 예측 | v0.3 | feat/calc-strategies 271270f | day100, f1_group3, f2_verify3 외 18개 | 60~100 | AGV 12, 버퍼 3 | 168 | cloud-xeon2.1-4c-jdk | 해당 없음 | results/raw/v03.jsonl |
| E004 | 2026-12-22 | v0.4 평가 재현(PR 43) | Java 예측 | v0.3, v0.4 | exp/calc-strategies-v0.4 cd83b9b | day100, f1_group3, f2_verify3 외 26개 | 60~100 | AGV 12, 버퍼 3 | 261 | cloud-xeon2.1-4c-jdk | 해당 없음 | results/raw/v04.jsonl |
| E005 | 2026-12-22 | v0.4 최종 독립 검증 h1~h8(PR 43) | Java 예측 | v0.3, v0.4 | exp/calc-strategies-v0.4 cd83b9b | h1_group3, h2_verify3, h3_group2_tight 외 5개 | 60~80 | AGV 12, 버퍼 3 | 72 | 미기록 | 해당 없음 | results/v0.4/holdout.md |
| E006 | 2026-12-21 | v0.3 주입 지연 비교(Unreal 코어) | 코어 독립 시험 | v0.3 | feat/unreal-strategies b13e6ca | day100, f1_group3, f3_group2_tight 외 3개 | 60~100 | AGV 12, 버퍼 3 | 240 | 미기록 | 해당 없음 | docs/integration-validation/a4_compare_v0.3.csv |
| E007 | 2026-12-21 | v0.4 주입 지연·규칙 분리 비교(Unreal 코어) | 코어 독립 시험 | v0.4 | feat/unreal-strategies 30325c2 | day100, f1_group3, f3_group2_tight 외 4개 | 60~100 | AGV 12, 버퍼 3 | 275 | 미기록 | 해당 없음 | docs/integration-validation/a4_compare_v0.4.csv |
| E008 | 2026-12-22 | doc_hong60 Java 예측 | Java 예측 | v0.3, v0.4 | exp/calc-strategies-v0.4 cd83b9b | doc_hong60 | 60 | AGV 12, 버퍼 3 | 10 | cloud-xeon2.1-4c-jdk | 해당 없음 | results/raw/hong60.jsonl |
| E009 | 2026-12-21 | FactoryRun 60대 화면 실행 | 실제 Unreal 실행 | v0.4 | 미기록 | doc_hong60 | 60 | AGV 12, 버퍼 3 | 5 | 미기록 | 해당 없음 | https://ll51994060.atlassian.net/wiki/spaces/CELLO/pages/9469953 |
| E010 | 2026-12-22 | 규모별 계산시간 | Java 예측 | v0.4 | exp/calc-strategies-v0.4 cd83b9b | day100, g6_vol80, g8_ev_vol70 외 2개 | 8~100 | AGV 12, 버퍼 3 | 125 | cloud-xeon2.1-4c-jdk | 해당 없음 | results/raw/rt.jsonl |
| E011 | 2026-12-22 | v0.5 MAKESPAN bnPlan 1차(8139acb) | Java 예측, 하한 계산 | v0.4, v0.5 | exp/opt-v0.5 8139acb | day100, f1_group3, f2_verify3 외 18개 | 60~100 | AGV 12, 버퍼 3 | 147 | container-4vcpu-py3.13.18 | 해당 없음 | results/v0.5/raw/eval_search_8139acb.jsonl 외 1개 |
| E012 | 2026-12-22 | v0.5 MAKESPAN bnPlan 2차(1f63f61) | Java 예측, 하한 계산 | v0.4, v0.5 | exp/opt-v0.5 1f63f61 | day100, f1_group3, f2_verify3 외 18개 | 60~100 | AGV 12, 버퍼 3 | 147 | container-4vcpu-py3.13.18 | 해당 없음 | results/v0.5/raw/eval_search_1f63f61.jsonl 외 1개 |
| E013 | 2026-12-22 | CP-SAT 정확 모델 규모별 풀이(6~60대) | 정확 모델 | v0.5 | exp/opt-v0.5 9f7c350 | v2_due50, v2_due50_n10, v2_due50_n12 외 21개 | 6~60 | AGV 12, 버퍼 3 | 48 | container-4vcpu-ortools9.15.6755-py3.13.18-w8 | FEASIBLE 21, OPTIMAL 27. 최적 증명 27/48 | results/v0.5/raw/cp_opt_study_9f7c350.import.jsonl |
| E014 | 2026-12-22 | 소규모(6~30대) 규칙 평가, v0.5 1차(8139acb) | Java 예측, 하한 계산 | v0.4, v0.5 | exp/opt-v0.5 8139acb | v2_due50_n10, v2_due50_n12, v2_due50_n16 외 18개 | 6~30 | AGV 12, 버퍼 3 | 147 | container-4vcpu-py3.13.18 | 해당 없음 | results/v0.5/raw/eval_opt_study_8139acb.jsonl |
| E015 | 2026-12-22 | 소규모(6~30대) 규칙 평가, v0.5 2차(1f63f61) | Java 예측, 하한 계산 | v0.4, v0.5 | exp/opt-v0.5 1f63f61 | v2_due50_n10, v2_due50_n12, v2_due50_n16 외 18개 | 6~30 | AGV 12, 버퍼 3 | 147 | container-4vcpu-py3.13.18 | 해당 없음 | results/v0.5/raw/eval_opt_study_1f63f61.jsonl |
| E016 | 2026-12-22 | v0.5 MAKESPAN 최종 독립 검증 k1~k8 | Java 예측, 하한 계산 | v0.3, v0.4, v0.5 | exp/opt-v0.5 3bfe203 | k1_group3, k2_verify3, k3_group2_tight 외 5개 | 60~80 | AGV 12, 버퍼 3 | 40 | container-4vcpu-final-v05 | 해당 없음 | results/v0.5/final_k1-k8/result.jsonl |
| E017 | 2026-12-22 | 공통 60대 주문서 기준값(v0.3·v0.4·v0.5, 5전략) | Java 예측, 하한 계산 | v0.3, v0.4, v0.5 | main 8ab19de | v2_due50 | 60 | AGV 12, 버퍼 3 | 76 | cloud-xeon2.1-4c-jdk, container-4vcpu-py3.13.18 | 해당 없음 | opt/bounds.py (main 8ab19de) 외 1개 |
| E018 | 2026-12-22 | Java–Unreal 코어 사건 정합(v0.3·v0.4·v0.5) | 코어 독립 시험 | v0.3, v0.4, v0.5 | feat/unreal-rule-v05 193404d | day100, f1_group3, f3_group2_tight 외 15개 | 8~100 | AGV 12, 버퍼 3 | 152 | core-gpp-stub | 해당 없음 | results/raw/E018/e2e-60/BALANCE.events.json 외 6개 |
| E019 | 2026-12-22 | Java–Unreal 코어 사건 정합 재실행(193404d) | 코어 독립 시험 | v0.3, v0.4, v0.5 | feat/unreal-rule-v05 193404d | day100, f1_group3, f3_group2_tight 외 15개 | 8~100 | AGV 12, 버퍼 3 | 147 | core-gpp-stub | 해당 없음 | results/raw/E019/strategy_147_193404d.log |
| E020 | 2026-12-22 | v0.6 새 개발·스트레스 데이터의 기준선(FIFO, v0.4, v0.5 MAKESPAN) | Java 예측, 정확 모델, 하한 계산 | v0.4, v0.5 | main 3c8c526 | d01_base, d02_mix_uniform, d03_mix_skew 외 31개 | 10~300 | AGV 12, 버퍼 3 | 140 | cloud-xeon2.1-4c-jdk, container-4vcpu-ortools9.15.6755-py3.13.18-w8 외 1개 | OPTIMAL 3, UNKNOWN 1. 최적 증명 3/4 | results/raw/E020-1.jsonl |
| E021 | 2026-12-22 | AGV 대수·버퍼 칸 수 민감도(v0.3 규칙) | Java 예측 | v0.3 | chore/experiment-master ebc4fb1 | day100, v2_base8, v2_due50 외 2개 | 60~100 | AGV 10, 버퍼 3, AGV 12, 버퍼 0, AGV 12, 버퍼 1 외 8개 | 165 | Linux-x86_64-4c-jdk21.0.13.1 | 해당 없음 | results/raw/E021-1.jsonl 외 10개 |
| E022 | 2026-12-22 | AGV 속도 조건(0.4와 1.0 m/s) 비교(v0.3 규칙) | Java 예측 | v0.3 | chore/experiment-master ebc4fb1 | day100, v2_base8, v2_due50 외 2개 | 60~100 | AGV 12, 버퍼 3 | 15 | Linux-x86_64-4c-jdk21.0.13.1 | 해당 없음 | results/raw/E022-1.jsonl |
| E023 | 2026-12-22 | 100대와 60대 주문서의 같은 조건 비교 | Java 예측, 하한 계산 | v0.5 | main 3c8c526 | cap_base8_due16h, cap_day100_due50, day100 외 1개 | 60~100 | AGV 12, 버퍼 3 | 24 | cloud-xeon2.1-4c-jdk, container-4vcpu-py3.13.18 | 해당 없음 | results/raw/E023-1.jsonl |
| E024 | 2026-12-22 | 100대와 60대의 16시간·18시간 안 완료 대수 | Java 예측 | v0.5 | main 3c8c526 | cap_base8_due16h, cap_day100_due50, day100 외 1개 | 60~100 | AGV 12, 버퍼 3 | 20 | cloud-xeon2.1-4c-jdk | 해당 없음 | results/raw/E024-1.jsonl |
| E025 | 2026-12-22 | 소형 주문에서 접근 방식 비교(완전탐색, CP-SAT, v0.5) | Java 예측, 정확 모델 | v0.5, v0.6-opt | exp/opt-v0.5 1f63f61<br>exp/opt-v0.6 93a0c79 | v2_due50_n10, v2_due50_n6, v2_due50_n8 외 6개 | 6~10 | AGV 12, 버퍼 3 | 27 | container-4vcpu-ortools9.15.6755 | OPTIMAL 9. 최적 증명 9/9 | 0505091:results/v0.6/raw/approach_comparison_small.jsonl |
| E026 | 2026-12-22 | v0.6 실험 후보의 개발 데이터 결과(고정 전) | Java 예측 | v0.6-실험 | exp/opt-v0.6 0505091 | d01_base, d02_mix_uniform, d03_mix_skew 외 22개 | 10~120 | AGV 12, 버퍼 3 | 50 | cloud-xeon2.1-4c-jdk | 해당 없음 | 0505091:results/v0.6/raw/endgame_a_dev_try2.jsonl 외 1개 |
| E027 | 2026-12-22 | 공통 60대 Unreal 실제 실행(MAKESPAN v0.5) | 실제 Unreal 실행 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 1(무효 1) | 미기록 | 해당 없음 | results/raw/E027/unreal_MAKESPAN_R-20261222-053.log |
| E028 | 2026-12-22 | 공통 60대 Unreal 실제 실행(FIFO·SLACK·SETUP·BALANCE v0.5) [통로 정지 수정 전] | 실제 Unreal 실행 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 4(무효 4) | 미기록 | 해당 없음 | results/raw/E028/unreal_BALANCE_R-20261222-063.log 외 3개 |
| E029 | 2026-12-22 | 공통 60대 Unreal 실제 실행 5전략(v0.5, 서버 실적) [통로 정지 수정 전] | 실제 Unreal 실행 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 5 | 미기록 | 해당 없음 | results/raw/E029/actuals_R-20261222-053.json 외 4개 |
| E030 | 2026-12-22 | 생산 전략 전환 구간별 시간(기존 로그 1회) | 실제 Unreal 실행 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 1 | 미기록 | 해당 없음 | results/raw/E027/unreal_MAKESPAN_R-20261222-053.log |
| E031 | 2026-12-22 | 500~1200배속 Unreal 단독 실행(MAKESPAN v0.5, 60대) | 실제 Unreal 실행 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 4 | inki-i7-13620H-rtx4050 | 해당 없음 | results/raw/E031/x1000.cello.log 외 3개 |
| E032 | 2026-12-22 | 공통 60대 Unreal 단독 실행 5전략(v0.5) [통로 정지 수정 뒤, PR 55] | 실제 Unreal 실행 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 5 | 미기록 | 해당 없음 | results/raw/E032/unreal_after_fix_BALANCE.log 외 4개 |
| E033 | 2026-12-22 | 생산 전략 전환 구간별 시간(전환 4회, 화면 없음, 개선 전) | 실제 Unreal 실행 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 4 | 미기록 | 해당 없음 | results/raw/E033/switch.cello.log |
| E034 | 2026-12-22 | 납기를 v0.5보다 악화시키지 않는 정확 모델(60대 개발 주문 4개, 300초) | 정확 모델 | v0.6-opt | exp/opt-v0.6 20e40a6 | d01_base, d07_opt_high, d08_batch_single 외 1개 | 60 | AGV 12, 버퍼 3; 지연 대수와 총 지연이 v0.5 이하 | 4 | container-4vcpu-ortools9.15.6755 | FEASIBLE 4. 최적 증명 0/4 | results/raw/E034/cp_due_constrained_dev4.jsonl |
| E035 | 2026-12-22 | v0.6 실험 후보: 병목 끝부분 재배치 3종(개발 주문 25개, 고정 전) | Java 예측 | v0.6-실험 | exp/opt-v0.6 ba67b67<br>exp/opt-v0.6 ca929f0 | d01_base, d02_mix_uniform, d03_mix_skew 외 22개 | 10~120 | AGV 12, 버퍼 3 | 75 | 미기록 | 해당 없음 | results/raw/E035/refine_ends_dev.jsonl 외 2개 |
| E036 | 2026-12-22 | AGV 60대·버퍼 30칸 대조 실행(개발 주문 25개, v0.5) | Java 예측 | v0.5 | exp/opt-v0.6 ca929f0 | d01_base, d02_mix_uniform, d03_mix_skew 외 22개 | 10~120 | AGV 12, 버퍼 30, AGV 60, 버퍼 3, AGV 60, 버퍼 30 | 75 | 미기록 | 해당 없음 | results/raw/E036/counterfactual_agv_buffer_dev.jsonl |
| E037 | 2026-12-22 | 완료시간 하한 강화 시험(MRG와 FINAL만 남긴 완화) | 하한 계산 | v0.6-opt | exp/opt-v0.6 f28e3fd | d09_batch_large, d13_size_10, v2_due50_n10 외 3개 | 6~60 | AGV 12, 버퍼 3 | 7 | container-4vcpu-ortools9.15.6755 | 해당 없음 | results/raw/E037/lb_relax2.jsonl |
| E038 | 2026-12-22 | 실행 요청 전달 방식 비교(모의 Unreal, 실제 Unreal 아님) | 모의 서버 시험 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 1,232 | container-4vcpu-mock-unreal | 해당 없음 | results/raw/E038/f_longpoll.json 외 8개 |
| E039 | 2026-12-22 | 공통 60대 전략별 계산시간(운영 목표 2초) | Java 예측 | v0.5, v0.6-실험 | exp/opt-v0.6 f13b502 | v2_due50 | 60 | AGV 12, 버퍼 3 | 58 | Xeon2.3-4c-jdk21.0.13.1-idle | 해당 없음 | f13b502:results/v0.6/raw/bench_2s_common60/bench_cold.jsonl 외 2개 |
| E040 | 2026-12-22 | 이벤트 방식 상세 설계 시험(모의 Unreal, 실제 Unreal 아님) | 모의 서버 시험 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 220 | container-4vcpu-mock-unreal-2 | 해당 없음 | results/raw/E040/ev_fault.json 외 12개 |
| E041 | 2026-12-22 | 납기를 v0.5보다 악화시키지 않는 정확 모델(60대 개발 주문 4개, 1,800초) | 정확 모델 | v0.6-opt | exp/opt-v0.6 f13b502 | d01_base, d07_opt_high, d08_batch_single 외 1개 | 60 | AGV 12, 버퍼 3; 지연 대수와 총 지연이 v0.5 이하 | 4 | container-4vcpu-ortools9.15.6755 | FEASIBLE 4. 최적 증명 0/4 | results/raw/E041/d01_base.json 외 3개 |
| E042 | 2026-12-22 | 정확 모델 60대 300초(공통 60대와 개발 주문 4개, 축소 모델) | 정확 모델 | v0.6-opt | exp/exact-engine 0a5b7b2 | d01_base, d07_opt_high, d08_batch_single 외 2개 | 60 | AGV 12, 버퍼 3; 지연 대수와 총 지연이 v0.5 이하 | 6 | container-4vcpu-ortools9.15.6755-py3.13 | FEASIBLE 6. 최적 증명 0/6 | results/raw/E042/cp300_60.jsonl |
| E043 | 2026-12-22 | 정확 모델 축소 전후 비교(6~10대 12개, 완료시간만) | 정확 모델 | v0.6-opt | exp/exact-engine 0a5b7b2 | d13_size_10, d501_n10_skew_large_loose, d502_n10_hev_small_tight 외 9개 | 6~10 | AGV 12, 버퍼 3 | 24 | container-4vcpu-ortools9.15.6755-py3.13 | FEASIBLE 7, OPTIMAL 17. 최적 증명 17/24 | results/raw/E043/lean_equivalence_small.jsonl |
| E044 | 2026-12-22 | 일부러 기다리는 결정을 금지한 정확 모델(6·8대 6개, 완료시간만) | 정확 모델 | v0.6-opt | exp/exact-engine 0a5b7b2 | v2_due50_n6, v2_due50_n8, v2_group10_n6 외 3개 | 6~8 | AGV 12, 버퍼 3; 도착한 차가 있는데 셀을 비워 두는 대기 금지, 셀 비우기, 막힌 출발까지 포함한 출발 미루기, 투입 미루기 금지 외 1개 | 18 | container-4vcpu-ortools9.15.6755 | FEASIBLE 4, OPTIMAL 12, UNKNOWN 2. 최적 증명 12/18 | results/raw/E044/nowait_small.jsonl |
| E045 | 2026-12-23 | 일정 검사기 비교: 시간이 틀린 일정을 잡는가 | 검사기 시험 | v0.5, v0.6-opt | exp/exact-engine 0a5b7b2 | d01_base, d02_mix_uniform, d03_mix_skew 외 24개 | 10~300 | AGV 12, 버퍼 3; 마지막 작업 60초 단축(검사기 시험용으로 고의로 틀림), 모든 시각 절반(검사기 시험용으로 고의로 틀림) 외 1개 | 350 | container-4vcpu-ortools9.15.6755 | 해당 없음 | results/raw/E045/checker_compare.jsonl |
| E046 | 2026-12-23 | 코어 막힘 알림 전후 비교(예외상황 9가지, 공통 60대, 5전략) | 코어 독립 시험 | v0.5 | exp/core-blocked-wait 9ede14a | v2_due50 | 60 | AGV 12, 버퍼 0, AGV 12, 버퍼 1, AGV 12, 버퍼 2 외 1개; AGV 복귀 알림 하나가 오지 않음, 다른 차가 셀에 들어가야 풀리는 막힘 외 7개 | 135 | core-gpp-stub | 해당 없음 | results/raw/E046/exception_9ede14a.log |
| E047 | 2026-12-23 | 병목 중심 탐색으로 공통 60대의 전역 최적 확인(납기를 v0.5보다 악화시키지 않는 문제) | 정확 모델, 하한 계산 | v0.6-opt | 브랜치 미기록 19230d1 | v2_due50 | 60 | AGV 12, 버퍼 3; 지연 대수와 총 지연이 v0.5 이하 | 3 | container-4vcpu-ortools9.15.6755-py3.13 | FEASIBLE 2. 최적 증명 2/2(OPTIMAL 0, 하한 일치 2) | results/raw/E047/common_60.D.json 외 1개 |
| E048 | 2026-12-23 | 기존 정확 탐색과 병목 중심 탐색의 비교(60대 5개, 600초) | 정확 모델 | v0.6-opt | 브랜치 미기록 d8556df<br>exp/opt-v0.6 f13b502 | d01_base, d07_opt_high, d08_batch_single 외 2개 | 60 | AGV 12, 버퍼 3; 지연 대수와 총 지연이 v0.5 이하 | 10 | container-4vcpu-ortools9.15.6755, container-4vcpu-ortools9.15.6755-py3.13 | FEASIBLE 10. 최적 증명 0/10 | results/raw/E041/cp1800_checkpoints.jsonl 외 6개 |
| E049 | 2026-12-23 | v0.6 독립 Holdout 판정(24개와 기록용 300대 2개) | Java 예측, 정확 모델, 하한 계산 | v0.3, v0.4, v0.5, v0.6 | 브랜치 미기록 447bd6e | t01_n10_hev_wide_loose, t02_n10_uniform_single_over, t03_n10_base_large_tight 외 23개 | 10~300 | AGV 12, 버퍼 3 | 162 | h24-xeon-4c-jdk21 | FEASIBLE 1, OPTIMAL 5. 최적 증명 5/6 | results/v0.6/holdout24/eval.jsonl 외 3개 |
| E050 | 2026-12-23 | 새 데이터셋 개발 주문 32개: FIFO, v0.5, v0.6, 하한, CP-SAT | Java 예측, 정확 모델, 하한 계산 | v0.5, v0.6 | 브랜치 미기록 447bd6e<br>브랜치 미기록 5f25e7c | g01_n10, g02_n10, g03_n10 외 29개 | 10~120 | AGV 12, 버퍼 3; 지연 대수와 총 지연이 v0.5 이하 | 174 | container-4vcpu-ortools9.15.6755, general3-dev-xeon2.3-4c-jdk21 | FEASIBLE 2, OPTIMAL 12. 최적 증명 12/14 | results/raw/E050/cp_sat.jsonl 외 2개 |
| E051 | 2026-12-23 | 새 데이터셋 극단 주문 12개: FIFO, v0.5, v0.6 | Java 예측 | v0.5, v0.6 | 브랜치 미기록 447bd6e | x01_n60, x02_n60, x03_n60 외 9개 | 30~120 | AGV 12, 버퍼 3 | 36 | general3-dev-xeon2.3-4c-jdk21 | 해당 없음 | results/raw/E051/fast.jsonl |
| E052 | 2026-12-23 | v0.6 새 Holdout 60개 일반화 평가 | Java 예측, 정확 모델, 하한 계산 | v0.5, v0.6 | 브랜치 미기록 447bd6e | h01_n30, h02_n120, h03_n120 외 57개 | 10~120 | AGV 12, 버퍼 3; 지연 대수와 총 지연이 v0.5 이하 | 264 | general3-holdout-xeon2.3-4c-jdk21 | FEASIBLE 2, OPTIMAL 22. 최적 증명 22/24 | results/raw/E052/results.jsonl |
| E053 | 2026-12-23 | MAKESPAN 생산계획 중복 계산 제거 전후(엔진 없는 g++ 빌드) | 코어 독립 시험 | v0.5 | 브랜치 미기록 b61891f<br>브랜치 미기록 c1391c4 | v2_due50 | 60 | AGV 12, 버퍼 3 | 10 | container-4vcpu-gpp-noengine | 해당 없음 | results/raw/E053/n60.ms 외 1개 |
| E054 | 2026-12-23 | 실행 요청 전달: 2초 조회와 알림+5초 안전 조회(모의 Unreal) | 모의 서버 시험 | v0.5 | 브랜치 미기록 98ee6da | v2_due50 | 60 | AGV 12, 버퍼 3 | 71 | container-4vcpu-mock-unreal-3 | 해당 없음 | results/raw/E054/fault_hybrid.json 외 4개 |
| E055 | 2026-12-23 | 전략 전환 대기: 알림과 레벨 미리 열기의 조합(모의 Unreal) | 모의 서버 시험 | v0.5 | 브랜치 미기록 1ef828b | v2_due50 | 60 | AGV 12, 버퍼 3 | 49 | container-4vcpu-mock-unreal-3 | 해당 없음 | results/raw/E055/fault2.json 외 4개 |
| E056 | 2026-12-23 | 전략 전환 대기: 실제 Unreal의 예전 방식과 새 방식 | 실제 Unreal 실행 | v0.5 | 미기록 | v2_due50 | 60 | AGV 12, 버퍼 3 | 21 | inki-i7-13620H-rtx4050-20261223 | 해당 없음 | results/raw/E056/measure_output.txt |
| E057 | 2026-12-24 | v0.7 후보 선정: orders-v1 개발 53, 검증 30, 극단 14 | Java 예측, 하한 계산 | v0.5, v0.6, v0.7 | exp/opt-final 33ff22c | dev01_n10, dev02_n10, dev03_n10 외 94개 | 10~120 | AGV 12, 버퍼 3 | 388 | orders1-dev-container | 해당 없음 | results/raw/E057/dev_eval.jsonl 외 5개 |
| E058 | 2026-12-24 | v0.7 최종 Holdout 60개 판정(orders-v1) | Java 예측, 정확 모델, 하한 계산 | v0.5, v0.6, v0.7 | exp/opt-final 0a33e1d<br>exp/exact-engine(로컬, 원격 미게시) 98596fe | hold01_n10, hold02_n10, hold03_n10 외 57개 | 10~120 | AGV 12, 버퍼 3; 지연 대수와 총 지연이 v0.5 이하 | 258 | orders1-holdout-container | OPTIMAL 18. 최적 증명 18/18 | results/raw/E058/eval.jsonl 외 3개 |
| E059 | 2026-12-24 | orders-v1 개발용 정확 최적화: 대표 16개와 하한 53개 | 정확 모델, 하한 계산 | v0.6 | exp/exact-engine(로컬, 원격 미게시) 98596fe<br>exp/exact-engine(로컬, 원격 미게시) f44d65e | dev01_n10, dev02_n10, dev03_n10 외 50개 | 10~120 | AGV 12, 버퍼 3; 지연 대수와 총 지연이 v0.5 이하 | 132 | orders1-exact-container | FEASIBLE 9, OPTIMAL 17. 최적 증명 18/26(OPTIMAL 17, 하한 일치 1) | results/raw/E059/cp_sat.jsonl 외 1개 |
