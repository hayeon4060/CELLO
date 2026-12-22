import assert from 'node:assert/strict'
import { test } from 'node:test'
import { sendStreamCommand, setStreamPlayer } from './stream.js'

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
