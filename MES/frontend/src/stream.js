// Unreal에 보내는 명령. Pixel Streaming 데이터 채널(emitUIInteraction)로 간다.
// 모양은 docs/06 §6.1: { type: 'camera.preset', payload: { name: 'overview' } }
// Unreal이 받는 것: camera.preset(overview·inbound·cells·outbound·top), camera.free, camera.move, camera.set({ x, y, z, yaw, pitch }), sim.pause, sim.resume, sim.speed({ x: 1~1200 })
let player = null
export const SIM_SPEEDS = [1, 10, 60, 300, 600, 1200]
// 이 배속부터는 시점을 위에서 보기(top)로 고정한다. Unreal이 아니라 웹에서 막는다.
export const TOP_VIEW_SPEED = 1200
let cameraLocked = false
const lockListeners = new Set()
export const isCameraLocked = () => cameraLocked
export function onCameraLock(listener) {
  lockListeners.add(listener)
  return () => lockListeners.delete(listener)
}

// StreamView가 영상에 붙으면 넣고, 떨어지면 null로 비운다
export function setStreamPlayer(p) {
  player = p
}

// 맵을 새로 열어 다음 안을 받게 한다. 이 키는 Unreal의 CELLOFactoryReset이 받는다
export function resetFactory() {
  const key = { code: 'F10', key: 'F10', keyCode: 121 }
  for (const type of ['keydown', 'keyup']) document.dispatchEvent(new KeyboardEvent(type, key))
}
export const streamOn = () => player != null

// 보냈으면 true. 영상이 아직 없으면 false (화면에서 "영상이 연결되면…" 안내)
export function sendStreamCommand(type, payload = {}) {
  if (!player) return false
  if (player.emitUIInteraction({ type, payload }) === false) return false
  if (type === 'sim.speed') {
    cameraLocked = payload.x >= TOP_VIEW_SPEED
    lockListeners.forEach((f) => f())
    if (cameraLocked) player.emitUIInteraction({ type: 'camera.preset', payload: { name: 'top' } })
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

export function moveStreamCamera(delta) {
  if (cameraLocked || !sendStreamCommand('camera.move', delta)) return false
  freeListeners.forEach((f) => f())
  return true
}
