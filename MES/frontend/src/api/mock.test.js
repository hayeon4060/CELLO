import assert from 'node:assert/strict'
import { test } from 'node:test'
import { calculate, DEFAULT_LIMITS, failedLimits, mockFetch, resetMock } from './mock.js'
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

test('운영 중에는 배포를 바꿀 수 없고, 중지 → 배포 → 시작 순서로 돈다', () => {
  resetMock()
  assert.throws(() => mockFetch('POST', '/schedules/S-x-SLACK/deploy'), { code: 'INVALID_STATE' })
  mockFetch('POST', '/operations/OP-20261215-001/stop')
  assert.equal(mockFetch('GET', '/operations/current').reason, 'LAST_STOPPED')
  mockFetch('POST', '/schedules/S-x-SLACK/deploy')
  assert.equal(mockFetch('GET', '/operations/current').reason, 'READY')
  assert.throws(() => mockFetch('POST', '/operations', { scheduleId: 'S-x-FIFO' }), { code: 'INVALID_STATE' })
  mockFetch('POST', '/operations', { scheduleId: 'S-x-SLACK' })
  assert.equal(mockFetch('GET', '/operations/current').state, 'RUNNING')
})

test('기준정보 dryRun은 저장하지 않고, 저장하면 버전이 오르고 계산이 오래됨', () => {
  resetMock()
  calculate()
  const st = mockFetch('GET', '/master/std-times')
  mockFetch('PUT', '/master/std-times?dryRun=true', st)
  assert.equal(mockFetch('GET', '/master/version').masterVersion, 3)
  assert.equal(mockFetch('PUT', '/master/std-times', st).masterVersion, 4)
  assert.equal(mockFetch('GET', '/calculations/latest').outdated, true)
})

test('지난 날 계획은 모두 완료, 안 받은 날짜는 404', () => {
  assert.ok(mockFetch('GET', '/production-plans/2026-12-13').items.every((l) => l.status === 'DONE'))
  assert.throws(() => mockFetch('GET', '/production-plans/2026-12-20'), { status: 404 })
})
