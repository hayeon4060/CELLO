# 발표 자료 목록

포트폴리오 PPT에 바로 쓸 그림과 근거를 사례별로 모았다. 구조도는 `portfolio_cases.json`에서, 그래프는 `MES/backend/plan/results/experiment_master.csv`에서 스크립트로 만들며 손으로 고치지 않는다.

- 구조도(AS-IS / TO-BE): `MES/backend/plan/scripts/build_portfolio_cases.py`
- KPI 그래프와 원인 도식: `MES/backend/plan/scripts/build_portfolio_charts.py`
- 규모별 그래프: `MES/backend/plan/scripts/build_scale_chart.py`
- 실험 전후 비교표와 실험별 조건, 커밋: `experiment_index.md`

아래에서 "원시"는 `MES/backend/plan/results/raw/` 아래의 폴더다. 그림 제목에 적힌 시험 범위(코어 독립, 모의 서버, 오프라인)는 슬라이드에서도 지우지 않는다.

## Unreal 활용의 당위성 (P07, P08, P21)

발표 슬라이드 8장: https://claude.ai/artifact/A3jzNDnW9BEdwYcHaR51kM . 원본은 `slides/unreal-role/`, 그림은 `images/portfolio/unreal-{why,approaches,evidence,findings,ranking,user,loop,engines}.png`, 근거는 `portfolio_unreal_role.md`에 있다.

## P21. 설계 충돌 발견과 개선

![P21 원인과 해결 원리](images/portfolio/P21-cause.svg)

![P21 전후 KPI](images/portfolio/P21-kpi.svg)

![P21 공정별 차이](images/portfolio/P21-process.svg)

![P21 비교 방법](images/portfolio/P21-diagnosis.svg)

| 필요한 자료 | 있는 것 | 상태 |
|---|---|---|
| AS-IS / TO-BE | `images/portfolio/P21.svg` | 있음 |
| 원인과 해결 원리 | `images/portfolio/P21-cause.svg` | 있음 |
| 전후 KPI | `images/portfolio/P21-kpi.svg` | 코어 독립 시험 |
| 공정별 편차 | `images/portfolio/P21-process.svg` | 있음. 전략마다 1회 실행(E029) |
| 상세 진단의 AS-IS / TO-BE | `images/portfolio/P21-diagnosis.svg` | 있음 |
| 조건과 범위 | 공통 60대, v0.5 규칙, 전략 5개, 135회 실행. E046, 비교 C02~C04 | 부분 검증 |
| 화면, 로그, 원시 | 정체 구간 영상(홍인기, Slack DM 12/22 16:53), 원시 E029(수정 전), P21-blocked-agv(위치 기록), E032(PR 55 뒤), E046(코어 시험) | 영상은 저장소에 없음. 쓰기 전에 홍인기에게 확인 |
| 한계와 후속 | 15개 조건 중 7개는 완료시간 증가. 화면 연결 합의, Unreal 빌드, PR 55만 적용한 실행과의 비교가 남음 | 실제 Unreal 미검증 |

## P25. 독립 검증 체계

![P25 검출 수](images/portfolio/P25-kpi.svg)

| 필요한 자료 | 있는 것 | 상태 |
|---|---|---|
| AS-IS / TO-BE, 원리 | `images/portfolio/P25.svg` | 있음 |
| 전후 KPI | `images/portfolio/P25-kpi.svg` | 있음 |
| 조건과 범위 | 시간을 세 가지로 틀린 일정 30개, 원래 일정 145개. E045, 비교 C05~C06 | 이 범위에서 검증 완료 |
| 로그, 원시 | 원시 E045, exp/exact-engine 3590621 | 있음 |
| 한계와 후속 | 다른 오류 유형은 시험하지 않음. 이동시간 계산식 자체의 오류는 잡지 못함. 서버에서 자동으로 돌지 않음 | 남음 |

## P14. 정확 최적화 방식의 한계 분석을 통한 제조 운영용 고속 스케줄링 알고리즘 설계 (P04와 함께)

![P14 세 방식의 탐색 구조](images/portfolio/P14-search.svg)

![P14 두 엔진의 결과](images/portfolio/P14-kpi.svg)

| 필요한 자료 | 있는 것 | 상태 |
|---|---|---|
| 탐색 구조 비교 | `images/portfolio/P14-search.svg` | 있음. 개념도이며 완전탐색은 구상만 했음 |
| 의사결정 흐름과 시간 순서 | `portfolio_p14.md` | 있음 |
| AS-IS / TO-BE, 원리 | `images/portfolio/P14.svg`, Gap을 재는 방법은 `images/portfolio/P04.svg` | 있음 |
| 전후 KPI | `images/portfolio/P14-kpi.svg`, 규모별은 `images/portfolio/scale.svg` | 있음 |
| 조건과 범위 | 정확 엔진은 개발 주문 4개에서 1,800초(E041), 고속 엔진은 공통 60대(E039) | 부분 검증 |
| 로그, 원시 | 원시 E041, E039, E042(공통 60대 300초), E047과 E048(병목 중심 탐색), E025(소형 전수 계산) | 있음 |
| 한계와 후속 | 개발 60대 4개는 최적 증명 없음(공통 60대 1건만 확인), Gap 2% 미달성, v0.6 독립 검증 전 | 목표 미달 |

왼쪽 그래프는 하한 대비 Gap이다. "최적해 대비"라고 바꿔 쓰지 않고, 두 엔진의 계산시간을 나눠 속도 배수로 쓰지 않는다.

## P24. 실행 요청 전달 구조

![P24 모의 시험](images/portfolio/P24-kpi.svg)

| 필요한 자료 | 있는 것 | 상태 |
|---|---|---|
| AS-IS / TO-BE, 원리 | `images/portfolio/P24.svg` | 있음 |
| 전후 KPI | `images/portfolio/P24-kpi.svg` | **모의 서버 시험.** 성과 그래프로 쓰지 않음 |
| 조건과 범위 | 방식마다 102회, 유휴 30초씩 2회, 장애 점검 46건. E040, 비교 C10 | 미검증(실제 Unreal) |
| 로그, 원시 | 원시 E040, E033(기존 Unreal 전환 로그) | 실제 Unreal의 전후 로그는 없음 |
| 한계와 후속 | 팀 합의, STOMP 최소 시험, 같은 빌드에서 전후 측정이 남음. 채택 기준은 확정됨 | 남음 |

## 구조도가 있는 다른 사례

| 사례 | 구조도 | 수치 자료 |
|---|---|---|
| P03·P10 | `images/portfolio/P03-P10.svg` | `portfolio_cases.md`의 검증 표 |
| P12·P11 | `images/portfolio/P12-P11.svg` | 같음 |
| P08·P07 | `images/portfolio/P08-P07.svg` | 같음, 원시 E029 |
| P16 | `images/portfolio/P16.svg` | 보고값이며 원본 로그 없음 |
| P26 | `images/portfolio/P26.svg` | `portfolio_p26.md`. 개선 성과 없음, TO-BE는 미실행. 의사결정 흐름도, 커버리지 전후, 순서별 개선율 분포는 후보 |
| P22 | `images/portfolio/P22.svg` | 원시 E033, `portfolio_p22.md` |

## 아직 만들지 않은 자료

- 막힘 알림과 이벤트 방식의 실제 Unreal 화면과 전후 그래프: 실행 결과가 없다.
- 60대 전역 최적해 대비 Gap 그래프: 최적값을 확인한 주문이 1건뿐이다(공통 60대, v0.5 1.94%).
- v0.6의 독립 검증 그래프: 후보를 고정하기 전이다.
