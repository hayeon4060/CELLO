import assert from 'node:assert/strict'
import { test } from 'node:test'
import { kpiRows } from './kpiCompare.js'

const plan = { vehicles: 60, makespanSec: 60905, completedWithin16h: 55, lateCount: 5, minSlackSec: -3305, setupCount: 15, setupTotalSec: 5520, cellUtilSpreadPct: 12.34 }

test('예상과 실제의 차이와 나빠졌는지를 낸다', () => {
  const rows = Object.fromEntries(kpiRows(plan, { ...plan, makespanSec: 61205, lateCount: 4, minSlackSec: -3605, setupTotalSec: 5530, cellUtilSpreadPct: 14.4 }).map((r) => [r.key, r]))
  assert.deepEqual(rows.last, { key: 'last', label: '마지막 완료', plan: '22:56', actual: '23:01', diff: '+5분', worse: true })
  assert.equal(rows.over.plan, '5대')
  assert.deepEqual([rows.late.diff, rows.late.worse], ['−1대', false])
  assert.deepEqual([rows.slack.diff, rows.slack.worse], ['−5분', true]) // 여유는 클수록 좋다
  assert.deepEqual([rows.setupSec.diff, rows.setupSec.worse], ['같음', false]) // 10초는 분으로 0
  assert.equal(rows.spread.diff, '+2.1%p')
})

test('실제나 납기가 없으면 비운다', () => {
  assert.ok(kpiRows(plan, null).every((r) => r.actual === null && r.diff === null))
  assert.equal(kpiRows({ ...plan, minSlackSec: null }, plan).find((r) => r.key === 'slack').diff, null)
})
