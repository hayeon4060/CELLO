# MES 계산 목표값 연동 명세

기존 계산 요청 및 응답에 아래 필드를 추가합니다.

- `POST /api/production-plans/{planDate}/calculations`의 최상위 `limits`는 선택 사항입니다. 생략, null, 빈 객체는 목표 미설정입니다. 사용자 설정 키만 전송하고 숫자 0은 유지합니다. 알 수 없는 키와 잘못된 형식은 HTTP 400입니다.
- `latestCompleteAt`은 계획일 KST의 `HH:mm`입니다. 결과의 실제 시간이 익일이면 날짜와 오프셋을 포함해 구분합니다. 계산 시작은 기존 06:00 KST를 사용합니다. `minSlackMin`은 0 이상의 분, `maxSetupCount`는 0 이상의 정수, `maxCellUtilSpreadPct`는 0–100%p입니다.
- 목표 미설정 시에는 수동 계산과 자동 배포 계산 모두 요청한 전략을 기존 기본 규칙으로 한 번씩 실행합니다. 목표를 하나 이상 설정했고 params가 비어 있으면 자동 후보를 탐색합니다. 명시적 params와 FIFO는 항상 한 번 실행합니다.
- 각 응답 row의 기존 `strategyId`, `ruleSetVersion`, `params`, `requiredOrderIds`에는 선택된 규칙이 들어갑니다. `goalEvaluation`은 `status`(NOT_SET, ALL_MET, NOT_MET), `score`, `details`를 제공합니다. 세부 항목은 `key`, `target`, `actual`, `met`, `gap`, `unit`입니다. 평가에 필요한 KPI가 없으면 해당 `actual`, `gap`과 전체 `score`가 null입니다. 목표 미달은 기존 INVALID와 별개입니다.
- 유효 후보끼리 필수 주문 지연 주문 수·총 지연, 전체 지연 주문 수·차량 수·총 차량 지연, 목표 미충족 점수, 전략 고유 KPI, 후보 생성 순으로 비교합니다. 목표 점수는 미충족 10분·1회·1%p당 1점이며 초과 달성은 0점입니다. 제한된 후보에서 목표를 못 맞추면 NOT_MET을 표시합니다.
- 목표값 변경 시 서버에서 다시 계산합니다. 프리뷰·배포·작업지시 단계는 계산 결과의 params와 requiredOrderIds를 그대로 사용합니다. 필수 주문 ID는 기존 plan lineId입니다. Unreal은 저장된 규칙으로 실행하며 기존 inputHash 의미를 유지합니다.

전략 고유 KPI는 MAKESPAN의 `makespanSec` 최소, SLACK의 `minSlackSec` 최대, SETUP의 `setupCount` 최소, BALANCE의 `cellUtilSpreadPct` 최소입니다. 운영 규칙 버전의 기본 조합을 먼저 평가합니다. MAKESPAN v0.5의 병목 계획 활성화 기본값을 유지합니다. 종료하지 못한 시뮬레이션은 INVALID이며 미완료 필수 주문의 보고 상태는 INCOMPLETE입니다.
