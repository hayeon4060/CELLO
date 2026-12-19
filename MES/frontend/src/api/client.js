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
    headers: { 'Content-Type': 'application/json', 'X-User': sessionStorage.getItem('user') ?? '김관리' },
    body: body === undefined ? undefined : JSON.stringify(body),
  })
  const data = res.status === 204 ? null : await res.json().catch(() => null)
  if (!res.ok) throw new ApiError(res.status, data?.code ?? 'INTERNAL', data?.message ?? `요청 실패 (${res.status})`)
  return data
}

export const isMock = USE_MOCK
