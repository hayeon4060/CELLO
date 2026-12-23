import { useEffect, useState } from 'react'
import { api, ApiError, isMock, PLAN_DATE } from './api/client.js'
import { resetFactory, streamOn } from './stream.js'
import { isUnrealLinked } from './unrealLink.js'
import { useApi } from './useApi.js'

// 안별 시뮬레이션: 백엔드 미리보기(PREVIEW)로 만들어서 운영 실적·생산계획 진행과 섞이지 않는다.
const RUNS = `/stats/runs?from=${PLAN_DATE}&to=${PLAN_DATE}&type=preview`
const POLL_MS = 5000
const isActive = (r) => ['READY', 'RUNNING', 'PAUSED'].includes(r.status)

// Unreal을 다른 PC에서 켜 두는 구성(.env.local의 VITE_UNREAL_REMOTE=true). 여기서 켜지 않고, 그 Unreal이 서버에서 안을 받아 간다
const REMOTE = import.meta.env?.VITE_UNREAL_REMOTE === 'true'

// 이 PC의 Unreal을 켜고 끄는 곳(scripts/unreal-launcher.js)
async function unreal(method, body) {
  // 따로 켠 Unreal은 직접 볼 수 없어서 영상·실행 보고·서버 신호로 안다(왼쪽 메뉴와 같은 기준)
  const sec = isMock || !REMOTE ? 0 : (await api('/operations/current')).unrealSilentSec
  if (isMock || REMOTE) return { silent: !isMock && !isUnrealLinked(sec), runId: null, alive: false, other: REMOTE, up: false, ready: false, openingSec: null, error: null }
  const res = await fetch('/local/unreal', { method, headers: { 'Content-Type': 'application/json' }, body: body && JSON.stringify(body) })
  const data = await res.json().catch(() => null)
  if (!res.ok) throw new ApiError(res.status, 'UNREAL', data?.message ?? 'Unreal 실행 서버 연결 실패')
  return data
}

/** 이 PC에서 도는 실행. 여기서 켜지 않은 Unreal은 서버의 최근 미리보기를 스스로 따라간다(/runs/active). */
export const findRunning = (local, runs) => runs?.find((r) => isActive(r) && (local?.alive ? r.runId === local.runId : local?.other))

/** 이 전략 그대로 실행을 만들고 Unreal을 켠다. 도는 중이면 새 미리보기를 만들지 않는다(만들면 돌던 실행이 끊긴다). path는 switchLoading.js 참고 */
export async function startRun(calcId, strategy, speed) {
  if (isMock) throw new ApiError(400, 'MOCK', '샘플 데이터: Unreal 실행 불가')
  const now = await unreal('GET')
  if (findRunning(now, await api(RUNS))) throw new ApiError(409, 'UNREAL', '다른 안 실행 중 · 종료 후 가능')
  const { runId } = await api('/previews', { method: 'POST', body: { calcId, ...strategy } })
  if (!now.alive && now.other) return { runId, path: 'B' }
  try {
    await unreal('POST', { runId, speed })
  } catch (e) {
    await abort(runId).catch(() => {}) // 못 켰으면 만든 실행을 남기지 않는다
    throw e
  }
  return { runId, path: 'A' }
}

// 계속 켜 두지 않는 설정이면 Unreal을 닫는다. 켜 두면 맵만 새로 연다. 30초 안에 안 열리면 서버가 Unreal을 새로 켠다
async function reset() {
  const before = await unreal('GET')
  if (!before.alive) return before // 따로 켠 Unreal은 끄지 않는다. 다음 안은 스스로 받아 간다
  if (!before.keep) return unreal('DELETE')
  const now = await unreal('PUT')
  resetFactory()
  return now
}

const abort = (runId) => api(`/runs/${runId}/complete`, { method: 'POST', body: { status: 'aborted' } })

export async function stopRun(runId) {
  await reset()
  await abort(runId)
}

/** 이 생산일의 안별 실행 목록(최근 것부터)과 지금 도는 실행 */
/** autoReset이면 한 안이 끝난 뒤 다음 안을 받게 맵을 새로 연다. 영상이 붙어 있는 화면에서만 켠다. */
export function useUnrealRuns(autoReset) {
  const { data, error, reload } = useApi(RUNS)
  const [local, setLocal] = useState(null)
  useEffect(() => {
    let on = true
    const poll = () => unreal('GET').then((s) => on && setLocal(s), () => on && setLocal(null))
    poll()
    const id = setInterval(() => { poll(); reload() }, POLL_MS)
    return () => { on = false; clearInterval(id) }
  }, [reload])
  const running = findRunning(local, data)
  const mine = data?.find((r) => r.runId === local?.runId)
  const ended = Boolean(local?.alive && mine && !isActive(mine))
  useEffect(() => {
    if (autoReset && ended && (!local.keep || streamOn())) reset().then(setLocal, () => {}) // 못 하면 다음 확인 때 다시 한다
  }, [ended, autoReset, local])
  // Unreal을 켜지 않은 채 남은 READY는 돌린 것으로 치지 않는다
  const runs = data?.filter((r) => r.status !== 'READY' || r === running)
  return { runs, all: data, running, local, error, reload: () => { unreal('GET').then(setLocal, () => {}); reload() } }
}

// 결과 비교 리셋: 그때까지의 실행을 비교 화면에서만 숨긴다. DB 기록은 지우지 않는다.
// shortcut: 이 브라우저에만 기억한다. 다른 PC에서도 같이 비워야 하면 DB로 옮긴다
const RESET_KEY = `cello.compareReset.${PLAN_DATE}`
export const readCompareReset = () => localStorage.getItem(RESET_KEY) ?? ''
export function resetCompare(runs, running) {
  const last = runs.find((r) => r !== running)?.runId ?? ''
  localStorage.setItem(RESET_KEY, last)
  return last
}
