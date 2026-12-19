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
