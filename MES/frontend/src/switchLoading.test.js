import assert from 'node:assert/strict'
import { test } from 'node:test'
import { LIMITS, step } from './switchLoading.js'

const play = (events, s = null) => events.reduce(step, s)
const ticks = (n) => Array.from({ length: n }, () => ({ type: 'tick' }))
const made = (path) => [{ type: 'begin' }, { type: 'made', runId: 'R1', path }]
const status = (v) => ({ type: 'status', status: v })
const frame = { type: 'frame' }

test('RUNNING 뒤에 온 새 영상으로만 닫힌다', () => {
  for (const path of ['A', 'B', 'C']) {
    assert.equal(play([...made(path), frame]).phase, 'waiting')
    assert.equal(play([...made(path), status('READY'), frame]).phase, 'waiting')
    assert.equal(play([...made(path), status('RUNNING')]).phase, 'frame')
    assert.equal(play([...made(path), status('RUNNING'), frame]), null)
  }
})

test('시작이 늦으면 실패, 뒤늦게 RUNNING이 오면 다시 진행', () => {
  const late = play([...made('B'), ...ticks(LIMITS.B.over)])
  assert.deepEqual([late.phase, late.retry], ['failed', true])
  assert.equal(play([status('RUNNING')], late).phase, 'frame')
  assert.equal(play([...made('A'), ...ticks(LIMITS.B.over)]).phase, 'waiting')
  assert.equal(play([...made('C'), ...ticks(LIMITS.C.over)]).retry, false)
})

test('영상만 안 오면 실행은 두고 다시 연결할 수 있다', () => {
  const s = play([...made('B'), status('RUNNING'), ...ticks(LIMITS.frame.over)])
  assert.equal(s.phase, 'novideo')
  const again = play([{ type: 'reconnect' }], s)
  assert.deepEqual([again.phase, again.waited], ['frame', 0])
  assert.equal(play([frame], s), null)
})

test('목록에서 두 번 연속 안 보이거나 STOPPED면 교체로 보고, 늦은 소식에도 되살아나지 않는다', () => {
  const none = { type: 'runs', runs: [] }
  const mine = { type: 'runs', runs: [{ runId: 'R1', status: 'READY' }] }
  assert.equal(play([...made('B'), none, mine, none]).phase, 'waiting')
  const s = play([...made('B'), none, none])
  assert.deepEqual([s.phase, s.retry], ['failed', false])
  assert.equal(play([status('RUNNING')], s).phase, 'failed')
  assert.equal(play([...made('B'), { type: 'runs', runs: [{ runId: 'R1', status: 'RUNNING' }] }]).phase, 'frame')
})

test('웹이 켠 Unreal이 꺼지면 바로 실패, 살아 있으면 경고만', () => {
  const local = (alive, error = null) => ({ type: 'local', local: { alive, error } })
  assert.equal(play([...made('A'), local(false)]).phase, 'waiting') // 켜지기 전에 받아 둔 옛 상태
  const warned = play([...made('A'), local(true, '작업지시를 받지 못했어요')])
  assert.deepEqual([warned.phase, warned.warn], ['waiting', '작업지시를 받지 못했어요'])
  assert.equal(play([local(false, '메모리 부족')], warned).text, '메모리 부족')
  assert.equal(play([...made('A'), local(true), status('COMPLETED'), local(false)]), null)
  assert.equal(play([...made('B'), local(true), local(false)]).phase, 'waiting')
})
