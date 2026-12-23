// 새 전략 계약(CELLO-46/163, docs/11): 백엔드는 전략 ID·파라미터별 예상 KPI만 주고, 투입 순서는 Unreal이 정한다.
// 이 파일은 계산 결과 한 줄을 스케줄 화면이 쓰는 모양으로 바꾸고, 화면의 한도(≤ 21:30 등)를 검사한다.
export const STRATEGY_LABEL = { FIFO: 'FIFO 기준안', MAKESPAN: '생산성 최대', SLACK: '납기 여유 최대', SETUP: '공정 전환 최소', BALANCE: '자원 부하 균형' }
export const strategyLabel = (id) => STRATEGY_LABEL[id] ?? id

// 계산기와 Unreal이 받는 규칙 버전(docs/09 §5). 기본은 서버의 공통 기본 버전(StrategySpec.OPERATION_VERSION)과 같다.
export const DEFAULT_RULE_VERSION = '0.5.0-draft'
export const RULE_VERSIONS = [
  { value: '0.5.0-draft', label: 'v0.5 (기본)', note: '생산성 최대만 v0.5, 나머지 안은 v0.4 규칙이에요' },
  { value: '0.4.0-draft', label: 'v0.4', note: '납기 위험 차량을 먼저 투입하는 규칙이에요' },
  { value: '0.3.0-draft', label: 'v0.3', note: '납기 보호가 없는 이전 규칙이에요' },
]
// v0.5에서 규칙이 바뀐 전략은 MAKESPAN뿐이다. 나머지는 v0.4와 결과가 같다.
export const ruleVersionText = (strategyId, version) => (version === '0.5.0-draft' && strategyId !== 'MAKESPAN' ? `${version} (v0.4와 같은 규칙)` : version)

const SHIFT_START_MIN = 6 * 60 // D1 06:00 시작
const SHIFT_END_MIN = 22 * 60
// 계산기 셀 id(TRIM-01) → 화면 셀 이름(TR1)
const CELL_TYPE = { TRIM: 'TR', MRG: 'CM', FLEX: 'FX', FINAL: 'FN', INSP: 'IN' }
const hm = (min) => `${String(Math.floor(min / 60)).padStart(2, '0')}:${String(Math.round(min % 60)).padStart(2, '0')}`
const toMin = (hhmm) => Number(hhmm.slice(0, 2)) * 60 + Number(hhmm.slice(3, 5))

export function cellName(id) {
  const [type, no] = id.split('-')
  return `${CELL_TYPE[type] ?? type}${Number(no)}`
}

// 계산 결과 한 줄 → 화면용. strategy는 배포·미리보기에 그대로 다시 보낸다.
export function toRow(r) {
  const k = r.kpi
  const lastMin = SHIFT_START_MIN + Math.ceil(k.makespanSec / 60)
  return {
    key: r.strategyId,
    label: strategyLabel(r.strategyId),
    status: r.status, // OK / INVALID(violations 있음, 쓰면 안 됨)
    violations: r.violations ?? [],
    late: r.late ?? [], // 납기에 늦는 주문 [{ lineId, vehicles, maxLateSec }]
    required: r.required ?? null, // 꼭 지킬 주문을 골랐을 때의 판정(docs/11 §5)
    raw: k, // 계산기 이름 그대로. 실행 KPI와 견줄 때 쓴다
    strategy: { strategyId: r.strategyId, ruleSetVersion: r.ruleSetVersion, params: r.params ?? {}, requiredOrderIds: r.requiredOrderIds ?? [] },
    kpi: {
      vehicles: k.vehicles,
      overLimitCount: k.vehicles - k.completedWithin16h, // 16시간(06:00~22:00) 안에 못 끝낸 차
      overtimeSec: Math.max(0, (lastMin - SHIFT_END_MIN) * 60),
      lastCompleteAt: hm(lastMin),
      minSlackSec: k.minSlackSec, // 납기가 없는 입력이면 null
      lateCount: k.lateCount,
      totalTardinessSec: k.totalTardinessSec,
      setupCount: k.setupCount,
      cellUtilSpreadPct: Math.round(k.cellUtilSpreadPct * 10) / 10,
      computeMillis: k.computeMillis,
    },
    cellUtil: Object.fromEntries(Object.entries(k.cellUtil ?? {}).map(([id, u]) => [cellName(id), u]).sort(([a], [b]) => cellOrder(a) - cellOrder(b))),
  }
}

// 꼭 지킬 주문을 먼저 지키고, 그다음 전체 지연이 작은 안(docs/09 §6의 4단계와 같은 순서)
const requiredScore = (r) => [r.required.lateCount, r.required.totalTardinessSec, r.kpi.totalTardinessSec, r.raw.makespanSec]
export function bestForRequired(rows) {
  return rows.filter((r) => r.status !== 'INVALID' && r.required).sort((a, b) => {
    const [x, y] = [requiredScore(a), requiredScore(b)]
    const i = x.findIndex((v, n) => v !== y[n])
    return i < 0 ? 0 : x[i] - y[i]
  })[0]
}

const ORDER = ['TR', 'CM', 'FX', 'FN', 'IN']
const cellOrder = (name) => ORDER.indexOf(name.slice(0, 2)) * 10 + Number(name.slice(2))

// 목적마다 자기 한도 하나만 본다. FIFO는 검사 안 함. 한도는 화면에서만 쓰고 백엔드로 보내지 않는다.
export function failedLimits(key, kpi, limits) {
  if (key === 'MAKESPAN' && toMin(kpi.lastCompleteAt) > toMin(limits.latestCompleteAt)) return ['latestCompleteAt']
  if (key === 'SLACK' && kpi.minSlackSec != null && kpi.minSlackSec < limits.minSlackMin * 60) return ['minSlackMin']
  if (key === 'SETUP' && kpi.setupCount > limits.maxSetupCount) return ['maxSetupCount']
  if (key === 'BALANCE' && kpi.cellUtilSpreadPct > limits.maxCellUtilSpreadPct) return ['maxCellUtilSpreadPct']
  return []
}
