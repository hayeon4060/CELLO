// 장애·중복·연속 요청 시험(모의 Unreal). 서버와 클라이언트 사이에 중계기를 두어 연결을 끊는다.
// 사용: node faults.mjs <서버 포트> <방식 poll2|poll0.5|stomp|longpoll> <결과 json> <서버 재시작 명령>
import net from 'node:net'
import { spawnSync, spawn } from 'node:child_process'
import { writeFileSync } from 'node:fs'
const [port, mode, out, restartCmd] = process.argv.slice(2)
const real = `http://localhost:${port}`
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const LOAD = 1900 // 레벨 다시 열기 모의 시간(인기 님 로그 1.85~1.93초)
// --- 중계기 ---
let cut = false; const socks = new Set()
const proxy = net.createServer((c) => {
  if (cut) return c.destroy()
  const s = net.connect(Number(port), '127.0.0.1')
  for (const x of [c, s]) { socks.add(x); x.on('error', () => {}); x.on('close', () => { socks.delete(x); c.destroy(); s.destroy() }) }
  c.pipe(s); s.pipe(c)
}).listen(0)
await new Promise((r) => proxy.on('listening', r))
const base = `http://127.0.0.1:${proxy.address().port}`
const netDown = () => { cut = true; for (const s of socks) s.destroy() }
const netUp = () => { cut = false }
// --- 모의 Unreal: 한 번에 하나만 로드하고, 로드가 끝나면 현재 실행을 다시 확인한다 ---
const starts = []; let current = '', loading = false, alive = 0, dropHints = false, sendDup = null
async function open(id) { loading = true; const me = alive; await sleep(LOAD); loading = false; if (me !== alive) return; starts.push({ id, at: Date.now() }) }
function onActive(id) { if (!id || id === current || loading) return; current = id; open(id).then(() => check()) }
async function get(q = '', ms = 5000) { const r = await fetch(`${base}/api/runs/active${q}`, { signal: AbortSignal.timeout(ms) }); return r.status === 200 ? (await r.json()).runId : '' }
async function check() { try { onActive(await get()) } catch { } }
function boot() {
  const me = ++alive; current = ''; loading = false
  const on = () => me === alive
  if (mode.startsWith('poll')) (async () => { while (on()) { check(); await sleep(Number(mode.slice(4)) * 1000) } })()
  if (mode === 'stomp') {
    (async () => { while (on()) { check(); await sleep(5000) } })()
    const connect = () => {
      if (!on()) return
      const ws = new WebSocket(base.replace('http', 'ws') + '/ws', ['v12.stomp'])
      ws.onopen = () => ws.send('CONNECT\naccept-version:1.2\nhost:c\nheart-beat:0,0\n\n\0')
      ws.onmessage = (m) => {
        if (!on()) return ws.close()
        if (m.data.startsWith('CONNECTED')) { ws.send('SUBSCRIBE\nid:0\ndestination:/topic/runs/active\n\n\0'); check() }
        if (m.data.startsWith('MESSAGE') && !dropHints) { check(); if (sendDup) for (let i = 0; i < sendDup; i++) check() }
      }
      ws.onclose = () => setTimeout(connect, 1000)
    }
    connect()
  }
  if (mode === 'longpoll') (async () => {
    while (on()) { try { const id = await get(`?waitSec=5&known=${current}`, 8000); onActive(id); if (loading || !id) await sleep(loading ? 100 : 300) } catch { await sleep(1000) } }
  })()
}
// --- 요청 ---
let calc = await (await fetch(`${real}/api/calculations/latest?planDate=2026-12-22`)).json()
let k = 0
const ask = async () => { const r = calc.rows[k++ % 5]; const x = await fetch(`${real}/api/previews`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ calcId: calc.calcId, strategyId: r.strategyId, ruleSetVersion: r.ruleSetVersion, params: r.params, requiredOrderIds: r.requiredOrderIds }) }); return (await x.json()).runId }
const waitStart = async (id, ms) => { const t = Date.now(); while (Date.now() - t < ms) { const s = starts.find((x) => x.id === id); if (s) return s.at; await sleep(10) } return null }
const res = []
const note = (name, ok, ms, extra = '') => res.push({ mode, name, ok, ms, extra })
boot(); await sleep(1500)
await waitStart(await ask(), 9000)
if (!process.env.LATE) {
// 1 연속 전환
for (let i = 0; i < 6; i++) { const t = Date.now(); const id = await ask(); const at = await waitStart(id, 9000); note('순차 전환', !!at, at && at - t - LOAD) }
// 2 빠른 연속 요청 3건: 마지막 것이 남아야 한다
for (let i = 0; i < 3; i++) { const n = starts.length; const a = await ask(); await sleep(150); await ask(); await sleep(150); const t = Date.now(); const c = await ask(); const at = await waitStart(c, 12000); await sleep(300); note('연속 3건', !!at && starts.at(-1).id === c, at && at - t, `로드 ${starts.length - n}회`) }
// 3 네트워크 단절 중 요청, 3초 뒤 복구
for (let i = 0; i < 4; i++) { netDown(); await sleep(500); const id = await ask(); await sleep(2500); const t = Date.now(); netUp(); const at = await waitStart(id, 15000); note('단절 뒤 복구', !!at, at && at - t - LOAD) }
// 4 알림 유실 / 중복(이벤트 방식만)
if (mode === 'stomp') {
  for (let i = 0; i < 3; i++) { dropHints = true; const t = Date.now(); const id = await ask(); const at = await waitStart(id, 15000); dropHints = false; note('알림 유실', !!at, at && at - t - LOAD) }
  sendDup = 5; for (let i = 0; i < 3; i++) { const id = await ask(); await waitStart(id, 9000); await sleep(500); note('알림 중복 6회', starts.filter((s) => s.id === id).length === 1, null) } sendDup = null
}
// 5 Unreal 재시작: 진행 중인 실행을 다시 잡는다
for (let i = 0; i < 2; i++) { const id = await ask(); await waitStart(id, 9000); starts.length = 0; const t = Date.now(); boot(); const at = await waitStart(id, 9000); note('Unreal 재시작', !!at, at && at - t - LOAD) }
}
// 6 종료된 실행: 완료 처리한 뒤 새로 켠 Unreal은 시작하지 않아야 한다
const post = (p, b) => fetch(`${real}/api${p}`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(b ?? {}) })
for (let i = 0; i < 2; i++) { const id = await ask(); await waitStart(id, 9000); await post(`/runs/${id}/start`); const d = await post(`/runs/${id}/complete`, { status: 'completed', endT: 1, lastSeq: 0 }); starts.length = 0; boot(); await sleep(6500); note('종료된 실행 무시', d.ok && starts.length === 0, null, `완료 응답 ${d.status}`) }
// 7 서버 재시작: Unreal이 모르는 요청이 저장된 직후 서버가 죽는다. 서버가 돌아오면 그 실행을 시작해야 한다. 계산 결과는 서버 메모리에만 있어 다시 계산한다
for (let i = 0; i < 2; i++) {
  netDown(); const id = await ask()
  const p = spawn('bash', ['-c', restartCmd], { stdio: 'ignore' }); await new Promise((r) => p.on('close', r))
  let t = Date.now(); netUp(); let at = await waitStart(id, 15000); note('서버 재시작 전 요청 복구', !!at, at && at - t - LOAD)
  calc = await (await post('/production-plans/2026-12-22/calculations')).json()
  t = Date.now(); const n = await ask(); at = await waitStart(n, 15000); note('서버 재시작 뒤 새 요청', !!at, at && at - t - LOAD)
}
const count = {}; for (const s of starts) count[s.id] = (count[s.id] ?? 0) + 1
note('중복 시작 없음(마지막 구간)', Object.values(count).every((n) => n === 1), null)
writeFileSync(out, JSON.stringify(res, null, 1))
for (const r of res) console.log(Object.values(r).join(' | '))
process.exit(0)
