import assert from 'node:assert/strict'
import { test } from 'node:test'
import { bestForRequired, cellName, failedLimits, ruleVersionText, toRow } from './strategy.js'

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

test('v0.5에서 바뀐 전략과 v0.4 규칙을 유지한 전략을 구분해 보여 준다', () => {
  assert.equal(ruleVersionText('MAKESPAN', '0.5.0-draft'), '0.5.0-draft')
  assert.equal(ruleVersionText('SETUP', '0.5.0-draft'), '0.5.0-draft (v0.4와 같은 규칙)')
  assert.equal(ruleVersionText('SETUP', '0.4.0-draft'), '0.4.0-draft')
})

test('셀 이름과 한도 검사', () => {
  assert.equal(cellName('FINAL-02'), 'FN2')
  const limits = { latestCompleteAt: '21:30', minSlackMin: 60, maxSetupCount: 25, maxCellUtilSpreadPct: 10 }
  assert.deepEqual(failedLimits('MAKESPAN', toRow(real).kpi, limits), ['latestCompleteAt'])
  assert.deepEqual(failedLimits('SLACK', { minSlackSec: null }, limits), [])
  assert.deepEqual(failedLimits('FIFO', toRow(real).kpi, limits), [])
})

test('꼭 지킬 주문을 가장 잘 지키는 안을 고른다', () => {
  const row = (key, lateCount, tardy, total, status = 'OK') => ({ key, status, required: { lateCount, totalTardinessSec: tardy }, kpi: { totalTardinessSec: total }, raw: { makespanSec: 1 } })
  assert.equal(bestForRequired([row('FIFO', 1, 50, 0), row('SLACK', 0, 0, 900), row('SETUP', 0, 0, 800), row('BALANCE', 0, 0, 0, 'INVALID')]).key, 'SETUP')
  assert.equal(bestForRequired([]), undefined)
})
