import assert from 'node:assert/strict'
import { test } from 'node:test'
import { comparePlan } from './planCompare.js'

// 차 하나가 의장 → 샤시 메리지를 지나는 사건. inout = 셀에 드나드는 시간
function run(order, { inout = 0, rule = 'FIFO' } = {}) {
  const events = order.map((vehicleId) => ({ t: 0, kind: 'vehicle.released', vehicleId }))
  let trim = 0
  let mrg = 0
  for (const vehicleId of order) {
    const op = (cellId, arrive, free, setup) => {
      const start = Math.max(arrive, free) + setup
      const work = cellId === 'TRIM-01' ? 500 : 600
      const out = start + work + inout
      events.push({ t: arrive, kind: 'agv.arrive', vehicleId, cellId, rule })
      if (setup) events.push({ t: start - setup, kind: 'vehicle.setup', vehicleId, cellId, durationSec: setup })
      events.push({ t: start, kind: 'vehicle.cellIn', vehicleId, cellId, durationSec: work }, { t: out, kind: 'vehicle.cellOut', vehicleId, cellId })
      return out
    }
    trim = op('TRIM-01', 60, trim, 0)
    mrg = op('MRG-01', trim + 20, mrg, mrg ? 300 : 0)
  }
  return events
}

test('같은 사건이면 다른 곳이 없다', () => {
  const r = comparePlan(run(['A', 'B']), run(['A', 'B']), true)
  assert.deepEqual([r.late, r.change, r.ruleDiff, r.parts], [null, null, null, []])
})

test('항목별 차이를 다 더하면 총 공정 시간 차이가 되고, 처음 늦은 곳을 찾는다', () => {
  const r = comparePlan(run(['A', 'B', 'C']), run(['A', 'B', 'C'], { inout: 100 }), true)
  assert.equal(r.total.plan, 60 + 500 + 20 + 600 * 3 + 300 * 2)
  assert.equal(r.total.actual - r.total.plan, 400)
  assert.equal(r.parts.reduce((s, p) => s + p.sec, 0), 400)
  assert.deepEqual([r.parts[0].kind, r.parts[0].cellId, r.parts[0].sec], ['inout', 'MRG-01', 300])
  assert.deepEqual([r.late.vehicleId, r.late.cellId, r.late.at, r.late.diffSec], ['A', 'TRIM-01', 'out', 100])
  assert.deepEqual([r.bottleneck.plan.cellId, r.bottleneck.actual.cellId], ['MRG-01', 'MRG-01'])
})

test('순서와 셀 선택이 바뀐 시점을 찾는다', () => {
  assert.equal(comparePlan(run(['A', 'B']), run(['B', 'A']), true).change.kind, 'release')
  const moved = run(['A', 'B']).map((e) => (e.vehicleId === 'B' && e.cellId === 'MRG-01' ? { ...e, cellId: 'MRG-02' } : e))
  const { change } = comparePlan(run(['A', 'B']), moved, true)
  assert.deepEqual([change.kind, change.cellId, change.planCellId], ['cell', 'MRG-02', 'MRG-01'])
})

test('주문이 다르면 비교하지 않고, 전략이 다르면 알리고, 도는 중이면 총 시간을 비운다', () => {
  assert.equal(comparePlan(run(['A', 'B']), run(['A', 'C']), true).error, 'ORDERS')
  assert.deepEqual(comparePlan(run(['A']), run(['A'], { rule: 'nearest' }), true).ruleDiff, { plan: ['FIFO'], actual: ['nearest'] })
  const half = comparePlan(run(['A', 'B']), run(['A', 'B']).slice(0, 5), false)
  assert.deepEqual([half.error, half.total], [undefined, undefined])
})

test('빈 AGV를 기다려 늦게 투입된 차에서 끊기지 않고 첫 투입부터 센다', () => {
  // AGV 한 대가 A를 끝내고 100초 만에 돌아와 B를 싣는다
  const trip = (vehicleId, t, agvId) => [
    { t, kind: 'vehicle.released', vehicleId, agvId }, { t: t + 60, kind: 'agv.arrive', vehicleId, cellId: 'TRIM-01' },
    { t: t + 60, kind: 'vehicle.cellIn', vehicleId, cellId: 'TRIM-01', durationSec: 500 }, { t: t + 560, kind: 'vehicle.cellOut', vehicleId, cellId: 'TRIM-01' },
  ]
  const at = (t, agvB = 'AGV-01') => [...trip('A', 0, 'AGV-01'), ...trip('B', t, agvB)]
  const r = comparePlan(at(660), at(700), true)
  assert.deepEqual([r.total.plan, r.total.actual], [1220, 1260])
  assert.deepEqual(r.parts, [{ key: 'release', kind: 'release', cellId: undefined, from: undefined, to: undefined, sec: 40 }])
  // 이어 갈 차를 못 찾아도 총 시간은 그대로고, 남은 시간은 모른다고 보인다
  const lost = comparePlan(at(660), at(700, 'AGV-02'), true)
  assert.equal(lost.total.actual, 1260)
  assert.equal(lost.parts.find((p) => p.kind === 'unknown').sec, 700)
})
