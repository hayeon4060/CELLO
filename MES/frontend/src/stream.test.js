import assert from 'node:assert/strict'
import { test } from 'node:test'
import { SIM_SPEEDS, followSpeed, fpsFor, isCameraLocked, lastSpeed, moveStreamCamera, noteSpeed, onCameraLock, onSpeed, sendStreamCommand, setStreamPlayer } from './stream.js'

test('운영 중 선택 가능한 배속에 600, 1200, 2400이 있다', () => {
  assert.deepEqual(SIM_SPEEDS, [4, 10, 30, 60, 300, 600, 1200, 2400]) // Unreal의 최소 배속이 4배다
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

test('서버가 다른 배속을 알려 주면 배속 버튼에 알린다', (t) => {
  t.mock.timers.enable({ apis: ['Date'], now: 2e12 })
  setStreamPlayer({ emitUIInteraction: () => true })
  const seen = []
  const stop = onSpeed(() => seen.push(lastSpeed()))
  sendStreamCommand('sim.speed', { x: 30 })
  followSpeed(1200) // 방금 골라서 아직 무시
  t.mock.timers.tick(9000)
  followSpeed(1200)
  stop()
  assert.deepEqual(seen, [30, 1200])
  noteSpeed(60)
  setStreamPlayer(null)
})

test('배속이 빠를수록 영상 프레임을 낮춘다', () => {
  assert.deepEqual(SIM_SPEEDS.map(fpsFor), [60, 60, 60, 60, 30, 30, 15, 15])
  const fps = []
  setStreamPlayer({ emitUIInteraction: () => true, emitCommand: (d) => { fps.push(d['WebRTC.Fps']) } })
  fps.length = 0 // 붙을 때 보낸 것은 빼고 본다
  for (const x of [300, 1200, 60]) sendStreamCommand('sim.speed', { x })
  assert.deepEqual(fps, [30, 15, 60])
  setStreamPlayer(null)
})

test('방금 고른 1200배속은 서버의 옛 배속으로 풀리지 않고, 시간이 지나면 서버를 따라간다', (t) => {
  t.mock.timers.enable({ apis: ['Date'], now: 1e12 })
  setStreamPlayer({ emitUIInteraction: () => true })
  sendStreamCommand('sim.speed', { x: 1200 })
  followSpeed(300)
  assert.equal(isCameraLocked(), true)
  t.mock.timers.tick(9000)
  followSpeed(null) // 아직 보고가 없는 실행
  assert.equal(isCameraLocked(), true)
  followSpeed(300)
  assert.equal(isCameraLocked(), false)
  setStreamPlayer(null)
})

test('1200배속에서는 어떤 시점 명령도 나가지 않고, 영상에 다시 붙으면 위에서 보기를 다시 보낸다', () => {
  const sent = []
  const p = { emitUIInteraction: (d) => { sent.push(d.payload.name ?? d.type); return true }, emitCommand: () => true }
  setStreamPlayer(p)
  noteSpeed(1200) // 다른 창이나 Unreal 쪽에서 바뀐 경우
  assert.equal(sendStreamCommand('camera.preset', { name: 'cells' }), false)
  assert.equal(sendStreamCommand('camera.free'), false)
  assert.equal(moveStreamCamera({ forward: 1 }), false)
  setStreamPlayer(null)
  setStreamPlayer(p)
  assert.deepEqual(sent, ['top', 'top'])
  noteSpeed(60)
  assert.equal(sendStreamCommand('camera.preset', { name: 'cells' }), true)
  setStreamPlayer(null)
})

test('2400배속도 시점을 막고, 1200배속으로 낮춰도 그대로 막힌다', () => {
  setStreamPlayer({ emitUIInteraction: () => true })
  sendStreamCommand('sim.speed', { x: 2400 })
  assert.equal(isCameraLocked(), true)
  assert.equal(lastSpeed(), 2400)
  sendStreamCommand('sim.speed', { x: 1200 })
  assert.equal(isCameraLocked(), true)
  sendStreamCommand('sim.speed', { x: 60 })
  assert.equal(isCameraLocked(), false)
  setStreamPlayer(null)
})
