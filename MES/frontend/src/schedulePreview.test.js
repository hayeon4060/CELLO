import assert from 'node:assert/strict'
import test from 'node:test'
import { shouldShowSchedulePreview } from './schedulePreview.js'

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
