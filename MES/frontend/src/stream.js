// Unreal에 보내는 명령. Pixel Streaming 데이터 채널(emitUIInteraction)로 간다.
// 모양은 docs/06 §6.1: { type: 'camera.preset', payload: { name: 'overview' } }
// Unreal이 받는 것: camera.preset(overview·inbound·cells·outbound·top), camera.free, camera.move, camera.pan({ x, y, zoom }), camera.set({ x, y, z, yaw, pitch }), sim.pause, sim.resume, sim.speed({ x: 1~2400 }), sim.fastForward({ on })
// Unreal이 보내는 것: sim.state({ fastForward }) — 바뀔 때와 1초마다
let player = null
export const SIM_SPEEDS = [1, 10, 30, 60, 300, 600, 1200, 2400]
// 이 배속부터는 시점을 위에서 보기(top)로 고정한다. Unreal이 아니라 웹에서 막는다.
export const TOP_VIEW_SPEED = 1200
// 배속이 빠를수록 영상 프레임을 낮춰 받는다. 빠르면 장면이 어차피 건너뛰어서, 영상을 압축하고 보내는 일을 줄여 밀리지 않게 하는 편이 낫다.
export const fpsFor = (speed) => (speed >= TOP_VIEW_SPEED ? 15 : speed >= 300 ? 30 : 60)

// 마지막으로 안 배속. 새로고침해도 1200배속 이상의 잠금이 풀리지 않게 이 탭에 적어 둔다. 모르면 0
const SPEED_KEY = 'cello.simSpeed'
const store = globalThis.sessionStorage
let speed = Number(store?.getItem(SPEED_KEY)) || 0
let cameraLocked = speed >= TOP_VIEW_SPEED
const lockListeners = new Set()
const speedListeners = new Set()
export const isCameraLocked = () => cameraLocked
export const lastSpeed = () => speed
export function onCameraLock(listener) {
  lockListeners.add(listener)
  return () => lockListeners.delete(listener)
}

export function onSpeed(listener) {
  speedListeners.add(listener)
  return () => speedListeners.delete(listener)
}

// StreamView가 영상에 붙으면 넣고, 떨어지면 null로 비운다
export function setStreamPlayer(p) {
  player = p
  if (!p) return noteFast(false)
  sendFps()
  if (cameraLocked) sendTopView()
  const x = pendingSpeed
  pendingSpeed = null
  if (x) sendStreamCommand('sim.speed', { x })
  if (pendingFast) startFast()
}

// ▶를 누른 화면만 그 실행의 배속을 정한다. 영상이 아직 없으면 붙을 때 한 번만 보낸다
let pendingSpeed = null
export function startSpeed(x) {
  pendingSpeed = sendStreamCommand('sim.speed', { x }) ? null : x
  noteSpeed(x) // 영상이 붙기 전에도 버튼은 고른 배속을 보여 준다
}

// 빨리 감기("최대"). Unreal은 실행이 끝나면 스스로 끄므로, 골라 둔 동안에는 실행을 시작할 때마다 다시 켠다
let fastChosen = false
let fastOn = false // Unreal이 알려 준 실제 상태
let pendingFast = false
export const isFastChosen = () => fastChosen
export const isFastOn = () => fastOn
function noteFast(on) {
  if (on === fastOn) return
  fastOn = on
  speedListeners.forEach((f) => f())
}
export function pickFast(on) {
  if (!sendStreamCommand('sim.fastForward', { on })) return false
  fastChosen = on
  speedListeners.forEach((f) => f())
  return true
}
export function startFast() {
  pendingFast = fastChosen && !sendStreamCommand('sim.fastForward', { on: true })
}
export function readStreamMessage(text) {
  let m
  try { m = JSON.parse(text) } catch { return }
  if (m?.type === 'sim.state') noteFast(m.payload?.fastForward === true)
}

// 다음 안을 시작할 배속. 늘 60배에서 시작하고, 이 화면에서 버튼으로 고르면 새로고침할 때까지 그 배속을 잇는다
export const DEFAULT_SPEED = 60
let chosenSpeed = DEFAULT_SPEED
export const nextSpeed = () => chosenSpeed
export function pickStreamSpeed(x) {
  if (!sendStreamCommand('sim.speed', { x })) return false
  chosenSpeed = x
  return true
}

// 마지막으로 고른 시점. Unreal은 다음 안에도 시점을 이으므로, 영상 칸이 새로 떠도 버튼 표시를 맞춘다
const VIEW_KEY = 'cello.view'
let view = store?.getItem(VIEW_KEY) || 'overview'
export const lastView = () => view
function noteView(name) {
  if (name === view) return
  view = name
  store?.setItem(VIEW_KEY, name)
  viewListeners.forEach((f) => f())
}
// 위에서 보기(top)를 보는 중인가. 이때 끌기와 휠은 자유 시점으로 바꾸지 않고 위에서 본 채로 옮기고 확대한다
const viewListeners = new Set()
export const isTopView = () => cameraLocked || view === 'top'
export function onTopView(listener) {
  viewListeners.add(listener)
  return () => viewListeners.delete(listener)
}

const sendTopView = () => player?.emitUIInteraction({ type: 'camera.preset', payload: { name: 'top' } })

// Unreal이 영상을 보내는 최대 프레임. 배속을 모르면 Unreal의 값을 그대로 둔다
export function sendFps() {
  if (speed) player?.emitCommand?.({ 'WebRTC.Fps': fpsFor(speed) })
}

// 지금 배속을 안다(여기서 바꿨거나 Unreal이 알려 줬다). 프레임과 시점 잠금을 맞춘다
export function noteSpeed(x) {
  if (!x || x === speed) return
  speed = x
  store?.setItem(SPEED_KEY, String(x))
  sendFps()
  speedListeners.forEach((f) => f())
  const lock = x >= TOP_VIEW_SPEED
  if (lock === cameraLocked) return
  cameraLocked = lock
  if (lock) {
    noteView('top')
    sendTopView()
  }
  lockListeners.forEach((f) => f())
}

// 맵을 새로 열어 다음 안을 받게 한다. 이 키는 Unreal의 CELLOFactoryReset이 받는다
export function resetFactory() {
  const key = { code: 'F10', key: 'F10', keyCode: 121 }
  for (const type of ['keydown', 'keyup']) document.dispatchEvent(new KeyboardEvent(type, key))
}
export const streamOn = () => player != null

// 서버가 알려 준 Unreal의 배속. 새 탭이나 다른 창에서 바꾼 배속도 따라간다.
// 방금 여기서 바꿨으면 서버 값이 아직 옛날 것일 수 있어 잠깐 무시한다
const SERVER_LAG_MS = 8000
let clickedAt = -Infinity
export function followSpeed(x) {
  if (Date.now() - clickedAt > SERVER_LAG_MS) noteSpeed(x)
}

// 보냈으면 true. 영상이 아직 없으면 false (화면에서 "영상이 연결되면…" 안내)
export function sendStreamCommand(type, payload = {}) {
  if (!player) return false
  if (cameraLocked && type.startsWith('camera.')) return false // 어느 화면에서 보내든 1200배속 이상에서는 시점을 바꾸지 않는다
  if (player.emitUIInteraction({ type, payload }) === false) return false
  if (type === 'camera.preset') noteView(payload.name)
  else if (type === 'camera.pan') noteView('top')
  else if (type.startsWith('camera.') && view !== 'free') noteView('free')
  if (type === 'sim.speed') {
    clickedAt = Date.now()
    if (cameraLocked && payload.x === speed) sendTopView() // 같은 배속을 다시 누르면 어긋난 시점을 되돌린다
    noteSpeed(payload.x)
  }
  return true
}

// 자유 시점. 영상 위에서 끌거나 휠을 돌리면 Unreal 카메라가 움직인다.
// camera.move: forward·right·up은 카메라 높이의 배수, yaw·pitch는 도. 정해진 시점을 보던 중이면 Unreal이 그 자리에서 자유 시점으로 바꾼다.
const freeListeners = new Set()

// 자유 시점으로 바뀌면 불린다(카메라 버튼 줄의 표시를 맞추는 데 쓴다). 돌려주는 함수를 부르면 그만 듣는다.
export function onFreeCamera(listener) {
  freeListeners.add(listener)
  return () => freeListeners.delete(listener)
}

// 위에서 보기를 보는 중이면 그 시점 그대로 옮긴다. camera.pan: x·y는 화면 폭·높이의 배수, zoom은 0보다 크면 확대.
export function moveStreamCamera(delta, pan = {}) {
  if (isTopView()) return sendStreamCommand('camera.pan', pan)
  if (!sendStreamCommand('camera.move', delta)) return false
  freeListeners.forEach((f) => f())
  return true
}
