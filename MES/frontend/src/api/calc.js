// Spring 계산 결과(CalculationService: rows[].strategyId·kpi.makespanSec …)를
// 스케줄 화면이 쓰는 v0.8 모양(rows[].key·label·scheduleId·kpi.lastCompleteAt …)으로 바꾼다.
// shortcut: 계산 API 최종 JSON(Confluence 3-4, CELLO-46/163)이 정해지면 백엔드가 그 모양으로 주고 이 변환은 지운다.
import { LABELS } from './mockData.js'
import { DEFAULT_LIMITS } from './mock.js'

const DAY_START_MIN = 6 * 60 // 생산일 06:00 = 시뮬레이션 0초
const SHIFT_END_SEC = 16 * 3600 // 22:00
const hm = (min) => `${String(Math.floor(min / 60)).padStart(2, '0')}:${String(Math.round(min % 60)).padStart(2, '0')}`

export function fromBackendCalc(calc, objectives = Object.keys(LABELS).filter((k) => k !== 'FIFO'), limits = DEFAULT_LIMITS) {
  if (!calc?.rows?.length || calc.rows[0].key) return calc // 목업이거나 이미 바뀐 값
  const rows = calc.rows.map((r) => {
    const k = r.kpi ?? {}
    return {
      key: r.strategyId,
      label: LABELS[r.strategyId] ?? r.strategyId,
      scheduleId: `${calc.calcId}-${r.strategyId}`,
      status: r.status === 'OK' ? 'OK' : 'LIMIT_FAILED',
      ...(r.violations?.length && { failed: [], violations: r.violations }),
      kpi: {
        ...k,
        lastCompleteAt: hm(DAY_START_MIN + (k.makespanSec ?? 0) / 60),
        overLimitCount: Math.max(0, (k.vehicles ?? 0) - (k.completedWithin16h ?? 0)),
        overtimeSec: Math.max(0, (k.makespanSec ?? 0) - SHIFT_END_SEC),
      },
    }
  })
  return {
    ...calc,
    objectives,
    limits,
    elapsedMs: Math.round(Math.max(0, ...calc.rows.map((r) => r.kpi?.computeMillis ?? 0))),
    rows,
  }
}
