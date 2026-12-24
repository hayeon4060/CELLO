import assert from 'node:assert/strict'
import test from 'node:test'
import { afterReset, clickPlan, pickRun, shouldShowSchedulePreview } from './schedulePreview.js'

test('배포만 된 상태에서는 스케줄링 Unreal을 보여 주지 않는다', () => {
  assert.equal(shouldShowSchedulePreview({ running: null, launching: false, loading: null }), false)
})

test('미리보기를 만들거나 실행하는 동안에만 Unreal을 보여 준다', () => {
  assert.equal(shouldShowSchedulePreview({ running: null, launching: true, loading: null }), true)
  assert.equal(shouldShowSchedulePreview({ running: { runId: 'R-1' }, launching: false, loading: null }), true)
  assert.equal(shouldShowSchedulePreview({ running: null, launching: false, loading: { phase: 'waiting' } }), true)
})

test('전환에 실패했거나 영상이 안 오면, 안내를 닫을 때까지 남긴다', () => {
  for (const phase of ['failed', 'novideo']) assert.equal(shouldShowSchedulePreview({ running: null, launching: false, loading: { phase } }), true)
})

test('Unreal 연결이 끊기면 도는 것으로 남은 실행이 있어도 영상을 보여 주지 않는다', () => {
  assert.equal(shouldShowSchedulePreview({ running: { runId: 'R-1' }, launching: false, loading: null, silent: true }), false)
})

test('안을 누르면 그 안을 돌리고, 돌릴 수 없을 때는 고르기만 한다', () => {
  const idle = { strategyId: 'SLACK', status: 'LIMIT_FAILED', onVideo: true, running: undefined, starting: false, needCalc: false, silent: false, operating: false }
  assert.equal(clickPlan(idle), 'run')
  assert.equal(clickPlan({ ...idle, running: run(1, 'RUNNING', 'FIFO') }), 'run')
  assert.equal(clickPlan({ ...idle, running: run(1, 'RUNNING') }), null)
  assert.equal(clickPlan({ ...idle, starting: true }), null)
  for (const why of [{ onVideo: false }, { needCalc: true }, { silent: true }, { operating: true }, { status: 'INVALID' }]) assert.equal(clickPlan({ ...idle, ...why }), 'select')
})

const run = (n, status, strategyId = 'SLACK') => ({ runId: `R-20261223-00${n}`, status, deployment: { strategyId } })

test('같은 안을 다시 돌려도 끝날 때까지 지난 결과가 남는다', () => {
  const runs = [run(3, 'RUNNING'), run(2, 'COMPLETED'), run(1, 'COMPLETED')]
  assert.equal(pickRun(runs, 'SLACK').runId, 'R-20261223-002')
  assert.equal(pickRun([run(3, 'COMPLETED'), ...runs.slice(1)], 'SLACK').runId, 'R-20261223-003')
  assert.equal(pickRun([run(3, 'RUNNING')], 'SLACK').runId, 'R-20261223-003')
  assert.equal(pickRun(runs, 'FIFO'), undefined)
})

test('비교를 비우면 그 뒤에 만든 실행만 보인다', () => {
  const runs = [run(3, 'RUNNING'), run(2, 'COMPLETED')]
  assert.deepEqual(afterReset(runs, 'R-20261223-002').map((r) => r.runId), ['R-20261223-003'])
  assert.equal(afterReset(runs, '').length, 2)
})
