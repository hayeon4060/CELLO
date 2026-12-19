// 백엔드가 아직 없을 때 쓰는 가짜 응답. 모양은 docs/05 API 명세서 v0.8을 그대로 따른다.
import { CELLS, CELL_UTIL, KPI, LABELS, LEAD_MIN, LINES, LINE_FORECAST, LINE_ORDER, OBJECTIVES, PLAN_DATE } from './mockData.js'

export const DEFAULT_LIMITS = { latestCompleteAt: '21:30', minSlackMin: 60, maxSetupCount: 25, maxCellUtilSpreadPct: 10 }

const toMin = (hhmm) => Number(hhmm.slice(0, 2)) * 60 + Number(hhmm.slice(3, 5))
const hm = (min) => `${String(Math.floor(min / 60)).padStart(2, '0')}:${String(Math.round(min % 60)).padStart(2, '0')}`

// 목적마다 자기 한도 하나만 본다 (§5.1). FIFO는 검사 안 함.
export function failedLimits(key, kpi, limits) {
  if (key === 'MAKESPAN' && toMin(kpi.lastCompleteAt) > toMin(limits.latestCompleteAt)) return ['latestCompleteAt']
  if (key === 'SLACK' && kpi.minSlackSec < limits.minSlackMin * 60) return ['minSlackMin']
  if (key === 'SETUP' && kpi.setupCount > limits.maxSetupCount) return ['maxSetupCount']
  if (key === 'BALANCE' && kpi.cellUtilSpreadPct > limits.maxCellUtilSpreadPct) return ['maxCellUtilSpreadPct']
  return []
}

let calcSeq = 3
let lastCalc = null
let deployment = null

export function calculate(body = {}) {
  const objectives = body.objectives ?? OBJECTIVES
  const limits = { ...DEFAULT_LIMITS, ...body.limits }
  const calcId = `CALC-20261215-${String(calcSeq++).padStart(3, '0')}`
  const rows = ['FIFO', ...OBJECTIVES.filter((k) => objectives.includes(k))].map((key) => {
    const failed = key === 'FIFO' ? [] : failedLimits(key, KPI[key], limits)
    return {
      key, label: LABELS[key], scheduleId: `S-${calcId.slice(5)}-${key}`, status: failed.length ? 'LIMIT_FAILED' : 'OK',
      ...(failed.length && { failed }), ...(key === 'MAKESPAN' && { isDefault: true }), kpi: KPI[key],
    }
  })
  lastCalc = {
    calcId, planDate: PLAN_DATE, calculatedAt: '2026-12-15T04:30:00+09:00', elapsedMs: 420,
    basis: { masterVersion: 3, planRevision: 1, vehicles: 60 }, objectives, limits, rows,
  }
  return lastCalc
}

const keyOf = (scheduleId) => scheduleId.split('-').pop()

function schedule(scheduleId) {
  const key = keyOf(scheduleId)
  if (!KPI[key]) throw notFound('SCHEDULE_NOT_FOUND', '스케줄을 찾을 수 없어요')
  const order = LINE_ORDER[key].map((n) => LINES[n - 1])
  const cars = order.flatMap((l) => Array.from({ length: l.qty }, (_, k) => ({ line: l, seq: k + 1 })))
  const end = toMin(KPI[key].lastCompleteAt)
  const lead = LEAD_MIN[key]
  const gap = (end - lead - 360) / (cars.length - 1)
  const vehicles = cars.map(({ line, seq }, i) => {
    const release = Math.round(360 + i * gap)
    const done = Math.round(release + lead + (i - cars.length + 1) * (key === 'FIFO' ? 1.2 : 0.3))
    return {
      vehicleId: `${line.lineId}-${String(seq).padStart(2, '0')}`, lineId: line.lineId, model: line.model, options: line.options,
      releaseSeq: i + 1, releaseAt: hm(release), plannedCompleteAt: hm(done), overLimit: done > 22 * 60,
    }
  })
  return {
    scheduleId, key, label: LABELS[key], kpi: KPI[key], lineOrder: order.map((l) => l.lineId),
    cellUtil: Object.fromEntries(CELLS.map((c, i) => [c, CELL_UTIL[key][i] / 100])), vehicles,
  }
}

function linesResponse() {
  const items = LINES.map((l) => ({ ...l, forecastCompleteAt: LINE_FORECAST[l.lineId][0], planCompleteAt: LINE_FORECAST[l.lineId][1] }))
  const completed = items.reduce((s, l) => s + l.progress.completed, 0)
  return {
    planDate: PLAN_DATE, revision: 1, receivedAt: '2026-12-15T00:00:00+09:00', items,
    total: { lines: items.length, vehicles: items.reduce((s, l) => s + l.qty, 0), completed },
    forecast: { lastCompleteAt: '21:20', planLastCompleteAt: '20:35', overLimitCount: 0 },
  }
}

function notFound(code, message) {
  return Object.assign(new Error(message), { status: 404, code })
}

const routes = [
  ['GET', /^\/production-plans\/([\d-]+)$/, () => linesResponse()],
  ['GET', /^\/production-plans\/[\d-]+\/lines\/([\w-]+)$/, ([id]) => {
    const line = LINES.find((l) => l.lineId === id)
    if (!line) throw notFound('LINE_NOT_FOUND', '계획 줄을 찾을 수 없어요')
    const vehicles = Array.from({ length: line.qty }, (_, k) => ({
      vehicleId: `${id}-${String(k + 1).padStart(2, '0')}`,
      state: k < line.progress.completed ? 'DONE' : k < line.progress.completed + 2 && line.status === 'IN_PRODUCTION' ? 'IN_PROGRESS' : 'WAITING',
    }))
    return { ...line, forecastCompleteAt: LINE_FORECAST[id][0], planCompleteAt: LINE_FORECAST[id][1], vehicles }
  }],
  ['POST', /^\/production-plans\/import$/, () => ({ planDate: PLAN_DATE, lines: 10, vehicles: 60, revision: 1, errors: [] })],
  ['POST', /^\/production-plans\/[\d-]+\/calculations$/, (_, body) => calculate(body)],
  ['GET', /^\/calculations\/latest$/, () => lastCalc ?? calculate()],
  ['GET', /^\/schedules\/([\w-]+)$/, ([id]) => schedule(id)],
  ['GET', /^\/schedules\/([\w-]+)\/deploy-preview$/, ([id]) => {
    const s = schedule(id)
    return { scheduleId: id, label: s.label, vehicles: s.vehicles.length, overLimitCount: s.kpi.overLimitCount, overtimeSec: s.kpi.overtimeSec, masterVersion: 3, outdated: false }
  }],
  ['POST', /^\/schedules\/([\w-]+)\/deploy$/, ([id]) => {
    deployment = { deploymentId: 'DP-20261215-001', scheduleId: id, label: LABELS[keyOf(id)], planDate: PLAN_DATE, deployedAt: '2026-12-15T05:41:00+09:00', deployedBy: '김관리', method: 'MANUAL' }
    return deployment
  }],
  ['GET', /^\/deployments$/, () => (deployment ? [deployment] : [])],
  ['POST', /^\/previews$/, (_, body) => {
    const key = keyOf(body.scheduleId)
    const est = toMin(KPI[key].lastCompleteAt)
    return { previewId: 'PV-20261215-001', runId: 'R-20261215-009', status: 'RUNNING', live: { t: 0, estLastCompleteAt: hm(est), projectedLastCompleteAt: hm(est + 8), agvWaitSec: 960 } }
  }],
  ['GET', /^\/dashboard\/summary$/, () => ({
    pipeline: { planDate: PLAN_DATE, planVehicles: 60, lastCalc: { calcId: lastCalc?.calcId ?? 'CALC-20261215-003', outdated: false }, deployment: deployment ?? { scheduleId: 'S-20261215-003-MAKESPAN', label: '생산성 최대', method: 'MANUAL', deployedAt: '2026-12-15T05:41:00+09:00' } },
    operationState: { state: 'RUNNING', reason: null },
    operation: {
      operationId: 'OP-20261215-001', runId: 'R-20261215-010', status: 'RUNNING', t: 14400, startAt: '2026-12-15T06:00:00+09:00', speed: 10, agvActive: 11, agvCount: 12,
      progress: { completed: 26, inProgress: 9, waiting: 25, total: 60 },
      forecast: { lastCompleteAt: '21:20', planLastCompleteAt: '20:35', overLimitCount: 0 },
      cellUtilAvg: 0.81, bottleneckCell: 'CM1',
    },
  })],
  ['GET', /^\/dashboard\/alerts$/, () => [
    { id: 'AL-3', kind: 'behindPlan', at: '10:02', text: 'SO-24121506 계획보다 45분 늦어요 · 8대 · CM1 앞 대기', lineId: 'SO-24121506' },
    { id: 'AL-2', kind: 'cellBlock', at: '09:40', text: 'FX2 블로킹 4분 · 다음 버퍼 꽉 참' },
    { id: 'AL-1', kind: 'agvBlock', at: '08:15', text: 'AGV 정체 3분 · 입고 앞 통로' },
  ]],
  ['POST', /^\/operations\/([\w-]+)\/stop$/, () => ({ status: 'STOPPED', notCompleted: 34 })],
]

export function mockFetch(method, path, body) {
  const url = path.split('?')[0]
  for (const [m, re, fn] of routes) {
    const hit = m === method && url.match(re)
    if (hit) return fn(hit.slice(1), body)
  }
  throw notFound('NOT_FOUND', `목업에 없는 요청: ${method} ${url}`)
}
