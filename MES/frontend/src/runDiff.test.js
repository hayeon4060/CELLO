import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { compareRuns } from './runDiff.js'

const load = (name) => JSON.parse(readFileSync(new URL(`../../../docs/run-diff/${name}.json`, import.meta.url), 'utf8'))
const plan = load('plan-events')
const actual = load('actuals')
const near = (a, b) => Math.abs(a - b) < 1e-6
const sum = (xs) => xs.reduce((a, b) => a + b, 0)
const asBatches = (events) => [{ seq: 1, events }]

test('일부러 늦춘 곳(MRG-02 작업 +180초, 모든 이동 +20초)을 찾는다', () => {
  const r = compareRuns(plan, actual)
  assert.ok(r.comparable && r.complete)
  assert.deepEqual([r.origins[0].kind, r.origins[0].where, r.origins[0].max], ['work', 'MRG-02', 180])
  assert.ok(r.origins.slice(1).every((o) => o.kind === 'move' && near(o.max, 20)))
  assert.equal(r.firstDelay.where, 'IN → TRIM-03')
  assert.equal(r.firstDecision.kind, '셀 선택')
  assert.equal(r.kpi.actual.makespan_sec - r.kpi.plan.makespan_sec, 330)
})

test('차량별 구간 합과 완료 사슬 합이 완료 시각 차이와 같다', () => {
  const r = compareRuns(plan, actual)
  assert.ok(r.vehicles.every((v) => near(sum(Object.values(v.parts)), v.diff)))
  assert.ok(near(sum(r.chain.rows.map((x) => x.diff)), 330))
})

test('비교하면 안 되는 실적은 비교 불가로 표시한다', () => {
  const stop = (a) => { const r = compareRuns(plan, a); return !r.comparable && r.checks.find((c) => c.level === 'stop').text }
  assert.match(stop([]), /받은 실적이 없습니다/)
  assert.match(stop(asBatches(plan.events.map((e) => ({ ...e, t: Math.round(e.t * 1.05) })))), /가짜 실적/)
  assert.match(stop(asBatches(plan.events.map((e) => (e.rule ? { ...e, rule: 'FIFO' } : e)))), /전략이 다릅니다/)
  assert.match(stop(actual.filter((b) => b.seq !== 2)), /빠진 실적 묶음/)
})

test('실행 중에는 완료된 차만 비교하고 전체 완료시간의 이유는 비워 둔다', () => {
  const r = compareRuns(plan, asBatches(actual.flatMap((b) => b.events).filter((e) => e.t < 10000)))
  assert.ok(r.comparable && !r.complete && r.vehicles.length > 0 && r.vehicles.length < 8)
  assert.equal(r.chain.over.length, 0)
})
