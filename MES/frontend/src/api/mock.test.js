import assert from 'node:assert/strict'
import { test } from 'node:test'
import { calculate, DEFAULT_LIMITS, failedLimits, mockFetch } from './mock.js'
import { KPI } from './mockData.js'

test('기본 조건이면 모든 추천안이 한도를 통과하고 FIFO가 맨 위', () => {
  const r = calculate()
  assert.deepEqual(r.rows.map((x) => x.key), ['FIFO', 'MAKESPAN', 'SLACK', 'SETUP', 'BALANCE'])
  assert.ok(r.rows.every((x) => x.status === 'OK'))
})

test('한도를 조이면 그 목적만 조건 미달', () => {
  assert.deepEqual(failedLimits('MAKESPAN', KPI.MAKESPAN, { ...DEFAULT_LIMITS, latestCompleteAt: '20:00' }), ['latestCompleteAt'])
  assert.deepEqual(failedLimits('SLACK', KPI.SLACK, { ...DEFAULT_LIMITS, minSlackMin: 150 }), ['minSlackMin'])
  assert.deepEqual(failedLimits('SETUP', KPI.SETUP, DEFAULT_LIMITS), [])
})

test('체크 끈 목적은 안을 만들지 않음', () => {
  const r = calculate({ objectives: ['SETUP'] })
  assert.deepEqual(r.rows.map((x) => x.key), ['FIFO', 'SETUP'])
})

test('작업지시는 60대, 투입 순서대로 번호', () => {
  const s = mockFetch('GET', '/schedules/S-20261215-003-SLACK')
  assert.equal(s.vehicles.length, 60)
  assert.equal(s.vehicles[0].lineId, 'SO-24121504')
  assert.equal(s.vehicles.at(-1).releaseSeq, 60)
})
