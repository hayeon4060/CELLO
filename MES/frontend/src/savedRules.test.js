import assert from 'node:assert/strict'
import { test } from 'node:test'
import { readRules } from './savedRules.js'

test('기억한 조건을 그대로 읽는다', () => {
  const saved = { objectives: ['SLACK'], limits: { latestCompleteAt: '22:00', minSlackMin: 30, maxSetupCount: 20, maxCellUtilSpreadPct: 8 }, ruleVersion: '0.4.0-draft' }
  assert.deepEqual(readRules(saved), saved)
})

test('없어진 목적과 모양이 다른 목표는 버린다. 0은 목표다', () => {
  assert.deepEqual(readRules({ objectives: ['OLD', 'MAKESPAN'], limits: { latestCompleteAt: null, minSlackMin: 'x', maxSetupCount: 0 } }),
    { objectives: ['MAKESPAN'], limits: { maxSetupCount: 0 }, ruleVersion: null })
})

test('저장된 것이 없으면 null', () => {
  for (const data of [null, undefined, {}, { objectives: [] }]) assert.equal(readRules(data), null)
})
