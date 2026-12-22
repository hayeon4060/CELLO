// ▶(운영 시작)를 누른 뒤 새 실행이 화면에 보일 때까지의 상태. 화면 코드 없이 여기서만 정하고 switchLoading.test.js로 확인한다.
// sending(안 보내는 중) → waiting(Unreal이 받기를 기다림) → frame(새 영상 기다림) → null(닫음). 안 되면 failed 또는 novideo.
// path: A = 웹이 Unreal을 켬, B = 따로 켠 Unreal이 받음, C = 대시보드 운영 시작

// 임시값(초): slow = 늦는다고 안내, over = 그만 기다림. 실제 Unreal로 재 보고 고친다
export const LIMITS = { A: { slow: 40, over: 90 }, B: { slow: 10, over: 30 }, C: { slow: 10, over: 30 }, frame: { slow: 10, over: 30 } }

const STARTED = ['RUNNING', 'PAUSED', 'COMPLETED']
const fail = (s, text, more) => ({ ...s, phase: 'failed', text, retry: s.path !== 'C', late: false, ...more })

export const limitOf = (s) => LIMITS[s.phase === 'frame' ? 'frame' : s.path]
export const isWaiting = (s) => ['sending', 'waiting', 'frame'].includes(s?.phase)

function onStatus(s, status) {
  if (status === 'FAILED') return fail(s, 'Unreal이 실행하지 못했어요')
  if (status === 'STOPPED' && s.done) return s // 벌써 끝까지 돌아서 목록에서 빠진 것
  if (status === 'STOPPED') return fail(s, s.path === 'C' ? '운영이 중지됐어요' : '다른 창에서 멈췄거나 다른 안으로 바꿨어요', { retry: false })
  if (!STARTED.includes(status)) return s
  // 시간이 지나 실패로 보였어도 늦게 시작하면 다시 진행으로 돌린다
  const next = s.phase === 'waiting' || s.late ? { ...s, phase: 'frame', waited: 0, late: false } : s
  return status === 'COMPLETED' ? { ...next, done: true } : next
}

export function step(s, e) {
  if (e.type === 'begin') return { phase: 'sending', runId: null, path: null, args: e.args, waited: 0, misses: 0 }
  if (e.type === 'close') return null
  if (!s) return s
  if (e.type === 'fail') return fail(s, e.text)
  if (e.type === 'made') return { ...s, phase: 'waiting', runId: e.runId, path: e.path }
  if (!s.runId || (s.phase === 'failed' && !s.late)) return s
  switch (e.type) {
    case 'status': return onStatus(s, e.status)
    case 'runs': { // 5초마다 부르는 실행 목록. 실시간 연결이 끊겼을 때 대신 쓴다
      const mine = e.runs.find((r) => r.runId === s.runId)
      if (mine) return onStatus({ ...s, misses: 0 }, mine.status)
      return s.misses >= 1 ? onStatus(s, 'STOPPED') : { ...s, misses: s.misses + 1 }
    }
    case 'local':
      if (s.path !== 'A' || !e.local) return s
      if (e.local.alive) return { ...s, wasAlive: true, warn: e.local.error }
      if (!s.wasAlive) return s
      return s.done ? null : fail(s, e.local.error ?? 'Unreal이 꺼졌어요')
    case 'tick': {
      if (!isWaiting(s)) return s
      const waited = s.waited + 1
      if (waited < limitOf(s).over) return { ...s, waited }
      return s.phase === 'frame' ? { ...s, phase: 'novideo' } : fail(s, 'Unreal이 시작했다는 소식이 없어요', { late: true })
    }
    case 'frame': return s.phase === 'frame' || s.phase === 'novideo' ? null : s
    case 'reconnect': return { ...s, phase: 'frame', waited: 0 }
    default: return s
  }
}
