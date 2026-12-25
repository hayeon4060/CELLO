import { mockFetch } from './mock.js'

// shortcut: 백엔드가 준비될 때까지 기본은 목업. 백엔드 붙일 때 .env.local 에 VITE_USE_MOCK=false
const USE_MOCK = import.meta.env.VITE_USE_MOCK !== 'false'

export class ApiError extends Error {
  constructor(status, code, message) {
    super(message)
    this.status = status
    this.code = code
  }
}

export async function api(path, { method = 'GET', body } = {}) {
  if (USE_MOCK) {
    await new Promise((r) => setTimeout(r, 120))
    try {
      return structuredClone(mockFetch(method, path, body))
    } catch (e) {
      throw new ApiError(e.status ?? 500, e.code ?? 'INTERNAL', e.message)
    }
  }
  const res = await fetch(`/api${path}`, {
    method,
    headers: { 'Content-Type': 'application/json', 'X-User': encodeURIComponent(currentUser()?.name ?? '') },
    body: body === undefined ? undefined : JSON.stringify(body),
  })
  const data = res.status === 204 ? null : await res.json().catch(() => null)
  if (!res.ok) throw new ApiError(res.status, data?.code ?? 'INTERNAL', data?.message ?? `요청 실패 (${res.status})`)
  return data
}

export const isMock = USE_MOCK

// 생산일은 오늘(한국 날짜). 샘플 데이터는 12/15 것뿐이다. 다른 날을 볼 때만 VITE_PLAN_DATE로 정한다
export const PLAN_DATE = import.meta.env.VITE_PLAN_DATE ?? (USE_MOCK ? '2026-12-15' : new Date().toLocaleDateString('sv-SE', { timeZone: 'Asia/Seoul' }))

// 로그인 사용자. 배포한 사람 기록(X-User)에 쓴다.
// shortcut: 로그인 API가 아직 없어 아이디·비밀번호를 확인하지 않는다. 백엔드에 로그인이 생기면 여기서 호출한다
const SAMPLE_USERS = { admin01: { name: '김관리' } }
export function currentUser() {
  try { return JSON.parse(sessionStorage.getItem('user')) } catch { return null }
}
export function login(id) {
  const u = { id, ...(SAMPLE_USERS[id] ?? { name: id }), loginAt: new Date().toISOString() }
  sessionStorage.setItem('user', JSON.stringify(u))
  return u
}
export function logout() {
  sessionStorage.removeItem('user')
}
