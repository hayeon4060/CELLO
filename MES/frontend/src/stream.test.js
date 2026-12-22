import assert from 'node:assert/strict'
import { test } from 'node:test'
import { SIM_SPEEDS, isCameraLocked, moveStreamCamera, onCameraLock, sendStreamCommand, setStreamPlayer } from './stream.js'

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

test('1200배속이면 위에서 보기로 바꾸고 끌기를 막으며, 배속을 낮추면 풀린다', () => {
  const sent = []
  setStreamPlayer({ emitUIInteraction: (d) => { sent.push(d); return true } })
  sendStreamCommand('sim.speed', { x: 1200 })
  assert.deepEqual(sent, [{ type: 'sim.speed', payload: { x: 1200 } }, { type: 'camera.preset', payload: { name: 'top' } }])
  assert.equal(moveStreamCamera({ yaw: 1 }), false)
  assert.equal(sent.length, 2)
  sendStreamCommand('sim.speed', { x: 60 })
  assert.equal(moveStreamCamera({ yaw: 1 }), true)
  assert.equal(sent.length, 4)
  setStreamPlayer(null)
})

test('1200배속으로 잠기고 풀릴 때 조작 패널에 알린다', () => {
  setStreamPlayer({ emitUIInteraction: () => true })
  const seen = []
  const stop = onCameraLock(() => seen.push(isCameraLocked()))
  sendStreamCommand('sim.speed', { x: 1200 })
  sendStreamCommand('sim.speed', { x: 60 })
  stop()
  assert.deepEqual(seen, [true, false])
  setStreamPlayer(null)
})
