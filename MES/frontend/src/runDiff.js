// 예상 사건(백엔드 계산기)과 실제 사건(Unreal)을 비교한다. 입출력 없는 순수 함수라 웹 화면에서도 그대로 불러 쓸 수 있다.
// 입력 형식은 docs/06 §5. KPI 정의는 Experiment Master의 experiment_schema.json과 같다.

const SHIFT_SEC = 16 * 3600
export const STAGES = ['release', 'move', 'wait', 'setup', 'work', 'hold']
export const STAGE_LABEL = { release: '투입 대기', move: '이동', wait: '셀 앞 대기', setup: '셋업', work: '작업(셀 진입 포함)', hold: '출발 대기(막힘)', gap: '설명 안 됨', return: 'AGV 복귀' }
const TYPE_LABEL = { TRIM: '의장(TRIM)', MRG: '합체(MRG)', FLEX: '유연(FLEX)', FINAL: '최종(FINAL)', INSP: '검차(INSP)' }
const FLOW = Object.keys(TYPE_LABEL)
const byFlow = (a, b) => FLOW.indexOf(a.type) - FLOW.indexOf(b.type)
export const typeLabel = (t) => TYPE_LABEL[t] ?? t
const typeOf = (cell) => cell.slice(0, cell.lastIndexOf('-'))
const sum = (xs) => xs.reduce((a, b) => a + b, 0)
const last = (xs) => xs[xs.length - 1]

/** 응답 세 모양을 모두 받는다: {events}, [사건…], [{seq, events}…]. */
export function readEvents(json) {
  const seqs = Array.isArray(json) && json.length && json[0].events ? json.map((b) => b.seq) : []
  const raw = seqs.length ? [...json].sort((a, b) => a.seq - b.seq).flatMap((b) => b.events) : json.events ?? json
  const events = raw.map((e, i) => ({ ...e, i })).sort((a, b) => a.t - b.t || a.i - b.i)
  const got = new Set(seqs)
  const missing = []
  for (let s = 1; s <= Math.max(0, ...seqs); s++) if (!got.has(s)) missing.push(s)
  return { events, missing }
}

/** 사건을 차량별 공정 방문으로 바꾼다. 한 차의 모든 구간 합은 완료 시각과 정확히 같다. */
export function buildRun(events) {
  const cars = new Map()
  const returns = []
  const openReturn = new Map()
  let blockEvents = 0
  for (const e of events) {
    if (e.kind === 'agv.blockStart') blockEvents++
    if (e.kind === 'agv.returnStart') { openReturn.set(e.agvId, { agvId: e.agvId, start: e.t, from: e.from }); continue }
    if (e.kind === 'agv.returnEnd') {
      const r = openReturn.get(e.agvId)
      if (r) { returns.push({ ...r, end: e.t }); openReturn.delete(e.agvId) }
      continue
    }
    if (!e.vehicleId) continue
    if (!cars.has(e.vehicleId)) cars.set(e.vehicleId, { id: e.vehicleId, visits: [], released: null, completed: null })
    const c = cars.get(e.vehicleId)
    const v = last(c.visits)
    switch (e.kind) {
      case 'vehicle.released': c.released = e.t; c.agvId = e.agvId; break
      case 'agv.depart':
        if (v) v.leave = e.t
        c.visits.push({ from: e.from ?? (v ? v.cell : 'IN'), cell: e.to ?? e.cellId, type: typeOf(e.to ?? e.cellId), depart: e.t })
        break
      case 'agv.arrive': if (v) v.arrive = e.t; break
      case 'vehicle.setup': if (v) { v.setupStart = e.t; v.setupPlanned = e.durationSec ?? 0; v.fromModel = e.fromModel; v.toModel = e.toModel } break
      case 'vehicle.cellIn': if (v) { v.in = e.t; v.workPlanned = e.durationSec ?? null } break
      case 'vehicle.cellOut': if (v) v.out = e.t; break
      case 'vehicle.completed':
        c.completed = e.t
        if (v) v.leave = e.t
        if (e.dueSec >= 0) c.due = e.dueSec
        break
      default: break
    }
  }
  for (const c of cars.values()) {
    c.visits.forEach((v, i) => {
      const before = i ? c.visits[i - 1].out : c.released
      const start = v.setupStart ?? v.in
      v.dur = {
        hold: v.depart - before, // 앞 셀 작업을 마친 뒤 떠나기까지(다음 자리 없음, AGV 출발 대기)
        move: v.arrive - v.depart, wait: start - v.arrive, setup: v.setupStart == null ? 0 : v.in - v.setupStart, work: v.out - v.in, // 실제 실적에서는 대기 칸에서 셀로 들어가는 시간도 여기에 든다
      }
    })
    c.done = c.completed != null && c.released != null && c.visits.length > 0
      && c.visits.every((v) => Object.values(v.dur).every(Number.isFinite))
  }
  return { cars, returns, blockEvents, events }
}

// ── KPI ──────────────────────────────────────────────

function cellTable(run, cells, span) {
  const out = new Map(cells.map((id) => [id, { cell: id, type: typeOf(id), work: 0, setup: 0, hold: 0, wait: 0, visits: 0, setups: 0, busy: [] }]))
  for (const c of run.cars.values()) c.visits.forEach((v, i) => {
    const x = out.get(v.cell)
    if (!x || v.in == null || v.out == null) return
    x.visits++
    x.work += v.dur.work
    x.setup += v.dur.setup
    if (v.dur.setup > 0) x.setups++
    x.wait += v.dur.wait
    x.busy.push([v.setupStart ?? v.in, v.out])
    const next = c.visits[i + 1]
    if (next && next.dur.hold > 0) x.hold += next.dur.hold // 막힘은 차를 붙들고 있던 셀의 시간
  })
  for (const x of out.values()) x.util = (x.work + x.setup) / Math.max(1, span)
  return [...out.values()].sort((a, b) => a.cell.localeCompare(b.cell))
}

function typeTable(cellRows, span) {
  const out = []
  for (const type of new Set(cellRows.map((c) => c.type))) {
    const cs = cellRows.filter((c) => c.type === type)
    const s = (k) => sum(cs.map((c) => c[k]))
    out.push({ type, cells: cs.length, load: (s('work') + s('setup')) / cs.length / Math.max(1, span), wait: s('wait'), hold: s('hold'), work: s('work'), setup: s('setup'), visits: s('visits') })
  }
  return out.sort(byFlow)
}

function kpis(run, cellRows) {
  const done = [...run.cars.values()].filter((c) => c.completed != null)
  const makespan = Math.max(0, ...done.map((c) => c.completed))
  const due = done.filter((c) => c.due != null)
  const late = due.map((c) => Math.max(0, c.completed - c.due))
  const gaps = [...new Set(cellRows.map((c) => c.type))].map((t) => {
    const u = cellRows.filter((c) => c.type === t).map((c) => c.util)
    return Math.max(...u) - Math.min(...u)
  })
  return {
    completed_vehicle_count: done.length,
    makespan_sec: makespan,
    setup_count: sum(cellRows.map((c) => c.setups)),
    setup_time_sec: sum(cellRows.map((c) => c.setup)),
    tardy_vehicle_count: due.length ? late.filter((x) => x > 0).length : null,
    total_tardiness_sec: due.length ? sum(late) : null,
    min_slack_sec: due.length ? Math.min(...due.map((c) => c.due - c.completed)) : null,
    utilization_gap_pp: gaps.length ? 100 * Math.max(...gaps) : null,
    lead_time_avg_sec: done.length ? sum(done.map((c) => c.completed - c.released)) / done.length : null,
    over_shift_count: done.filter((c) => c.completed > SHIFT_SEC).length,
  }
}

// ── 완료 시각을 정한 사슬 ─────────────────────────────

/** 마지막 완료에서 거꾸로 "이것이 끝나야 시작할 수 있었던" 앞 일을 따라간다. 구간 합은 완료 시각과 같다. */
export function finishChain(run) {
  const cars = [...run.cars.values()].filter((c) => c.done)
  if (!cars.length) return []
  const leaves = [] // 셀 자리가 난 시각
  for (const c of cars) c.visits.forEach((v, i) => leaves.push({ t: v.leave, cell: v.cell, type: v.type, car: c, i }))
  const latest = (list, t) => list.filter((x) => x.t <= t).sort((a, b) => b.t - a.t)[0]
  const path = []
  const seg = (kind, start, end, extra) => { if (end > start) path.push({ kind, start, end, sec: end - start, ...extra }) }
  let car = cars.reduce((a, b) => (b.completed > a.completed ? b : a))
  let i = car.visits.length - 1
  let end = car.completed
  for (let guard = 0; guard < 100000; guard++) {
    const v = car.visits[i]
    const at = { cell: v.cell, type: v.type, vehicleId: car.id }
    const next = car.visits[i + 1]
    if (end > v.out && next) { // 다음 셀에 자리가 없어 못 떠났다
      const p = latest(leaves.filter((x) => x.cell === next.cell && x.car !== car && x.t > v.out), end)
      if (p) { seg('gap', p.t, end, at); car = p.car; i = p.i; end = p.t; continue }
      seg('hold', v.out, end, at)
      end = v.out
    }
    seg('work', v.in, end, { ...at, planned: v.workPlanned })
    const start = v.setupStart ?? v.in
    if (v.setupStart != null) seg('setup', v.setupStart, v.in, { ...at, planned: v.setupPlanned })
    if (start > v.arrive) { // 앞 차가 셀을 비우기를 기다렸다
      const p = latest(leaves.filter((x) => x.cell === v.cell && x.car !== car && x.t > v.arrive), start)
      if (p) { seg('gap', p.t, start, at); car = p.car; i = p.i; end = p.t; continue }
      seg('gap', v.arrive, start, at)
    }
    seg('move', v.depart, v.arrive, { ...at, from: v.from })
    if (i > 0) { i--; end = v.depart; continue }
    seg('hold', car.released, v.depart, at)
    const r = car.released
    if (r <= 0) break
    // 투입을 풀어 준 일: 첫 공정 자리가 남, AGV가 돌아옴, 앞 차 완료(재공 상한)
    const enable = [
      ...leaves.filter((x) => x.type === v.type && x.car !== car),
      ...run.returns.filter((x) => x.agvId === car.agvId).map((x) => ({ t: x.end, ret: x })),
    ]
    const p = latest(enable, r)
    if (!p) { seg('release', 0, r, at); break }
    seg('gap', p.t, r, at)
    if (p.ret) {
      seg('return', p.ret.start, p.ret.end, { agvId: car.agvId, from: p.ret.from, cell: 'IN' })
      const prev = cars.find((c) => c.agvId === car.agvId && c.completed === p.ret.start)
      if (!prev) { seg('release', 0, p.ret.start, at); break }
      car = prev; i = prev.visits.length - 1; end = prev.completed
    } else { car = p.car; i = p.i; end = p.t }
  }
  return path.reverse()
}

// ── 비교 ─────────────────────────────────────────────

function windowLoad(cellRows, span, n) {
  const w = span / n
  return typeTable(cellRows, span).map(({ type }) => {
    const cs = cellRows.filter((c) => c.type === type)
    return { type, load: Array.from({ length: n }, (_, k) => sum(cs.flatMap((c) => c.busy.map(([a, b]) => Math.max(0, Math.min(b, (k + 1) * w) - Math.max(a, k * w))))) / w / cs.length) }
  })
}

function groupChain(chain) {
  const m = new Map()
  for (const s of chain) {
    const key = s.kind === 'work' || s.kind === 'setup' ? `${s.kind}|${s.type}` : s.kind
    m.set(key, (m.get(key) ?? 0) + s.sec)
  }
  return m
}

/**
 * @param plan  /runs/{id}/plan-events 응답
 * @param actual /runs/{id}/actuals 응답
 * @param tol 이 초를 넘는 차이만 "달라졌다"고 본다
 */
export function compareRuns(plan, actual, { tol = 5, windows = 8 } = {}) {
  const P0 = readEvents(plan), A0 = readEvents(actual)
  const P = buildRun(P0.events), A = buildRun(A0.events)
  const ids = [...P.cars.keys()]
  const both = ids.filter((id) => P.cars.get(id).done && A.cars.get(id)?.done)
  const cells = [...new Set([...P.cars.values(), ...A.cars.values()].flatMap((c) => c.visits.map((v) => v.cell)))].sort()

  // 1. 비교해도 되는 짝인가
  const checks = []
  const check = (level, text) => checks.push({ level, text })
  const extra = [...A.cars.keys()].filter((id) => !P.cars.has(id))
  const started = ids.filter((id) => A.cars.has(id))
  if (!started.length && !extra.length) check('stop', '아직 받은 실적이 없습니다')
  else if (extra.length) check('stop', `차량 목록이 다릅니다. 예상에 없는 차 ${extra.length}대(${extra.slice(0, 3).join(', ')}). 다른 주문의 실행입니다`)
  else if (both.length < ids.length) check('warn', `${ids.length}대 중 ${both.length}대만 완료됐습니다. 전체 완료시간은 아직 비교할 수 없습니다`)
  else check('ok', `차량 ${ids.length}대가 같고 모두 완료됐습니다`)
  if (A0.missing.length) check('stop', `빠진 실적 묶음이 있습니다: seq ${A0.missing.slice(0, 10).join(', ')}`)
  else check('ok', '빠진 실적 묶음이 없습니다')
  const inputDiff = []
  for (const id of both) {
    const a = A.cars.get(id).visits, p = P.cars.get(id).visits
    if (a.map((v) => v.type).join() !== p.map((v) => v.type).join()) inputDiff.push(`${id} 공정 순서`)
    else p.forEach((v, i) => { if (v.workPlanned != null && a[i].workPlanned != null && Math.abs(v.workPlanned - a[i].workPlanned) > 0.5) inputDiff.push(`${id} ${v.type} 표준시간 ${v.workPlanned}→${a[i].workPlanned}초`) })
  }
  if (inputDiff.length) check('stop', `입력이 다릅니다(${inputDiff.length}건): ${inputDiff.slice(0, 3).join(', ')}`)
  else if (both.length) check('ok', '차량별 공정 순서와 지시된 작업시간이 같습니다')
  // 사건에 적힌 선택 규칙으로 전략이 같은지 본다(서버에서 고른 전략이 실행에 반영됐는지)
  const rules = (run) => [...new Set(run.events.filter((e) => e.kind === 'vehicle.cellSelected' && e.rule).map((e) => e.rule))].sort()
  const rp = rules(P), ra = rules(A)
  if (ra.length && rp.length) {
    if (ra.some((x) => !rp.includes(x))) check('stop', `실행에 쓰인 전략이 다릅니다. 예상 ${rp.join(', ')}, 실제 ${ra.join(', ')}`)
    else check('ok', `실행에 쓰인 전략이 예상과 같습니다(${rp.join(', ')}). 규칙 버전은 사건에 없어 Unreal 로그로 확인해야 합니다`)
  }
  const pt = P.events, at = A.events.filter((e) => !e.kind.startsWith('agv.return'))
  const ptc = pt.filter((e) => !e.kind.startsWith('agv.return'))
  if (at.length === ptc.length && at.length) {
    const ratio = last(at).t / last(ptc).t
    const same = ptc.every((e, k) => Math.abs(e.t * ratio - at[k].t) <= 1.01)
    if (same && Math.abs(ratio - 1) < 1e-9) check('warn', '모든 사건 시각이 예상과 같습니다. 실행 지연이 실적에 반영되지 않았거나, 예상을 그대로 보낸 실적일 수 있습니다')
    else if (same) check('stop', `모든 시각이 예상의 ${ratio.toFixed(3)}배입니다. fake-unreal.mjs가 만든 가짜 실적으로 보입니다`)
  }

  // 2. KPI
  const spanP = Math.max(1, ...both.map((id) => P.cars.get(id).completed), ...[...P.cars.values()].map((c) => c.completed ?? 0))
  const spanA = Math.max(1, ...[...A.cars.values()].map((c) => c.completed ?? 0))
  for (const [id, c] of A.cars) if (c.due == null && P.cars.get(id)?.due != null) c.due = P.cars.get(id).due
  const cp = cellTable(P, cells, spanP), ca = cellTable(A, cells, spanA)
  const kp = kpis(P, cp), ka = kpis(A, ca)

  // 3. 실행에서 직접 늘어난 시간: 같은 일(같은 작업, 같은 길)이 예상보다 오래 걸린 것. t는 예상대로면 끝났어야 할 시각
  const route = new Map()
  for (const c of P.cars.values()) for (const v of c.visits) if (v.arrive != null) route.set(`${v.from}>${v.cell}`, v.arrive - v.depart)
  const origins = []
  let unknownRoutes = 0
  for (const id of ids) {
    const c = A.cars.get(id)
    for (const v of c?.visits ?? []) {
      const push = (kind, where, sec, t) => { if (Number.isFinite(sec)) origins.push({ kind, where, sec, t, vehicleId: id }) }
      const key = `${v.from}>${v.cell}`
      if (route.has(key)) { v.moveExtra = v.dur.move - route.get(key); push('move', `${v.from} → ${v.cell}`, v.moveExtra, v.depart + route.get(key)) } else if (v.arrive != null) unknownRoutes++
      if (v.workPlanned != null) { v.workExtra = v.dur.work - v.workPlanned; push('work', v.cell, v.workExtra, v.in + v.workPlanned) }
      if (v.setupStart != null) { v.setupExtra = v.dur.setup - v.setupPlanned; push('setup', v.cell, v.setupExtra, v.setupStart + v.setupPlanned) }
    }
  }
  const byWhere = new Map()
  for (const o of origins) {
    const k = `${o.kind}|${o.where}`
    const x = byWhere.get(k) ?? { kind: o.kind, where: o.where, count: 0, over: 0, sec: 0, max: 0 }
    x.count++; x.sec += o.sec; x.max = Math.max(x.max, o.sec); if (o.sec > tol) x.over++
    byWhere.set(k, x)
  }
  const originRows = [...byWhere.values()].filter((x) => x.over > 0).sort((a, b) => b.sec - a.sec)

  // 4. 처음 달라진 곳: 시간(직접 늘어남)과 결정(투입 순서, 셀 선택, 셀 처리 순서)
  const firstDelay = origins.filter((o) => o.sec > tol).sort((a, b) => a.t - b.t)[0] ?? null
  const decisions = []
  const orderP = [...P.cars.values()].filter((c) => c.released != null).sort((a, b) => a.released - b.released).map((c) => c.id)
  const orderA = [...A.cars.values()].filter((c) => c.released != null).sort((a, b) => a.released - b.released).map((c) => c.id)
  const k0 = orderA.findIndex((id, k) => id !== orderP[k])
  if (k0 >= 0) decisions.push({ kind: '투입 순서', t: A.cars.get(orderA[k0]).released, text: `${k0 + 1}번째 투입이 ${orderP[k0]}에서 ${orderA[k0]}(으)로 바뀜` })
  let cellChanges = 0
  for (const id of ids) {
    const a = A.cars.get(id), p = P.cars.get(id)
    a?.visits.forEach((v, i) => {
      if (p.visits[i] && p.visits[i].type === v.type && p.visits[i].cell !== v.cell) { cellChanges++; decisions.push({ kind: '셀 선택', t: v.depart, text: `${id}이(가) ${p.visits[i].cell} 대신 ${v.cell}(으)로 감` }) }
    })
  }
  const seqOf = (run, cell) => [...run.cars.values()].flatMap((c) => c.visits.filter((v) => v.cell === cell && v.in != null).map((v) => ({ id: c.id, t: v.setupStart ?? v.in }))).sort((a, b) => a.t - b.t)
  for (const cell of cells) {
    const a = seqOf(A, cell), p = seqOf(P, cell)
    const k = a.findIndex((x, n) => x.id !== p[n]?.id)
    if (k >= 0) decisions.push({ kind: '처리 순서', t: a[k].t, text: `${cell}의 ${k + 1}번째 차가 ${p[k]?.id ?? '없음'}에서 ${a[k].id}(으)로 바뀜` })
  }
  decisions.sort((a, b) => a.t - b.t)

  // 5. 차량별 완료 차이를 구간으로 나눔(합이 차이와 정확히 같다)
  const vehicles = both.map((id) => {
    const a = A.cars.get(id), p = P.cars.get(id)
    const parts = { release: a.released - p.released }
    for (const s of STAGES.slice(1)) parts[s] = sum(a.visits.map((v) => v.dur[s])) - sum(p.visits.map((v) => v.dur[s]))
    const direct = sum(a.visits.map((v) => (v.moveExtra ?? 0) + (v.workExtra ?? 0) + (v.setupExtra ?? 0)))
    return { id, plan: p.completed, actual: a.completed, diff: a.completed - p.completed, parts, direct, due: p.due ?? null, slack: p.due == null ? null : p.due - a.completed }
  }).sort((x, y) => y.diff - x.diff)

  // 6. 전체 완료시간 차이를 완료 사슬로 나눔
  const complete = both.length === ids.length && ids.length > 0 && !extra.length
  const chP = finishChain(P), chA = complete ? finishChain(A) : []
  const gp = groupChain(chP), ga = groupChain(chA)
  const chainRows = [...new Set([...gp.keys(), ...ga.keys()])].map((key) => {
    const [kind, type] = key.split('|')
    return { kind, type: type ?? null, plan: gp.get(key) ?? 0, actual: ga.get(key) ?? 0, diff: (ga.get(key) ?? 0) - (gp.get(key) ?? 0) }
  }).sort((a, b) => Math.abs(b.diff) - Math.abs(a.diff))
  const overOnChain = chA.map((s) => {
    const base = s.kind === 'move' ? route.get(`${s.from}>${s.cell}`) : s.planned
    return base == null ? null : { ...s, extra: s.sec - base }
  }).filter((s) => s && s.extra > tol)

  // 7. 병목
  const tp = typeTable(cp, spanP), ta = typeTable(ca, spanA)
  const top = (rows) => rows.reduce((a, b) => (b.load > a.load ? b : a))
  const share = (chain, type) => sum(chain.filter((s) => s.type === type && (s.kind === 'work' || s.kind === 'setup')).map((s) => s.sec)) / Math.max(1, sum(chain.map((s) => s.sec)))
  const bottleneck = {
    plan: tp.length ? { type: top(tp).type, load: top(tp).load, chainShare: share(chP, top(tp).type) } : null,
    actual: ta.length && ka.completed_vehicle_count ? { type: top(ta).type, load: top(ta).load, chainShare: complete ? share(chA, top(ta).type) : null } : null,
  }

  return {
    comparable: !checks.some((c) => c.level === 'stop'), complete, checks, tol,
    kpi: { plan: kp, actual: ka },
    firstDelay, firstDecision: decisions[0] ?? null, decisions, cellChanges, unknownRoutes,
    origins: originRows, originTotal: sum(originRows.map((o) => o.sec)),
    vehicles, chain: { rows: chainRows, plan: chP, actual: chA, over: overOnChain },
    cells: cells.map((id) => ({ cell: id, type: typeOf(id), plan: cp.find((c) => c.cell === id), actual: ca.find((c) => c.cell === id) })),
    types: tp.map((p) => ({ type: p.type, cells: p.cells, plan: p, actual: ta.find((a) => a.type === p.type) })),
    windows: { n: windows, planSpan: spanP, actualSpan: spanA, plan: windowLoad(cp, spanP, windows), actual: windowLoad(ca, spanA, windows) },
    bottleneck, agvBlockEvents: A.blockEvents,
  }
}
