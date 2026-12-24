# orders-v1 동결 기록

- 동결: 2026-12-24(KST), 사용자 승인. 태그 `dataset/orders-v1`
- 범위: 개발 53, 검증 30, 극단 14 (testdata_orders_v1, 파일 291개)
- 데이터셋 해시(SHA256SUMS의 SHA-256): `7aa8bc10f64e72cdead91976a93dc2d770fa15ad839336ed137296e680827012`
- Holdout 60개는 만들지 않음

## 동결 전 확인
1. **여유 납기.** 부하 0.75·앞 시간 2시간 → 0.60·3시간. 초안 1의 여유 21개 중 지연 0이 확인된 것이 5개뿐이라 이름과 내용이 달랐다. 추가 합격선은 "80% 이상 준수 가능", "FIFO로도 늦지 않는 것은 절반 이하". 둘은 초안 1을 본 뒤 정했고 80%에는 외부 근거가 없다. 값은 데이터셋에 없는 시험용 시드로 골랐고 기존 다섯 전략의 지연만 보았다. 따라서 여유 납기에서 지연이 없다는 것을 알고리즘 성과의 근거로 쓰지 않는다. 결과: 개발 13/13, 검증 5/8.
2. **검증용 미확인 3개(val24, val27, val29).** 모두 120대, 판정 "미확정". 불가능이 증명되지 않았고 다섯 전략의 가장 좋은 결과가 지연 1~2대였다.
3. **중복과 누출.** 세트 사이에 같은 주문서·같은 구성·같은 7조건 0. 구성 유사도 최대 0.55. 주문 줄(차종·옵션·대수·납기) 겹침 최대 33%(dev43–val12). Renault 공장은 개발과 검증이 겹치지 않음. 남는 노출: 검증용의 전략 실행 값이 결과 파일에 있고, x01~x12는 이전 평가에서 쓴 파일이다.
4. **Holdout.** 생성 코드, 조건, 시드(최종 알고리즘 커밋 SHA), Renault B 대수 해시는 고정. 품질 확인 코드는 이번에 추가. **알고리즘 판정 기준은 고정하지 않음.**

## 검증 한계
실제 제조 현장 대표성 미검증. 정상 주문서 83개 중 81개의 병목이 MRG. 모든 주문을 미리 알고 작업시간이 고정이며 고장이 없음. 품질 판정은 quality.json.

## 파일 해시(SHA-256)
| 파일 | 해시 |
|---|---|
| scripts/make_orders_v1.py | `dd1c5b41fc733c8bd3b677b9e894aea90aa48df9eb74e94f7e47b399ccf66edb` |
| scripts/check_orders_v1.py | `2239e8c3b04e4336c166656c601ea8be285b9ae56389f1979b4bdcab0a5f30ed` |
| scripts/check_holdout_v1.py | `eaac11ae59f644114a5f94362b84858c7a7e38e3b73d4d35a74c707fa70f0f32` |
| scripts/make_dataset_general.py | `3215076bc62357bf45e06e78a7191f3e79cac163fce4eb7603f51759ea57a314` |
| scripts/check_dataset_quality.py | `42346668b2ecd30b3abe04e3cecd17d3afb468635a6c544e97c1294f2aaf291a` |
| scripts/verify_schedule.py | `debad5e01c5e05eb3b29aeda6505f9785fad67a7109b5633de6b0e721d319c3d` |
| scripts/OrdersProbe.java | `8741cedc0eef362abd9ad090248a8f1829b8690cd68cbbfde95de4765a3d7df9` |
| results/orders-v1/protocol.md | `aa159378e7c2d2efb89405776ac4e3afbf72372cb72942f797dface5a9842e4c` |
| results/orders-v1/quality.json | `6695a9e508f1a989b0e90663ff2d18bce764eb24348704eadb47f3a3217b227e` |
| results/orders-v1/scenarios.csv | `8c96046601bdf4f3f407f480f314a808c644d086680f19d7635c52a55ff34875` |
