// 백엔드가 아직 없을 때 쓰는 가짜 응답. 계산·배포는 새 전략 계약(CELLO-46/163, docs/11) 모양, 나머지는 docs/05 v0.8 모양.
import {
  CELLS, CELL_TYPE_INFO, CELL_TYPES, CELL_UTIL, KPI, LABELS, LEAD_MIN, LINES, LINE_FORECAST, LINE_ORDER, MODELS,
  OPERATION, OPTION_ADD, PLAN_DATE, RUNS, RUN_CELL_UTIL,
} from './mockData.js'
import { DEFAULT_RULE_VERSION, RULE_VERSIONS } from './strategy.js'


const toMin = (hhmm) => Number(hhmm.slice(0, 2)) * 60 + Number(hhmm.slice(3, 5))
const hm = (min) => `${String(Math.floor(min / 60)).padStart(2, '0')}:${String(Math.round(min % 60)).padStart(2, '0')}`
const cellId = (code) => `${code.slice(0, 2)}-0${code.slice(2)}` // TR1 → TR-01 (§10 cellId)

function apiError(status, code, message) {
  return Object.assign(new Error(message), { status, code })
}

// 목업 서버 상태. 처음은 12/15 생산성 최대 안이 배포돼 운영 중인 아침 10시.
let calcSeq = 3
let lastCalc = null
let masterVersion = 3
let master = freshMaster()
const STRATEGIES = ['FIFO', 'MAKESPAN', 'SLACK', 'SETUP', 'BALANCE']
const firstDeployment = () => ({ deploymentId: 'DP-20261215-001', calcId: 'CALC-20261215-003', ...strategyOf('MAKESPAN'), planDate: PLAN_DATE, deployedAt: '2026-12-15T05:41:00+09:00', deployedBy: '김관리', method: 'MANUAL' })
let deployment = firstDeployment()
let operation = { operationId: 'OP-20261215-001', runId: 'R-20261215-010', deploymentId: deployment.deploymentId, status: 'RUNNING' }
let lastState = null // 운영이 없을 때 IDLE 이유
let scheduleRules = null // 스케줄에서 기억한 조건

export function resetMock() {
  calcSeq = 3
  lastCalc = null
  masterVersion = 3
  master = freshMaster()
  deployment = firstDeployment()
  operation = { operationId: 'OP-20261215-001', runId: 'R-20261215-010', deploymentId: deployment.deploymentId, status: 'RUNNING' }
  lastState = null
  scheduleRules = null
}

function freshMaster() {
  return {
    models: MODELS.map(([model, name, powertrain]) => ({ model, name, powertrain, processFlow: CELL_TYPES, options: ['ADAS', 'SUNROOF', 'SEAT'] })),
    stdTimes: {
      base: MODELS.flatMap(([model, , , mins]) => CELL_TYPES.map((cellType, i) => ({ model, cellType, sec: mins[i] * 60 }))),
      optionAdd: OPTION_ADD.map((o) => ({ ...o })),
    },
    cellTypes: CELL_TYPE_INFO.map((c) => ({ ...c, defaultBuffer: 3, setup: { ...c.setup } })),
    operation: structuredClone(OPERATION),
  }
}

const CALC_CELL = { TR: 'TRIM', CM: 'MRG', FX: 'FLEX', FN: 'FINAL', IN: 'INSP' }
function strategyOf(strategyId, params = {}, ruleSetVersion = DEFAULT_RULE_VERSION) {
  return { strategyId, ruleSetVersion, params, requiredOrderIds: [] }
}

// 계산기 KPI 이름(docs/11 §5)으로 만든 예상 KPI. 값은 화면 견본(KPI 표)에서 거꾸로 만든다.
function calcKpi(id) {
  const k = KPI[id]
  return {
    vehicles: 60, completed: 60, finished: true, makespanSec: (toMin(k.lastCompleteAt) - 360) * 60, minSlackSec: k.minSlackSec,
    lateCount: k.overLimitCount, totalTardinessSec: k.overtimeSec * k.overLimitCount / 2, setupTotalSec: k.setupSec, setupCount: k.setupCount, completedWithin16h: 60 - k.overLimitCount,
    cellUtilSpreadPct: k.cellUtilSpreadPct, computeMillis: 84,
    cellUtil: Object.fromEntries(CELLS.map((c, i) => [`${CALC_CELL[c.slice(0, 2)]}-0${c.slice(2)}`, CELL_UTIL[id][i] / 100])),
  }
}

// 늦는 안은 뒤쪽 두 주문이 늦는다고 본다
function lateOrders(id) {
  const { overLimitCount: n, overtimeSec } = KPI[id]
  return n ? [{ lineId: 'SO-24121509', vehicles: 4, maxLateSec: overtimeSec }, { lineId: 'SO-24121506', vehicles: n - 4, maxLateSec: overtimeSec / 2 }] : []
}
function requiredOf(id, orderIds) {
  const items = orderIds.map((orderId) => ({ orderId, tardinessSec: lateOrders(id).find((l) => l.lineId === orderId)?.maxLateSec ?? 0 })).map((i) => ({ ...i, status: i.tardinessSec ? 'LATE_NOT_PROVEN_IMPOSSIBLE' : 'MET' }))
  const late = items.filter((i) => i.tardinessSec)
  return { status: late.length ? 'BEST_FOUND_NOT_PROVEN' : 'ALL_REQUIRED_MET', lateCount: late.length, totalTardinessSec: late.reduce((s, i) => s + i.tardinessSec, 0), items }
}

// 목표값 판정(docs/CELLO_MES_GOALS_CONTRACT.md). 가짜 KPI는 목표를 바꿔도 그대로다
function goalsOf(id, limits) {
  const k = calcKpi(id)
  const actual = { latestCompleteAt: KPI[id].lastCompleteAt, minSlackMin: k.minSlackSec / 60, maxSetupCount: k.setupCount, maxCellUtilSpreadPct: k.cellUtilSpreadPct }
  const details = Object.entries(limits).map(([key, target]) => {
    const over = key === 'latestCompleteAt' ? toMin(actual[key]) - toMin(target) : key === 'minSlackMin' ? target - actual[key] : actual[key] - target
    return { key, target, actual: actual[key], met: over <= 0, gap: Math.max(0, over), unit: { maxSetupCount: 'count', maxCellUtilSpreadPct: '%p' }[key] ?? 'min' }
  })
  return { status: !details.length ? 'NOT_SET' : details.every((d) => d.met) ? 'ALL_MET' : 'NOT_MET', score: details.reduce((s, d) => s + d.gap / (d.unit === 'min' ? 10 : 1), 0), details }
}

// POST /production-plans/{d}/calculations: { strategies: [{ strategyId, ruleSetVersion?, params? }], requiredOrderIds, limits? }
export function calculate(body = {}) {
  const asked = body.strategies?.length ? body.strategies : STRATEGIES.map((id) => ({ strategyId: id }))
  const ids = asked.map((x) => x.strategyId)
  if (ids.some((id) => !STRATEGIES.includes(id)) || new Set(ids).size !== ids.length) throw apiError(400, 'VALIDATION_FAILED', '전략 ID가 없거나 중복되었습니다')
  const badVersion = asked.find((x) => x.ruleSetVersion && !RULE_VERSIONS.some((v) => v.value === x.ruleSetVersion))
  if (badVersion) throw apiError(400, 'VALIDATION_FAILED', `규칙 버전이 다릅니다: ${badVersion.ruleSetVersion}`)
  // 가짜 KPI는 규칙 버전에 따라 달라지지 않는다. 버전별 차이는 실제 계산기에서만 볼 수 있다.
  const rows = asked.map((x) => ({ ...strategyOf(x.strategyId, x.params ?? {}, x.ruleSetVersion), requiredOrderIds: body.requiredOrderIds ?? [], status: 'OK', kpi: calcKpi(x.strategyId), late: lateOrders(x.strategyId), ...(body.requiredOrderIds?.length && { required: requiredOf(x.strategyId, body.requiredOrderIds) }), violations: [], goalEvaluation: goalsOf(x.strategyId, body.limits ?? {}) }))
  lastCalc = {
    calcId: `CALC-20261215-${String(calcSeq++).padStart(3, '0')}`, planDate: PLAN_DATE, calculatedAt: '2026-12-15T04:30:00+09:00', outdated: false,
    basis: { masterVersion, planRevision: 1, vehicles: 60 }, rows,
  }
  return lastCalc
}

// 지난 운영 실행의 차량 견본(통계·계획 vs 실적용). 투입 순서는 그날 전략으로 Unreal이 정한 결과라고 본다.
function sampleVehicles(key) {
  const order = LINE_ORDER[key].map((n) => LINES[n - 1])
  const cars = order.flatMap((l) => Array.from({ length: l.qty }, (_, k) => ({ line: l, seq: k + 1 })))
  const end = toMin(KPI[key].lastCompleteAt)
  const lead = LEAD_MIN[key]
  const gap = (end - lead - 360) / (cars.length - 1)
  return cars.map(({ line, seq }, i) => {
    const release = Math.round(360 + i * gap)
    const done = Math.round(release + lead + (i - cars.length + 1) * (key === 'FIFO' ? 1.2 : 0.3))
    return { vehicleId: `${line.lineId}-${String(seq).padStart(2, '0')}`, lineId: line.lineId, model: line.model, plannedCompleteAt: hm(done) }
  })
}

// 12/15 = 오늘(D1). 12/12~14는 다 끝난 지난 날, 그 밖의 날짜는 받은 계획이 없다.
function linesResponse(planDate) {
  const past = planDate < PLAN_DATE && planDate >= '2026-12-12'
  if (planDate !== PLAN_DATE && !past) throw apiError(404, 'PLAN_NOT_FOUND', `${planDate} 생산계획을 아직 받지 않았어요`)
  const items = LINES.map((l) => {
    const [forecast, plan] = LINE_FORECAST[l.lineId]
    return past
      ? { ...l, planDate, status: 'DONE', progress: { completed: l.qty, total: l.qty }, forecastCompleteAt: plan, planCompleteAt: plan }
      : { ...l, forecastCompleteAt: forecast, planCompleteAt: plan }
  })
  const completed = items.reduce((s, l) => s + l.progress.completed, 0)
  return {
    planDate, revision: 1, receivedAt: `${planDate}T00:00:00+09:00`, items,
    total: { lines: items.length, vehicles: items.reduce((s, l) => s + l.qty, 0), completed },
    forecast: past ? { lastCompleteAt: '21:05', planLastCompleteAt: '21:05', planOverLimitCount: 0, overLimitCount: 0 } : { lastCompleteAt: '21:20', planLastCompleteAt: '20:35', planOverLimitCount: 0, overLimitCount: 0 },
  }
}

function operationState() {
  if (operation) return { state: operation.status, reason: null }
  if (deployment) return { state: 'IDLE', reason: 'READY' }
  return { state: 'IDLE', reason: lastState ?? 'NO_DEPLOYED_PLAN' }
}

// TR1 TR2 TR3 CM1 CM2 FX1 FX2 FX3 FN1 FN2 IN1 IN2 (목업 대시보드와 같은 상태)
const STATES = ['WORKING', 'IDLE', 'BLOCKED', 'WORKING', 'WORKING', 'WORKING', 'WORKING', 'WORKING', 'WORKING', 'IDLE', 'WORKING', 'WORKING']
const QUEUE = [0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 0, 0]

function summary() {
  return {
    pipeline: { planDate: PLAN_DATE, planVehicles: 60, lastCalc: { calcId: lastCalc?.calcId ?? 'CALC-20261215-003', outdated: lastCalc?.outdated ?? false }, deployment },
    operationState: operationState(),
    operation: operation && {
      operationId: operation.operationId, runId: operation.runId, status: operation.status, t: 14400, startAt: '2026-12-15T06:00:00+09:00', speed: 10, agvActive: 11, agvCount: 12,
      lastReportAt: new Date().toISOString(),
      progress: { completed: 26, inProgress: 9, waiting: 25, total: 60 },
      forecast: { lastCompleteAt: '21:20', planLastCompleteAt: '20:35', planOverLimitCount: 0, overLimitCount: 0 },
      dueRisk: [{ vehicleId: 'SO-24121506-01', dueAt: '2026-12-15T22:00:00+09:00', expectedLateSec: 0, behindPlanSec: 2700 }],
      cells: CELLS.map((c, i) => ({ cellId: cellId(c), state: STATES[i], queue: QUEUE[i], util: RUN_CELL_UTIL['R-20261215-010'][i] / 100, vehicleId: STATES[i] === 'IDLE' ? null : `SO-2412150${5 + (i % 2)}-0${1 + (i % 7)}`, remainingSec: STATES[i] === 'IDLE' ? 0 : 300 + i * 70 })),
      cellCounts: { working: 8, setup: 1, blocked: 1, idle: 2 },
      cellUtilAvg: 0.81, bottleneckCell: 'CM-01',
    },
    nearestDue: { lineId: 'SO-24121506', dueAt: '2026-12-15T22:00:00+09:00' },
  }
}

const PVA_CAUSES = [
  [{ kind: 'queue', cellId: 'CM-01', sec: 1500 }, { kind: 'agvBlock', sec: 900 }],
  [{ kind: 'agvBlock', sec: 1200 }, { kind: 'setup', cellId: 'CM-02', sec: 300 }],
  [{ kind: 'queue', cellId: 'FX-02', sec: 900 }],
  [{ kind: 'cellBlock', cellId: 'FX-02', sec: 240 }, { kind: 'agvBlock', sec: 420 }],
]
function planVsActual(runId, limit) {
  const run = RUNS.find((r) => r[0] === runId)
  if (!run) throw apiError(404, 'RUN_NOT_FOUND', '실행을 찾을 수 없어요')
  const vehicles = sampleVehicles(run[2])
  return vehicles.slice(0, run[7]).map((v, i) => {
    const causes = PVA_CAUSES[i % 4]
    const explained = causes.reduce((a, c) => a + c.sec, 0)
    const diffSec = explained + (i % 3) * 120
    const plan = toMin(v.plannedCompleteAt) * 60 - 6 * 3600
    return { vehicleId: v.vehicleId, model: v.model, planCompleteT: plan, actualCompleteT: plan + diffSec, diffSec, causes, unexplainedSec: diffSec - explained }
  }).sort((a, b) => b.diffSec - a.diffSec).slice(0, limit)
}

// 비교 화면 견본: 차 8대가 공정마다 셀 두 개를 번갈아 쓴다. inout = 셀에 드나드는 시간(실제에만 있음)
function sampleEvents(runId, inout) {
  const run = RUNS.find((r) => r[0] === runId)
  if (!run) throw apiError(404, 'RUN_NOT_FOUND', '실행을 찾을 수 없어요')
  const events = []
  const free = {}
  sampleVehicles(run[2]).slice(0, 8).forEach(({ vehicleId }, i) => {
    let t = 0
    events.push({ t, kind: 'vehicle.released', vehicleId })
    for (const [type, work] of [['TRIM', 1800], ['MRG', 1680], ['FLEX', 1200], ['FINAL', 1440], ['INSP', 1080]]) {
      const cellId = `${type}-0${(i % 2) + 1}`
      const arrive = t + 60
      const start = Math.max(arrive, free[cellId] ?? 0)
      t = free[cellId] = start + work + (type === 'MRG' ? inout * 3 : inout)
      events.push({ t: arrive, kind: 'agv.arrive', vehicleId, cellId, rule: run[2] }, { t: start, kind: 'vehicle.cellIn', vehicleId, cellId, durationSec: work }, { t, kind: 'vehicle.cellOut', vehicleId, cellId })
    }
  })
  return inout && run[6] !== 'COMPLETED' ? events.filter((e) => e.t <= 2 * 3600) : events
}

function statsRun([runId, planDate, key, method, by, at, status, completed, actualLast, planLast, overCount, overSec]) {
  return {
    runId, type: 'operation', planDate, plan: { lines: 10, vehicles: 60 }, status, completed,
    deployment: { strategyId: key, label: LABELS[key], method, deployedBy: by, deployedAt: `${planDate}T${at}:00+09:00` },
    planLastCompleteAt: planLast ?? KPI[key].lastCompleteAt, actualLastCompleteAt: actualLast,
    overLimitCount: overCount, overtimeSec: overSec, requiredOrderIds: [], approvedLateCount: null,
    kpi: { expected: calcKpi(key), executed: actualLast && { ...calcKpi(key), makespanSec: (toMin(actualLast) - 360) * 60, completedWithin16h: 60 - overCount, lateCount: overCount, minSlackSec: (22 * 60 - toMin(actualLast)) * 60, setupCount: KPI[key].setupCount + 2, setupTotalSec: KPI[key].setupSec + 780, cellUtilSpreadPct: KPI[key].cellUtilSpreadPct + 1.6 } },
  }
}

function query(path) {
  return Object.fromEntries(new URLSearchParams(path.split('?')[1] ?? ''))
}

function masterPut(section, body, path) {
  if (query(path).dryRun === 'true') return { affected: { calculations: lastCalc ? 1 : 0, deployments: deployment ? 1 : 0 } }
  if (section === 'std-times') master.stdTimes = body
  if (section === 'cell-types') master.cellTypes = body
  if (section === 'operation') master.operation = body
  masterVersion += 1
  if (lastCalc) lastCalc.outdated = true
  return { masterVersion, savedAt: new Date().toISOString(), affected: { calculations: lastCalc ? 1 : 0, deployments: deployment ? 1 : 0 } }
}

const routes = [
  ['GET', /^\/production-plans\/([\d-]+)$/, ([d]) => linesResponse(d)],
  ['GET', /^\/production-plans\/([\d-]+)\/lines\/([\w-]+)$/, ([d, id]) => {
    const line = linesResponse(d).items.find((l) => l.lineId === id)
    if (!line) throw apiError(404, 'LINE_NOT_FOUND', '계획 줄을 찾을 수 없어요')
    const vehicles = Array.from({ length: line.qty }, (_, k) => ({
      vehicleId: `${id}-${String(k + 1).padStart(2, '0')}`,
      state: k < line.progress.completed ? 'DONE' : k < line.progress.completed + 2 && line.status === 'IN_PRODUCTION' ? 'IN_PROGRESS' : 'WAITING',
    }))
    return { ...line, vehicles }
  }],
  ['POST', /^\/production-plans\/import$/, () => ({ planDate: PLAN_DATE, lines: 10, vehicles: 60, revision: 1, errors: [] })],
  ['POST', /^\/production-plans\/[\d-]+\/calculations$/, (_, body) => calculate(body)],
  ['GET', /^\/calculations\/latest$/, () => lastCalc ?? calculate()],
  // 배포: 투입 순서 대신 전략 ID·파라미터를 확정한다(Unreal은 이 전략으로 실행)
  ['POST', /^\/production-plans\/([\d-]+)\/deployments$/, ([planDate], body) => {
    if (operation) throw apiError(409, 'INVALID_STATE', '오늘 운영이 이미 시작돼서 배포를 바꿀 수 없어요')
    if (!lastCalc || body.calcId !== lastCalc.calcId) throw apiError(409, 'INVALID_STATE', '최신 계산 결과에서만 배포할 수 있어요')
    if (lastCalc.outdated) throw apiError(409, 'OUTDATED', '계산 뒤에 계획이나 기준정보가 바뀌었어요')
    const row = lastCalc.rows.find((r) => r.strategyId === body.strategyId)
    if (!row) throw apiError(400, 'VALIDATION_FAILED', '계산에 없는 전략이에요')
    if (row.kpi.lateCount && !body.approved) throw apiError(409, 'APPROVAL_REQUIRED', `납기에 늦는 차가 ${row.kpi.lateCount}대 있어서 승인이 필요해요`)
    deployment = { deploymentId: `DP-20261215-00${deployment ? 2 : 1}`, calcId: body.calcId, ...strategyOf(body.strategyId, body.params ?? {}, body.ruleSetVersion), requiredOrderIds: body.requiredOrderIds ?? [], planDate, deployedAt: new Date().toISOString(), deployedBy: '김관리', method: 'MANUAL', approvedLateCount: row.kpi.lateCount || null }
    return deployment
  }],
  ['GET', /^\/deployments$/, () => (deployment ? [deployment] : [])],
  ['POST', /^\/previews$/, (_, body) => {
    if (operation) throw apiError(409, 'BUSY', 'Unreal이 운영 실행 중이라 미리보기를 할 수 없어요')
    if (!KPI[body.strategyId]) throw apiError(400, 'VALIDATION_FAILED', '전략 ID가 없어요')
    const est = toMin(KPI[body.strategyId].lastCompleteAt)
    return { previewId: 'PV-20261215-001', runId: 'R-20261215-009', status: 'RUNNING', live: { t: 0, estLastCompleteAt: hm(est), projectedLastCompleteAt: hm(est + 8), agvWaitSec: 960 } }
  }],
  ['POST', /^\/operations$/, (_, body) => {
    if (!deployment || deployment.deploymentId !== body.deploymentId) throw apiError(409, 'INVALID_STATE', '배포된 안만 운영할 수 있어요')
    if (operation) throw apiError(409, 'BUSY', '이미 운영 중이에요')
    operation = { operationId: 'OP-20261215-002', runId: 'R-20261215-011', deploymentId: body.deploymentId, status: 'RUNNING' }
    return operation
  }],
  ['GET', /^\/operations\/current$/, () => ({ ...operationState(), operation })],
  ['GET', /^\/operations\/([\w-]+)\/stop-preview$/, () => ({ notCompleted: 34, lines: 6 })],
  ['POST', /^\/operations\/([\w-]+)\/stop$/, () => {
    if (!operation) throw apiError(409, 'INVALID_STATE', '운영 중이 아니에요')
    operation = null
    deployment = null
    lastState = 'LAST_STOPPED'
    return { status: 'STOPPED', notCompleted: 34 }
  }],
  ['GET', /^\/dashboard\/summary$/, () => summary()],
  ['GET', /^\/dashboard\/alerts$/, () => [
    { id: 'AL-3', kind: 'behindPlan', at: '10:02', text: 'SO-24121506 계획보다 45분 늦어요 · 8대 · CM1 앞 대기', lineId: 'SO-24121506' },
    { id: 'AL-2', kind: 'cellBlock', at: '09:40', text: 'FX2 블로킹 4분 · 다음 버퍼 꽉 참' },
    { id: 'AL-1', kind: 'agvBlock', at: '08:15', text: 'AGV 정체 3분 · 입고 앞 통로' },
  ]],
  ['GET', /^\/runs\/([\w-]+)\/plan-vs-actual$/, ([id], _, path) => planVsActual(id, Number(query(path).limit ?? 20))],
  // 기준정보 (§3)
  // 바뀐 항목을 한 번에 저장
  ['PUT', /^\/master$/, (_, { newModel, ...changes }) => {
    if (newModel && master.models.some((m) => m.model === newModel.model)) throw apiError(409, 'INVALID_STATE', `이미 있는 차종: ${newModel.model}`)
    if (newModel) master.models.push({ options: ['ADAS', 'SUNROOF', 'SEAT'], ...newModel })
    Object.assign(master, changes)
    masterVersion += 1
    if (lastCalc) lastCalc.outdated = true
    return { masterVersion, savedAt: new Date().toISOString() }
  }],
  ['GET', /^\/master\/models$/, () => master.models],
  ['POST', /^\/master\/models$/, (_, body) => {
    if (!/^[A-Z]$/.test(body?.model ?? '')) throw apiError(400, 'VALIDATION', '차종 코드는 영문 대문자 한 글자예요')
    if (master.models.some((m) => m.model === body.model)) throw apiError(409, 'DUPLICATE', `차종 ${body.model}이 이미 있어요`)
    const model = { model: body.model, name: body.name, powertrain: body.powertrain, processFlow: CELL_TYPES, options: ['ADAS', 'SUNROOF', 'SEAT'] }
    master.models.push(model)
    masterVersion += 1
    return model
  }],
  ['GET', /^\/master\/std-times$/, () => master.stdTimes],
  ['PUT', /^\/master\/std-times$/, (_, body, path) => masterPut('std-times', body, path)],
  ['GET', /^\/master\/cell-types$/, () => master.cellTypes],
  ['PUT', /^\/master\/cell-types$/, (_, body, path) => masterPut('cell-types', body, path)],
  ['GET', /^\/master\/operation$/, () => master.operation],
  ['PUT', /^\/master\/operation$/, (_, body, path) => masterPut('operation', body, path)],
  ['GET', /^\/master\/version$/, () => ({ masterVersion, savedAt: '2026-12-14T17:20:00+09:00', savedBy: '하연' })],
  // 스케줄 조건 기억하기
  ['GET', /^\/schedule-rules$/, () => {
    if (!scheduleRules) throw apiError(404, 'SCHEDULE_RULES_NOT_FOUND', '저장된 스케줄 조건이 없어요')
    return scheduleRules
  }],
  ['PUT', /^\/schedule-rules$/, (_, body) => { scheduleRules = body; return body }],
  ['DELETE', /^\/schedule-rules$/, () => { scheduleRules = null; return null }],
  // 통계 (§11)
  ['GET', /^\/runs\/([\w-]+)\/plan-events$/, ([id]) => ({ runId: id, events: sampleEvents(id, 0) })],
  ['GET', /^\/runs\/([\w-]+)\/actuals$/, ([id]) => [{ seq: 1, events: sampleEvents(id, 30) }]],
  ['GET', /^\/stats\/runs$/, (_, __, path) => (query(path).type === 'preview' ? RUNS.filter((r) => r[6] === 'COMPLETED').map((r) => ({ ...statsRun(r), type: 'preview' })) : RUNS.map(statsRun))],
  ['GET', /^\/stats\/estimate-accuracy$/, () => RUNS.filter((r) => r[6] === 'COMPLETED' || r[6] === 'STOPPED').map((r) => ({
    runId: r[0], planDate: r[1], status: r[6], completeDiffMin: r[8] ? toMin(r[8]) - toMin(r[9]) : null, lateCountDiff: r[10], vehicleCompleteDiffAvgMin: r[8] ? Math.round((toMin(r[8]) - toMin(r[9])) * 0.6) : null,
  }))],
  ['GET', /^\/stats\/cell-util$/, (_, __, path) => {
    const run = RUNS.find((r) => r[1] === query(path).from) ?? RUNS[0] // 하루 1회 운영이라 from=to=생산일이면 실행 하나
    return { cells: CELLS.map((c, i) => ({ cellId: cellId(c), planUtil: CELL_UTIL[run[2]][i] / 100, actualUtil: RUN_CELL_UTIL[run[0]][i] / 100 })) }
  }],
  ['GET', /^\/stats\/lead-time$/, (_, __, path) => {
    const run = RUNS.find((r) => r[1] === query(path).from) ?? RUNS[0] // 하루 1회 운영이라 from=to=생산일이면 실행 하나
    const done = sampleVehicles(run[2]).slice(0, run[7])
    const models = [...new Set(done.map((v) => v.model))].sort()
    return models.map((model, i) => ({ model, count: done.filter((v) => v.model === model).length, planMin: LEAD_MIN[run[2]] - 10 + i * 4, actualMin: LEAD_MIN[run[2]] + i * 5 }))
  }],
]

export function mockFetch(method, path, body) {
  const url = path.split('?')[0]
  for (const [m, re, fn] of routes) {
    const hit = m === method && url.match(re)
    if (hit) return fn(hit.slice(1), body, path)
  }
  throw apiError(404, 'NOT_FOUND', `목업에 없는 요청: ${method} ${url}`)
}
