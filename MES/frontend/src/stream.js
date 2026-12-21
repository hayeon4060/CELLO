// Unreal에 보내는 명령. Pixel Streaming 데이터 채널(emitUIInteraction)로 간다.
// 모양은 docs/06 §6.1: { type: 'camera.preset', payload: { name: 'overview' } }
// Unreal이 받는 것(PR 34): camera.preset(overview·inbound·cells·outbound), sim.pause, sim.resume, sim.speed({ x })
let player = null

// StreamView가 영상에 붙으면 넣고, 떨어지면 null로 비운다
export function setStreamPlayer(p) {
  player = p
}

// 보냈으면 true. 영상이 아직 없으면 false (화면에서 "영상이 연결되면…" 안내)
export function sendStreamCommand(type, payload = {}) {
  if (!player) return false
  return player.emitUIInteraction({ type, payload }) !== false
}
