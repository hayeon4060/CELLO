// 백엔드 예상 사건(plan-events)과 Unreal 실제 사건(actuals)을 비교한다. 화면은 components/PlanCompare.jsx.
// 시각은 모두 06:00부터 흐른 초. 셀 id는 계산기·Unreal 모양(TRIM-01) 그대로 둔다.
const LATE_SEC = 60 // 이만큼 어긋나면 "달라졌다"고 본다
const stage = (cellId) => cellId.split('-')[0]

/** actuals 응답(묶음 목록) → 사건 목록 */
export const flattenActuals = (batches) => batches.flatMap((b) => b.events ?? [])

/** 사건 목록 → 차가 셀에서 한 작업 하나씩 { vehicleId, cellId, arrive, setup, in, out, work }. 들어간 순서대로 */
export function toOps(events) {
  const ops = new Map()
  const released = new Map()
  const agvOf = new Map() // 차 → 싣고 다닌 AGV
  const rules = new Set()
  for (const e of events) {
    if (e.rule) rules.add(e.rule)
    if (e.kind === 'vehicle.released') { released.set(e.vehicleId, e.t); agvOf.set(e.vehicleId, e.agvId) }
    if (!e.vehicleId || !e.cellId) continue
    const key = `${e.vehicleId}|${e.cellId}`
    if (!ops.has(key)) ops.set(key, { vehicleId: e.vehicleId, cellId: e.cellId, setup: 0 })
    const op = ops.get(key)
    if (e.kind === 'agv.arrive') op.arrive = e.t
    if (e.kind === 'vehicle.setup') op.setup = e.durationSec
    if (e.kind === 'vehicle.cellIn') { op.in = e.t; op.work = e.durationSec }
    if (e.kind === 'vehicle.cellOut') op.out = e.t
  }
  // end = 마지막 사건 시각. 중지한 실행의 안 끝난 작업은 여기까지만 그린다
  return { released, agvOf, rules: [...rules], end: events.reduce((m, e) => Math.max(m, e.t), 0), ops: [...ops.values()].filter((o) => o.in != null).sort((a, b) => a.in - b.in) }
}

/**
 * 마지막 차의 완료 시각을 정한 작업을 뒤에서부터 따라간다. 총 공정 시간은 첫 투입부터 마지막 완료까지고, 조각을 다 더하면 그 값이 된다.
 * 셀이 앞차 때문에 늦게 비었으면 앞차로, 아니면 이 차의 앞 공정으로 거슬러 간다. 늦게 투입된 차는 그 AGV가 앞서 나른 차로 이어 간다.
 * 더 따라갈 수 없으면 남은 시간을 unknown으로 남긴다.
 */
export function criticalPath({ ops, released, agvOf }) {
  const parts = []
  const path = []
  const last = ops.filter((o) => o.out != null).reduce((m, o) => (!m || o.out > m.out ? o : m), null)
  const totalSec = last ? last.out - Math.min(...released.values()) : 0
  let op = last
  while (op) {
    const { cellId, vehicleId } = op
    const before = (same) => ops.findLast((o) => same(o) && o.in < op.in && o.out != null)
    const ahead = before((o) => o.cellId === cellId)
    const prev = before((o) => o.vehicleId === vehicleId)
    const arrive = op.arrive ?? op.in - op.setup
    const byCell = ahead && ahead.out > arrive
    path.push(op)
    parts.push({ kind: 'work', cellId, sec: op.work }, { kind: 'inout', cellId, sec: op.out - op.in - op.work }, { kind: 'setup', cellId, sec: op.setup })
    parts.push({ kind: 'wait', cellId, sec: op.in - op.setup - (byCell ? ahead.out : arrive) })
    if (!byCell) parts.push({ kind: 'move', from: prev ? stage(prev.cellId) : 'INBOUND', to: stage(cellId), sec: arrive - (prev ? prev.out : released.get(vehicleId) ?? 0) })
    if (byCell || prev) { op = byCell ? ahead : prev; continue }
    const agv = agvOf.get(vehicleId)
    const start = released.get(vehicleId) ?? 0
    const carried = agv && ops.filter((o) => o.vehicleId !== vehicleId && agvOf.get(o.vehicleId) === agv && o.out <= start).reduce((m, o) => (!m || o.out > m.out ? o : m), null)
    if (carried) parts.push({ kind: 'release', sec: start - carried.out })
    op = carried
  }
  const unknown = totalSec - parts.reduce((s, p) => s + p.sec, 0)
  if (Math.abs(unknown) >= 1) parts.push({ kind: 'unknown', sec: unknown })
  return { parts, path, totalSec }
}

const bottleneck = ({ parts }) => {
  const byCell = {}
  for (const p of parts) if (p.cellId) byCell[p.cellId] = (byCell[p.cellId] ?? 0) + p.sec
  const [cellId, sec] = Object.entries(byCell).sort((a, b) => b[1] - a[1])[0]
  return { cellId, sec }
}

// 총 공정 시간 차이를 항목별로. 작업·셋업은 차 구성이 바뀌면 셀이 통째로 달라져서 합으로만 본다
function lateParts(plan, actual) {
  const rows = new Map()
  const add = (p, sign) => {
    const key = p.kind === 'inout' ? `inout|${p.cellId}` : p.kind === 'move' ? `move|${p.from}|${p.to}` : p.kind
    const row = rows.get(key) ?? { key, kind: p.kind, cellId: p.kind === 'inout' ? p.cellId : undefined, from: p.from, to: p.to, sec: 0 }
    row.sec += sign * p.sec
    rows.set(key, row)
  }
  plan.parts.forEach((p) => add(p, -1))
  actual.parts.forEach((p) => add(p, 1))
  return [...rows.values()].filter((r) => Math.abs(r.sec) >= 1).sort((a, b) => Math.abs(b.sec) - Math.abs(a.sec))
}

/** 처음으로 60초 넘게 어긋난 곳 */
function firstLate(plan, actual) {
  const planOf = new Map(plan.ops.map((o) => [`${o.vehicleId}|${stage(o.cellId)}`, o]))
  let first = null
  for (const a of actual.ops) {
    const p = planOf.get(`${a.vehicleId}|${stage(a.cellId)}`)
    if (!p) continue
    for (const at of ['in', 'out']) {
      if (a[at] == null || Math.abs(a[at] - p[at]) < LATE_SEC) continue
      if (!first || a[at] < first.t) first = { t: a[at], at, vehicleId: a.vehicleId, cellId: a.cellId, diffSec: a[at] - p[at] }
    }
  }
  return first
}

/** 투입 순서, 셀 선택, 셀에 들어간 순서 중 처음 바뀐 곳 */
function firstChange(plan, actual) {
  const found = []
  const planRelease = [...plan.released.keys()]
  const r = [...actual.released].findIndex(([v], i) => v !== planRelease[i])
  if (r >= 0) {
    const [vehicleId, t] = [...actual.released][r]
    found.push({ kind: 'release', t, vehicleId, planVehicleId: planRelease[r] })
  }
  const count = {}
  for (const a of actual.ops) {
    const nth = (count[a.cellId] = (count[a.cellId] ?? 0) + 1) - 1
    const planCellId = plan.ops.find((o) => o.vehicleId === a.vehicleId && stage(o.cellId) === stage(a.cellId))?.cellId
    const planVehicleId = plan.ops.filter((o) => o.cellId === a.cellId)[nth]?.vehicleId
    if (planCellId !== a.cellId) found.push({ kind: 'cell', t: a.in, vehicleId: a.vehicleId, cellId: a.cellId, planCellId })
    else if (planVehicleId !== a.vehicleId) found.push({ kind: 'order', t: a.in, vehicleId: a.vehicleId, cellId: a.cellId, planVehicleId })
  }
  return found.reduce((m, f) => (!m || f.t < m.t ? f : m), null)
}

/** done = 끝까지 돈 실행인지. 아니면 총 공정 시간·병목은 비운다. */
export function comparePlan(planEvents, actualEvents, done) {
  const plan = toOps(planEvents)
  const actual = toOps(actualEvents)
  const orders = (x) => [...x.released.keys()].sort().join()
  if (!plan.ops.length || !actual.ops.length) return { error: 'EMPTY' }
  if (done ? orders(plan) !== orders(actual) : [...actual.released.keys()].some((v) => !plan.released.has(v))) return { error: 'ORDERS' }
  const out = {
    plan, actual,
    ruleDiff: plan.rules.join() === actual.rules.join() ? null : { plan: plan.rules, actual: actual.rules },
    late: firstLate(plan, actual),
    change: firstChange(plan, actual),
  }
  if (!done) return out
  const p = criticalPath(plan)
  const a = criticalPath(actual)
  return { ...out, total: { plan: p.totalSec, actual: a.totalSec }, parts: lateParts(p, a), bottleneck: { plan: bottleneck(p), actual: bottleneck(a) }, path: new Set(a.path) }
}
