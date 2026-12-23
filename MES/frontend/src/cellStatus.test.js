import assert from 'node:assert/strict'
import test from 'node:test'
import { cellStatusCounts } from './cellStatus.js'

test('백엔드 셀 집계를 우선 사용한다', () => {
  const operation = {
    cellCounts: { working: 7, setup: 2, blocked: 1, idle: 2 },
    cells: [{ state: 'WORKING' }],
  }

  assert.deepEqual(cellStatusCounts(operation), { working: 7, setup: 2, blocked: 1, idle: 2 })
})

test('예전 응답은 cells 상태로 집계한다', () => {
  const operation = {
    cells: [
      { state: 'WORKING' },
      { state: 'SETUP' },
      { state: 'BLOCKED' },
      { state: 'IDLE' },
      { state: 'WORKING' },
    ],
  }

  assert.deepEqual(cellStatusCounts(operation), { working: 2, setup: 1, blocked: 1, idle: 1 })
})
