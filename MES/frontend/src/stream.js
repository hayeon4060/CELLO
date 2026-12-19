// Unreal에 보내는 명령(카메라 시점 등). 실제로는 Pixel Streaming 데이터 채널로 간다.
// 받을 모양: { type: 'camera.preset', preset } / { type: 'camera.followAgv', direction }
// shortcut: 영상이 아직 없어 보내지 않고 false. 명령 이름은 인기님 CELLO-123과 맞춘 뒤 확정, 연결은 CELLO-95
export const sendStreamCommand = () => false
