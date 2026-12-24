// C안 설계 시험(모의 Unreal): 정기 조회 없이 STOMP 알림만 쓰고, 서버 상태는 필요할 때만 확인한다.
// 사용: node event.mjs <서버 포트> <event|poll2> <latency|fault|idle> <결과 json> [재시작 명령 | 서버pid db]
import net from 'node:net'
import { spawn, execSync } from 'node:child_process'
import { readFileSync, writeFileSync } from 'node:fs'
const [port, mode, what, out, a1, a2] = process.argv.slice(2)
const real = `http://localhost:${port}`
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const LOAD = what === 'latency' ? 0 : 1900
// 중계기: cut = 끊김을 알리며 닫힘, freeze = 아무 신호 없이 멈춤(랜선 뽑힘)
let cut = false, freeze = false; const socks = new Set()
const proxy = net.createServer((c) => {
  if (cut) return c.destroy()
  const s = net.connect(Number(port), '127.0.0.1')
  for (const x of [c, s]) { socks.add(x); x.on('error', () => {}); x.on('close', () => { socks.delete(x); if (!freeze) { c.destroy(); s.destroy() } }) }
  c.on('data', (d) => freeze || s.write(d)); s.on('data', (d) => freeze || c.write(d))
}).listen(0)
await new Promise((r) => proxy.on('listening', r))
const base = `http://127.0.0.1:${proxy.address().port}`
// ---- 모의 Unreal ----
let calls = 0, frames = 0, reloads = 0
let me = 0, current = '', loading = false, dirty = false, asking = false, link = 'down', dropNext = 0
let detected = {}, starts = [], ws = null
async function ask() {
  calls++
  const r = await fetch(`${base}/api/runs/active`, { signal: AbortSignal.timeout(5000) })
  return r.status === 200 ? (await r.json()).runId : ''
}
// 알림은 "다시 확인하라"는 신호다. 확인·로드 중에 온 알림은 표시해 두었다가 끝난 뒤 한 번만 다시 확인한다
async function check() {
  if (asking || loading) { dirty = true; return }
  asking = true; dirty = false
  const k = me
  let id = null
  try { id = await ask() } catch { }
  if (k !== me) return
  asking = false
  if (id !== null && id !== current) {
    current = id
    if (id) detected[id] ??= Date.now()
    loading = true; reloads++; await sleep(LOAD); if (k !== me) return
    loading = false
    if (id) { starts.push({ id, at: Date.now() }); await fetch(`${base}/api/runs/${id}/start`, { method: 'POST' }).catch(() => {}) }
  }
  if (dirty) check()
}
function connect(k, wait = 500) {
  if (k !== me) return
  const w = ws = new WebSocket(base.replace('http', 'ws') + '/ws', ['v12.stomp'])
  let last = Date.now(), beat = null, closed = false
  const lost = () => { if (closed) return; closed = true; clearInterval(beat); if (k === me) link = 'down'; try { w.close() } catch { } setTimeout(() => connect(k, Math.min(wait * 2, 5000)), wait) }
  const guard = setTimeout(() => link === 'up' || lost(), 5000)
  w.onopen = () => w.send('CONNECT\naccept-version:1.2\nhost:cello\nx-cello-client:unreal\nheart-beat:3000,5000\n\n\0')
  w.onmessage = ({ data }) => {
    last = Date.now(); frames++
    if (data.startsWith('CONNECTED')) {
      clearTimeout(guard); link = 'up'; wait = 500
      w.send('SUBSCRIBE\nid:0\ndestination:/topic/runs/active\n\n\0')
      check(); setTimeout(() => k === me && !closed && check(), 1000) // 구독이 등록되는 사이에 온 요청까지 잡는다(연결당 두 번)
      w.send('\n'); beat = setInterval(() => { if (Date.now() - last > 12000) return lost(); if (w.readyState === 1) w.send('\n') }, 3000)
    }
    if (data.startsWith('MESSAGE')) { if (dropNext > 0) { dropNext--; return } check() }
  }
  w.onclose = lost; w.onerror = () => {}
}
function boot() {
  const k = ++me; current = ''; loading = asking = dirty = false; link = 'down'
  try { ws?.close() } catch { }
  if (mode !== 'poll2') connect(k)
  if (mode === 'event') return
  ;(async () => { await sleep(Math.random() * 2000); while (k === me) { check(); const t = Date.now(); while (k === me && Date.now() - t < (mode === 'hybrid' && link === 'up' ? 5000 : 2000)) await sleep(50) } })()
}
// ---- 요청 ----
const J = (p, b) => fetch(`${real}/api${p}`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(b ?? {}) })
const calcNow = async () => (await J('/production-plans/2026-12-22/calculations')).json()
let calc = await (await fetch(`${real}/api/calculations/latest?planDate=2026-12-22`)).json().catch(() => null)
if (!calc?.rows) calc = await calcNow()
let n = 0
const request = async () => { const r = calc.rows[n++ % 5]; return (await (await J('/previews', { calcId: calc.calcId, strategyId: r.strategyId, ruleSetVersion: r.ruleSetVersion, params: r.params, requiredOrderIds: r.requiredOrderIds })).json()).runId }
const until = async (f, ms) => { const t = Date.now(); while (Date.now() - t < ms) { const v = f(); if (v) return v; await sleep(5) } return null }
const linked = async () => { const s = (await (await fetch(`${real}/api/operations/current`)).json()).unrealSilentSec; return s != null && s <= 10 }
const res = []
const note = (name, ok, ms = null, extra = '') => { res.push({ mode, name, ok, ms, extra }); console.log([mode, name, ok, ms, extra].join(' | ')) }
const tried = async (name, id, t, ms = 20000) => { const at = await until(() => detected[id], ms); await until(() => starts.some((s) => s.id === id), 6000); await sleep(200); note(name, !!at && starts.filter((s) => s.id === id).length === 1, at && at - t) }
boot(); await sleep(3500)
if (what === 'latency') {
  const v = []
  for (let i = 0; i < 34; i++) { await sleep(100 + Math.random() * 2000); const t = Date.now(); const id = await request(); const at = await until(() => detected[id], 6000); v.push({ epoch: t, id, ms: at && at - t }) }
  writeFileSync(out, JSON.stringify(v)); const s = v.map((x) => x.ms).filter((x) => x != null).sort((a, b) => a - b)
  console.log(mode, 'n', s.length, 'miss', v.length - s.length, 'mean', s.reduce((a, b) => a + b) / s.length, 'med', s[Math.floor(s.length / 2)], 'p95', s[Math.ceil(s.length * 0.95) - 1], 'max', s.at(-1))
  process.exit(0)
}
if (what === 'idle') {
  const cpu = () => { const f = readFileSync(`/proc/${a1}/stat`, 'utf8').split(') ')[1].split(' '); return (Number(f[11]) + Number(f[12])) * 10 }
  const q = () => Number(execSync(`psql -h localhost -p 15432 -U cello ${a2} -Atc "select coalesce(sum(calls),0) from pg_stat_statements s join pg_database d on d.oid=s.dbid where datname='${a2}' and query ilike '%from sim_run%' and query not ilike '%pg_stat%'"`))
  await request(); await sleep(25000) // 준비용 요청의 재발행이 끝날 때까지 기다린다
  const [c, k, f, d] = [cpu(), calls, frames, q()]; await sleep(30000)
  const r = { mode, httpPerMin: (calls - k) * 2, framesPerMin: (frames - f) * 2, queriesPerMin: (q() - d) * 2, cpuPct: (cpu() - c) / 300, rssMb: Number(readFileSync(`/proc/${a1}/status`, 'utf8').match(/VmRSS:\s+(\d+)/)[1]) / 1024 }
  writeFileSync(out, JSON.stringify(r)); console.log(JSON.stringify(r)); process.exit(0)
}
for (let i = 0; i < 5; i++) { const t = Date.now(); await tried('차례로 전환', await request(), t); await sleep(Math.random() * 1500) }
for (let i = 0; i < 3; i++) { const r0 = reloads; await request(); await sleep(150); await request(); await sleep(150); const t = Date.now(); const id = await request(); await tried('0.15초 간격 3건', id, t); res.at(-1).extra = `레벨 ${reloads - r0}회` }
for (let i = 0; i < 3; i++) { cut = true; for (const s of socks) s.destroy(); await sleep(300); const id = await request(); await sleep(2700); cut = false; await tried('연결 끊김 중 요청(복구 뒤)', id, Date.now()) }
{ freeze = true; const id = await request(); const t = Date.now(); let off = null; while (Date.now() - t < 26000 && off === null) { if (!(await linked())) off = Date.now() - t; await sleep(200) } note('무응답 단절을 연결 안 됨으로 표시', off !== null, off); const f = Date.now(); freeze = false; for (const s of socks) s.destroy(); await tried('무응답 단절 뒤 복구', id, f); note('복구 뒤 연결됨 표시', await linked()) }
if (mode !== 'poll2') for (let i = 0; i < 2; i++) { dropNext = 1; const t = Date.now(); await tried('알림 1회 유실', await request(), t) }
for (let i = 0; i < 2; i++) { const id = await request(); await until(() => starts.some((s) => s.id === id), 9000); starts = []; delete detected[id]; const t = Date.now(); boot(); await tried('Unreal 재시작', id, t) }
{ const id = await request(); await until(() => starts.some((s) => s.id === id), 9000); await sleep(200); const t = Date.now(); await J(`/runs/${id}/complete`, { status: 'aborted' }); const ok = await until(() => current === '', 9000); note('웹에서 중지하면 기다림으로', !!ok, Date.now() - t); await sleep(2500); starts = []; boot(); await sleep(4500); note('끝난 실행은 시작하지 않음', starts.length === 0) }
{ cut = true; for (const s of socks) s.destroy(); const id = await request(); const p = spawn('bash', ['-c', a1], { stdio: 'ignore' }); await new Promise((r) => p.on('close', r)); cut = false; await tried('서버 재시작 전 요청', id, Date.now()); calc = await calcNow(); const t = Date.now(); await tried('서버 재시작 뒤 새 요청', await request(), t) }
note('유휴 때 연결됨 표시 유지', (await sleep(12000), await linked()))
writeFileSync(out, JSON.stringify(res, null, 1)); process.exit(0)
