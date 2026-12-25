import assert from 'node:assert/strict'
import { test } from 'node:test'
import { calculate, mockFetch, resetMock } from './mock.js'

test('전략을 비워 보내면 5개 전략을 모두 계산하고 FIFO가 맨 위', () => {
  const r = calculate({ strategies: [], requiredOrderIds: [] })
  assert.deepEqual(r.rows.map((x) => x.strategyId), ['FIFO', 'MAKESPAN', 'SLACK', 'SETUP', 'BALANCE'])
  assert.ok(r.rows.every((x) => x.status === 'OK' && x.ruleSetVersion && x.kpi.makespanSec > 0))
})

test('목표값을 보내면 안마다 달성 여부가 온다', () => {
  assert.equal(calculate({}).rows[0].goalEvaluation.status, 'NOT_SET')
  const g = calculate({ limits: { latestCompleteAt: '06:00', maxSetupCount: 999 } }).rows[0].goalEvaluation
  assert.deepEqual([g.status, ...g.details.map((d) => d.met)], ['NOT_MET', false, true])
})

test('고른 전략만 계산하고, 모르는 전략은 400', () => {
  const r = calculate({ strategies: [{ strategyId: 'FIFO' }, { strategyId: 'SETUP' }], requiredOrderIds: [] })
  assert.deepEqual(r.rows.map((x) => x.strategyId), ['FIFO', 'SETUP'])
  assert.throws(() => calculate({ strategies: [{ strategyId: 'NOPE' }] }), { status: 400 })
})

test('규칙 버전은 안 보내면 0.5, 고르면 그 버전으로 돌려주고, 모르는 버전은 400', () => {
  assert.equal(calculate({ strategies: [{ strategyId: 'FIFO' }] }).rows[0].ruleSetVersion, '0.5.0-draft')
  const c = calculate({ strategies: [{ strategyId: 'MAKESPAN', ruleSetVersion: '0.3.0-draft' }] })
  assert.equal(c.rows[0].ruleSetVersion, '0.3.0-draft')
  assert.throws(() => calculate({ strategies: [{ strategyId: 'FIFO', ruleSetVersion: '0.6.0-draft' }] }), { status: 400 })
})

test('운영 중에는 배포를 바꿀 수 없고, 중지 → 배포 → 시작 순서로 돈다', () => {
  resetMock()
  const c = calculate({ strategies: [], requiredOrderIds: [] })
  const body = { calcId: c.calcId, strategyId: 'SLACK', ruleSetVersion: c.rows[2].ruleSetVersion, params: {}, requiredOrderIds: [] }
  assert.throws(() => mockFetch('POST', '/production-plans/2026-12-15/deployments', body), { code: 'INVALID_STATE' })
  mockFetch('POST', '/operations/OP-20261215-001/stop')
  assert.equal(mockFetch('GET', '/operations/current').reason, 'LAST_STOPPED')
  assert.throws(() => mockFetch('POST', '/production-plans/2026-12-15/deployments', { ...body, calcId: 'CALC-old' }), { code: 'INVALID_STATE' })
  const d = mockFetch('POST', '/production-plans/2026-12-15/deployments', body)
  assert.equal(d.strategyId, 'SLACK')
  assert.equal(mockFetch('GET', '/operations/current').reason, 'READY')
  assert.throws(() => mockFetch('POST', '/operations', { deploymentId: 'DP-x' }), { code: 'INVALID_STATE' })
  mockFetch('POST', '/operations', { deploymentId: d.deploymentId })
  assert.equal(mockFetch('GET', '/operations/current').state, 'RUNNING')
})

test('납기에 늦는 안은 승인해야 배포되고, 꼭 지킬 주문의 판정이 온다', () => {
  resetMock()
  mockFetch('POST', '/operations/OP-20261215-001/stop')
  const c = calculate({ strategies: [], requiredOrderIds: ['SO-24121509'] })
  assert.equal(c.rows[0].required.lateCount, 1)
  assert.equal(c.rows[1].required.status, 'ALL_REQUIRED_MET')
  const url = '/production-plans/2026-12-15/deployments'
  const body = { calcId: c.calcId, strategyId: 'FIFO' }
  assert.throws(() => mockFetch('POST', url, body), { code: 'APPROVAL_REQUIRED' })
  assert.equal(mockFetch('POST', url, { ...body, approved: true }).approvedLateCount, 7)
})

test('기준정보 dryRun은 저장하지 않고, 저장하면 버전이 오르고 계산이 오래됨', () => {
  resetMock()
  calculate({ strategies: [] })
  const st = mockFetch('GET', '/master/std-times')
  mockFetch('PUT', '/master/std-times?dryRun=true', st)
  assert.equal(mockFetch('GET', '/master/version').masterVersion, 3)
  assert.equal(mockFetch('PUT', '/master/std-times', st).masterVersion, 4)
  assert.equal(mockFetch('GET', '/calculations/latest').outdated, true)
})

test('기준정보 여러 항목과 새 차종을 한 번에 저장하면 버전이 한 번만 오른다', () => {
  resetMock()
  const operation = { ...mockFetch('GET', '/master/operation'), agvSpeedMps: 0.5 }
  const newModel = { model: 'I', name: '시험', powertrain: 'EV', processFlow: ['TR', 'CM', 'FX', 'FN', 'IN'] }
  assert.equal(mockFetch('PUT', '/master', { newModel, stdTimes: mockFetch('GET', '/master/std-times'), operation }).masterVersion, 4)
  assert.equal(mockFetch('GET', '/master/operation').agvSpeedMps, 0.5)
  assert.ok(mockFetch('GET', '/master/models').some((m) => m.model === 'I'))
  assert.throws(() => mockFetch('PUT', '/master', { newModel }), { status: 409 })
})

test('지난 날 계획은 모두 완료, 안 받은 날짜는 404', () => {
  assert.ok(mockFetch('GET', '/production-plans/2026-12-13').items.every((l) => l.status === 'DONE'))
  assert.throws(() => mockFetch('GET', '/production-plans/2026-12-20'), { status: 404 })
})
