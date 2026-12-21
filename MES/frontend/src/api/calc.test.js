import assert from 'node:assert/strict'
import test from 'node:test'
import { fromBackendCalc } from './calc.js'

const backend = {
  calcId: 'CALC-1', planDate: '2026-12-15', outdated: false,
  rows: [
    { strategyId: 'FIFO', status: 'OK', violations: [], kpi: { vehicles: 60, completedWithin16h: 58, makespanSec: 16 * 3600 + 900, minSlackSec: -900, setupCount: 20, cellUtilSpreadPct: 12, computeMillis: 40 } },
    { strategyId: 'MAKESPAN', status: 'INVALID', violations: ['x'], kpi: { vehicles: 60, completedWithin16h: 60, makespanSec: 14 * 3600 + 1800, computeMillis: 70 } },
  ],
}

test('Spring 계산 결과를 화면 모양으로 바꾼다', () => {
  const c = fromBackendCalc(backend)
  assert.equal(c.elapsedMs, 70)
  assert.deepEqual(c.rows.map((r) => [r.key, r.label, r.scheduleId, r.status]), [
    ['FIFO', 'FIFO 기준안', 'CALC-1-FIFO', 'OK'],
    ['MAKESPAN', '생산성 최대', 'CALC-1-MAKESPAN', 'LIMIT_FAILED'],
  ])
  assert.equal(c.rows[0].kpi.lastCompleteAt, '22:15')
  assert.equal(c.rows[0].kpi.overLimitCount, 2)
  assert.equal(c.rows[0].kpi.overtimeSec, 900)
  assert.equal(c.rows[1].kpi.lastCompleteAt, '20:30')
  assert.equal(c.rows[1].kpi.overtimeSec, 0)
})

test('목업 모양은 그대로 둔다', () => {
  const mock = { rows: [{ key: 'FIFO' }] }
  assert.equal(fromBackendCalc(mock), mock)
  assert.equal(fromBackendCalc(null), null)
})
