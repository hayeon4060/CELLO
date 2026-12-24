# orders-v1 명세서와 실험 사용 지침

상태: **동결(2026-12-24, 사용자 승인). 태그 dataset/orders-v1.** 모든 주문은 합성이며 실제 공장 대표성은 미검증이다. 생성 규칙과 합격선은 [protocol.md](protocol.md), 점수는 [quality.json](quality.json).

## 무엇이 들어 있나
| 위치 | 내용 |
|---|---|
| testdata_orders_v1/development | dev01~dev53. 규칙 개선과 조정용 |
| testdata_orders_v1/validation | val01~val30. 후보 비교와 선정용 |
| testdata_orders_v1/stress | x01~x14. 한계 확인용. x01~x12는 general-3 극단 세트와 같은 파일 |
| 주문서 폴더마다 | workorder.json(엔진 입력), layout.json(공장 조건), spec.json(조건, 시드, 특성, 변수별 출처) |
| testdata_orders_v1/SHA256SUMS | 파일 291개의 해시. 이 파일의 SHA-256이 데이터셋 해시 |
| results/orders-v1/scenarios.csv | 주문서별 조건과 특성 97줄 |
| results/orders-v1/quality_draft1_failed.json | 불합격한 첫 초안의 점수 |

데이터셋 해시: `7aa8bc10f64e72cdead91976a93dc2d770fa15ad839336ed137296e680827012`

공장 조건: 셀 12, AGV 12, 버퍼 3, 0.4 m/s, 공정별 셀 TRIM 3 / MRG 2 / FLEX 3 / FINAL 2 / INSP 2.

## 확인과 재생성
```
cd MES/backend/plan
(cd testdata_orders_v1 && sha256sum -c --quiet SHA256SUMS)   # 파일이 그대로인지
python3 -I scripts/make_orders_v1.py check                    # 시드로 다시 만들어도 같은지
python3 -I scripts/test_orders_v1.py                          # 검사 함수가 불량을 잡는지
python3 scripts/check_orders_v1.py <컴파일한 엔진과 OrdersProbe 폴더> [소진된 Holdout 폴더]   # 품질 검증 전체
```

## 실험할 때 지킬 것
1. 표본 단위는 차량이 아니라 주문서다. 개발용은 차량 3,130대가 아니라 표본 53개다.
2. 개발용에서만 고치고 조정한다. 검증용은 후보를 비교하고 고를 때만 쓴다. 검증용 결과를 보고 규칙을 고쳤다면 그 횟수를 기록한다.
3. 극단 세트는 정상 평균에 섞지 않고 따로 보고한다. 납기 초과 4개(x01~x04)는 납기 준수가 불가능하다고 증명된 주문서다.
4. 결과는 규모, 납기, 입력 순서별로 나눠 적는다. FIFO 대비 개선율에는 입력 순서를 함께 적는다.
5. 검증용의 전략 실행 값(probe_runs.tsv, scenarios.csv의 fifoLateShare·bestLateCount·dueClass)은 데이터 점검 때 나온 것이다. 규칙을 고치거나 고르는 근거로 읽지 않는다. 검증용은 공개된 세트이고 감춰진 평가는 Holdout뿐이다. 극단 x01~x12는 이전 평가(general-3)에서 이미 쓴 파일이다.
5-1. dueClass가 "미확정"인 주문서의 지연을 알고리즘 잘못으로 단정하지 않는다.
6. Renault 구성 8개는 "실제 주문"이 아니라 "제품 구성의 모양을 옮긴 합성 주문"이라고 적는다. 차종별 해석을 하지 않는다.
7. general-3과 orders-v1의 결과를 한 평균으로 묶거나 개선율을 바로 비교하지 않는다. 문제가 다르다.
8. 성능이 낮다는 이유로 주문서를 고치거나 빼지 않는다. 결함이 발견되면 orders-v2를 새로 만들고 v1은 남긴다.

## 독립 Holdout
- 아직 없다. 최종 알고리즘 커밋을 고정한 뒤 그 40자리 SHA를 시드로 `make_orders_v1.py holdout`을 한 번 실행해 60개를 만들고, `scripts/check_holdout_v1.py`로 품질을 확인한 다음 한 번만 평가한다. 품질이 불합격이어도 다른 SHA로 다시 만들지 않고 사용자에게 보고한다.
- **Holdout에서 알고리즘을 판정할 기준은 아직 정하지 않았다.** 생성하기 전에 사용자가 정해야 한다. 이전 v0.6 기준은 소진된 Holdout 24개용이다.
- 생성 코드와 Renault B 대수 통계는 프로젝트 안에서 읽을 수 있다. 감춰 두는 것은 기술적 차단이 아니라 규칙이다.
- 결과를 보고 알고리즘을 고치면 그 Holdout은 소진된 것이다. 이전 Holdout 24개와 60개는 소진됐고 기록으로만 둔다.
- Renault B 세트의 통계와 Holdout 내용은 개발하는 쪽에 보여 주지 않는다.

## 쓸 수 없는 주장
실제 공장에서 같은 효과가 난다, 다른 병목이나 다른 공장에서도 통한다, 고장·작업시간 변동·도중 주문이 있어도 유지된다. 정상 주문서 83개 중 81개의 병목이 MRG다.
