import assert from 'node:assert/strict'
import { test } from 'node:test'
import { DEFAULT_LIMITS, readRules } from './savedRules.js'

test('기억한 조건을 그대로 읽는다', () => {
  const saved = { objectives: ['SLACK'], limits: { latestCompleteAt: '22:00', minSlackMin: 30, maxSetupCount: 20, maxCellUtilSpreadPct: 8 }, ruleVersion: '0.4.0-draft' }
  assert.deepEqual(readRules(saved), saved)
})

test('없어진 목적과 모양이 다른 한도는 버리고 기본값을 쓴다', () => {
  assert.deepEqual(readRules({ objectives: ['OLD', 'MAKESPAN'], limits: { minSlackMin: 'x' } }),
    { objectives: ['MAKESPAN'], limits: DEFAULT_LIMITS, ruleVersion: null })
})

test('저장된 것이 없으면 null', () => {
  for (const data of [null, undefined, {}, { objectives: [] }]) assert.equal(readRules(data), null)
})
