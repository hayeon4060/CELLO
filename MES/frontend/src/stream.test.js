import assert from 'node:assert/strict'
import { test } from 'node:test'
import { SIM_SPEEDS, sendStreamCommand, setStreamPlayer } from './stream.js'

test('운영 중 선택 가능한 배속에 600과 1200이 있다', () => {
  assert.deepEqual(SIM_SPEEDS, [1, 10, 60, 300, 600, 1200])
})

test('영상이 없으면 보내지 않고 false', () => {
  setStreamPlayer(null)
  assert.equal(sendStreamCommand('sim.pause'), false)
})

test('docs/06 모양 { type, payload }로 보낸다', () => {
  const sent = []
  setStreamPlayer({ emitUIInteraction: (d) => { sent.push(d); return true } })
  assert.equal(sendStreamCommand('camera.preset', { name: 'cells' }), true)
  assert.equal(sendStreamCommand('sim.resume'), true)
  assert.deepEqual(sent, [{ type: 'camera.preset', payload: { name: 'cells' } }, { type: 'sim.resume', payload: {} }])
  setStreamPlayer(null)
})
