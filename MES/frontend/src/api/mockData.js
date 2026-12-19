// 샘플 데이터: 화면 설계서 v0.8 목업과 같은 숫자 (생산일 12/15 = D1, 계획 10건, 60대)
export const PLAN_DATE = '2026-12-15'

export const LINES = [
  ['SO-24121501', 'A', ['ADAS', 'SUNROOF'], 6, 6, '2026-12-15'],
  ['SO-24121502', 'B', [], 5, 5, '2026-12-15'],
  ['SO-24121503', 'C', ['SEAT'], 9, 9, '2026-12-15'],
  ['SO-24121504', 'D', ['ADAS'], 4, 4, '2026-12-15'],
  ['SO-24121505', 'E', ['SUNROOF', 'SEAT'], 8, 2, '2026-12-15'],
  ['SO-24121506', 'F', ['ADAS'], 8, 0, '2026-12-15'],
  ['SO-24121507', 'G', [], 3, 0, '2026-12-16'],
  ['SO-24121508', 'H', ['ADAS', 'SUNROOF', 'SEAT'], 10, 0, '2026-12-16'],
  ['SO-24121509', 'B', ['SUNROOF'], 4, 0, '2026-12-15'],
  ['SO-24121510', 'C', [], 3, 0, '2026-12-17'],
].map(([lineId, model, options, qty, completed, dueDate]) => ({
  lineId, planDate: PLAN_DATE, model, options, qty, dueDate, dueAt: null,
  status: completed === qty ? 'DONE' : completed > 0 || lineId === 'SO-24121506' ? 'IN_PRODUCTION' : 'PLANNED',
  progress: { completed, total: qty },
}))

// 줄마다 예상 완료 / 배포안 계획 완료 (대시보드·생산계획 "예상 완료" 열)
export const LINE_FORECAST = {
  'SO-24121501': ['11:58', '11:58'], 'SO-24121502': ['10:02', '10:02'], 'SO-24121503': ['13:41', '13:41'],
  'SO-24121504': ['10:49', '10:49'], 'SO-24121505': ['15:43', '15:13'], 'SO-24121506': ['17:30', '16:45'],
  'SO-24121507': ['20:00', '19:15'], 'SO-24121508': ['19:25', '18:40'], 'SO-24121509': ['21:20', '20:35'],
  'SO-24121510': ['20:34', '19:49'],
}

export const OBJECTIVES = ['MAKESPAN', 'SLACK', 'SETUP', 'BALANCE']
export const LABELS = { FIFO: 'FIFO 기준안', MAKESPAN: '생산성 최대', SLACK: '납기 여유 최대', SETUP: '공정 전환 최소', BALANCE: '자원 부하 균형' }

export const KPI = {
  FIFO: { overLimitCount: 7, overtimeSec: 2400, lastCompleteAt: '22:40', minSlackSec: -2400, setupCount: 38, setupSec: 13920, cellUtilSpreadPct: 12.4 },
  MAKESPAN: { overLimitCount: 0, overtimeSec: 0, lastCompleteAt: '20:35', minSlackSec: 5100, setupCount: 24, setupSec: 9600, cellUtilSpreadPct: 8.1 },
  SLACK: { overLimitCount: 0, overtimeSec: 0, lastCompleteAt: '21:15', minSlackSec: 8400, setupCount: 27, setupSec: 10680, cellUtilSpreadPct: 6.4 },
  SETUP: { overLimitCount: 0, overtimeSec: 0, lastCompleteAt: '21:10', minSlackSec: 3000, setupCount: 14, setupSec: 5520, cellUtilSpreadPct: 7.2 },
  BALANCE: { overLimitCount: 0, overtimeSec: 0, lastCompleteAt: '20:55', minSlackSec: 3900, setupCount: 22, setupSec: 8880, cellUtilSpreadPct: 3.2 },
}

// 안마다 계획 줄 투입 순서(줄 번호 1~10)와 셀 예상 가동률
export const LINE_ORDER = {
  FIFO: [1, 2, 3, 4, 5, 6, 7, 8, 9, 10], MAKESPAN: [2, 4, 1, 3, 5, 6, 8, 7, 10, 9], SLACK: [4, 2, 7, 10, 9, 1, 5, 6, 3, 8],
  SETUP: [1, 4, 5, 7, 2, 9, 3, 10, 6, 8], BALANCE: [2, 1, 3, 6, 4, 8, 5, 9, 7, 10],
}
export const CELLS = ['TR1', 'TR2', 'TR3', 'CM1', 'CM2', 'FX1', 'FX2', 'FX3', 'FN1', 'FN2', 'IN1', 'IN2']
export const CELL_UTIL = {
  FIFO: [92, 88, 70, 97, 99, 74, 80, 66, 85, 79, 62, 71], MAKESPAN: [86, 84, 80, 93, 91, 82, 81, 78, 84, 82, 76, 79],
  SLACK: [84, 82, 79, 92, 90, 80, 79, 77, 83, 81, 75, 78], SETUP: [90, 81, 72, 95, 85, 79, 83, 71, 80, 84, 73, 77],
  BALANCE: [83, 82, 81, 87, 86, 82, 81, 80, 82, 81, 80, 81],
}
// 평균 리드타임(분): 작업지시 예상 완료 시각을 그럴듯하게 만드는 데만 씀
export const LEAD_MIN = { FIFO: 262, MAKESPAN: 214, SLACK: 198, SETUP: 221, BALANCE: 209 }

// 기준정보 샘플: 목업 Master 화면(인기님 "공장 · 셀 구성" 표) 값. 분 단위로 적고 API에서는 초로 준다.
export const MODELS = [
  ['A', '중형 SUV', 'HEV', [30, 28, 15, 24, 18]], ['B', '중형 전기 SUV', 'EV', [32, 32, 16, 22, 18]],
  ['C', '소형 EV', 'EV', [26, 26, 14, 20, 16]], ['D', '준중형 세단', 'HEV', [33, 29, 17, 26, 19]],
  ['E', '중형 SUV 7인승', 'HEV', [34, 30, 16, 28, 18]], ['F', '고성능 전기 SUV', 'EV', [34, 36, 18, 24, 20]],
  ['G', '소형 하이브리드 SUV', 'HEV', [27, 25, 13, 21, 17]], ['H', '준중형 전기 세단', 'EV', [35, 31, 20, 25, 20]],
]
export const CELL_TYPES = ['TR', 'CM', 'FX', 'FN', 'IN']
export const CELL_TYPE_INFO = [
  { cellType: 'TR', name: '트림', count: 3, column: 1, setup: { samePowertrainSec: 0, diffPowertrainSec: 0 } },
  { cellType: 'CM', name: '샤시 메리지', count: 2, column: 2, setup: { samePowertrainSec: 300, diffPowertrainSec: 600 } },
  { cellType: 'FX', name: '유연', count: 3, column: 3, setup: { samePowertrainSec: 360, diffPowertrainSec: 360 } },
  { cellType: 'FN', name: '파이널', count: 2, column: 4, setup: { samePowertrainSec: 0, diffPowertrainSec: 0 } },
  { cellType: 'IN', name: '검차', count: 2, column: 5, setup: { samePowertrainSec: 0, diffPowertrainSec: 0 } },
]
export const OPTION_ADD = [
  { option: 'ADAS', cellType: 'FX', model: null, sec: 600 }, { option: 'ADAS', cellType: 'IN', model: null, sec: 240 },
  { option: 'SUNROOF', cellType: 'TR', model: null, sec: 360 }, { option: 'SEAT', cellType: 'FN', model: null, sec: 240 },
]
export const OPERATION = {
  agvCount: 12, agvSpeedMps: 0.4, shifts: [{ start: '06:00', end: '14:00' }, { start: '14:00', end: '22:00' }],
  workTimeVariationPct: 0, seed: 42, bufferSize: 3, selectDeadline: '05:50', defaultObjective: 'MAKESPAN',
  scoreWeights: { balanceBeta: 1.0, setupWeight: 1000 },
}

// 통계 샘플: 하루 1회 운영. 12/15는 지금 실행 중
export const RUNS = [
  ['R-20261215-010', '2026-12-15', 'MAKESPAN', 'MANUAL', '김관리', '05:41', 'RUNNING', 26, null, null, 0, 0],
  ['R-20261214-008', '2026-12-14', 'SLACK', 'MANUAL', '김관리', '05:32', 'COMPLETED', 58, '21:48', '21:05', 0, 0],
  ['R-20261213-006', '2026-12-13', 'MAKESPAN', 'AUTO', 'AUTO', '05:50', 'COMPLETED', 61, '22:25', '21:40', 2, 1500],
  ['R-20261212-004', '2026-12-12', 'SETUP', 'MANUAL', '김관리', '05:44', 'STOPPED', 41, null, '21:10', 0, 0],
]
// 실행별 셀 가동률 실적(%) — 계획은 CELL_UTIL[목적]
export const RUN_CELL_UTIL = {
  'R-20261215-010': [80, 78, 72, 91, 89, 76, 75, 70, 79, 77, 69, 71],
  'R-20261214-008': [86, 84, 82, 95, 93, 83, 81, 79, 85, 83, 77, 80],
  'R-20261213-006': [90, 87, 83, 97, 96, 85, 84, 80, 86, 85, 78, 81],
  'R-20261212-004': [88, 80, 71, 94, 86, 78, 82, 70, 79, 83, 72, 76],
}
