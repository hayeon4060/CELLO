import assert from 'node:assert/strict'
import { test } from 'node:test'
import { bestRow, cellName, limitsOf, toRow } from './strategy.js'

// 12/22 calc-integration 백엔드가 실제로 돌려준 MAKESPAN 줄(일부)
const real = {
  strategyId: 'MAKESPAN', ruleSetVersion: '0.3.0-draft', params: {}, requiredOrderIds: [], status: 'OK', violations: [],
  kpi: { vehicles: 60, completed: 60, makespanSec: 62967, minSlackSec: -3737, lateCount: 5, setupCount: 30, completedWithin16h: 52, cellUtilSpreadPct: 45.92881985802087, computeMillis: 291.3, cellUtil: { 'MRG-02': 0.90, 'TRIM-01': 0.545, 'FLEX-03': 0.62 } },
}

test('계산 결과 줄을 화면 모양으로 바꾼다', () => {
  const r = toRow(real)
  assert.equal(r.label, '생산성 최대')
  assert.equal(r.kpi.lastCompleteAt, '23:30') // 06:00 + 62967초(올림 1050분)
  assert.equal(r.kpi.overLimitCount, 8)
  assert.equal(r.kpi.overtimeSec, 90 * 60)
  assert.equal(r.kpi.cellUtilSpreadPct, 45.9)
  assert.deepEqual(Object.keys(r.cellUtil), ['TR1', 'CM2', 'FX3'])
  assert.deepEqual(r.strategy, { strategyId: 'MAKESPAN', ruleSetVersion: '0.3.0-draft', params: {}, requiredOrderIds: [] })
})

test('셀 이름과 목표값 읽기', () => {
  assert.equal(cellName('FINAL-02'), 'FN2')
  assert.deepEqual(limitsOf({ goalEvaluation: { details: [{ key: 'latestCompleteAt', target: '21:30' }, { key: 'maxSetupCount', target: 0 }] } }), { latestCompleteAt: '21:30', maxSetupCount: 0 })
  assert.deepEqual(limitsOf(real), {})
  assert.equal(toRow({ ...real, goalEvaluation: { status: 'NOT_SET', score: 0, details: [] } }).goal, null)
})

test('꼭 지킬 주문을 가장 잘 지키는 안을 고른다', () => {
  const row = (key, lateCount, tardy, total, status = 'OK') => ({ key, status, required: { lateCount, totalTardinessSec: tardy }, kpi: { totalTardinessSec: total }, raw: { makespanSec: 1 } })
  assert.equal(bestRow([row('FIFO', 1, 50, 0), row('SLACK', 0, 0, 900), row('SETUP', 0, 0, 800), row('BALANCE', 0, 0, 0, 'INVALID')]).key, 'SETUP')
  assert.equal(bestRow([]), undefined)
})

test('납기 지연이 같으면 목표에 가까운 안을 고른다. 점수를 못 낸 안은 맨 뒤', () => {
  const row = (key, total, score) => ({ key, status: 'OK', required: null, goal: { score }, kpi: { totalTardinessSec: total }, raw: { makespanSec: 1 } })
  assert.equal(bestRow([row('FIFO', 10, 0), row('MAKESPAN', 0, null), row('SLACK', 0, 5), row('SETUP', 0, 2)]).key, 'SETUP')
})
