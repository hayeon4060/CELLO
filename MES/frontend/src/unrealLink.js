import { streamOn } from './stream.js'

// Unreal이 붙어 있는지. 셋 중 하나면 연결된 것으로 본다:
// 영상이 나온다 · 실행 보고가 10초 안에 왔다 · 서버가 받은 Unreal 연결 신호가 10초 안이다.
// 서버 신호(unrealSilentSec)만 보면, 그 신호를 보내지 않는 Unreal은 돌고 있어도 "연결 안 됨"이 된다.
const LOST_SEC = 10
let reportedAt = -Infinity

export const noteUnrealReport = (now = Date.now()) => { reportedAt = now }

export function isUnrealLinked(serverSilentSec, now = Date.now()) {
  if (streamOn() || now - reportedAt <= LOST_SEC * 1000) return true
  return serverSilentSec != null && serverSilentSec <= LOST_SEC
}
