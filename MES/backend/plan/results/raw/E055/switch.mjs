// FactoryRun의 전환 규칙(CELLORunSwitch::Decide, PrepareNextRun, CELLORunFeed)을 그대로 옮긴 모의 Unreal로 실제 서버와 전환 시간을 잰다.
// 레벨 여는 시간은 실제 로그의 평균에 가까운 1.6초로 흉내 낸다. 실제 Unreal 값이 아니다.
// 사용: node switch.mjs <포트> <event|poll> <prep|noprep> <결과 json>
import { writeFileSync } from 'node:fs'
const [port, feed, prep, out] = process.argv.slice(2)
const B = `http://localhost:${port}/api`, LOAD = 1600, HOLD = 300
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const call = async (m, p, b) => { const r = await fetch(B + p, { method: m, headers: { 'Content-Type': 'application/json' }, body: b && JSON.stringify(b) }); if (r.status === 204) return null; const t = await r.text(); if (!r.ok) throw Object.assign(new Error(t), { status: r.status }); return t ? JSON.parse(t) : null }
let runId = '', started = false, finished = false, loading = false, requesting = false, polling = false, delay = 0, up = false, reloads = 0, starts = [], finishNow = false, world = 0, dirty = false, wrongStart = 0
async function open(next) { loading = true; reloads++; world++; await sleep(LOAD); runId = next2 ?? next; next2 = null; started = finished = requesting = polling = false; dirty = false; delay = 0; loading = false }
let next2 = null
function decide(a) { if (a === runId) return 'keep'; if (!started) return 'take'; if (!a && started && finished) return 'keep'; return 'reopen' }
async function poll() { polling = true; delay = up ? 5000 : 2000; const w = world; let a; try { a = (await call('GET', '/runs/active'))?.runId ?? '' } catch { a = null } if (w !== world) return; polling = false; if (a === null) return; const d = decide(a); if (d === 'take') runId = a; if (d === 'reopen') open(a) }
async function request() { requesting = true; const id = runId, w = world; const o = await call('GET', `/runs/${id}/work-orders`).catch(() => null); if (w !== world) return; if (id !== runId) return void (requesting = false); await call('GET', `/runs/${id}/layout`); if (w !== world) return; if (id !== runId) return void (requesting = false); requesting = false; if (!o) return; if (dirty) wrongStart++; started = dirty = true; play(id, w) }
async function play(id, w) { starts.push({ id, at: Date.now() }); await call('POST', `/runs/${id}/start`, {}).catch(() => {}); while (!finishNow) { await sleep(20); if (w !== world) return }
  const ev = (await call('GET', `/runs/${id}/plan-events`)).events; await call('POST', `/runs/${id}/actuals`, { seq: 1, events: ev, speed: 300 }); finished = true; await call('POST', `/runs/${id}/complete`, { status: 'completed', endT: ev.at(-1).t, lastSeq: 1 }).catch(() => {}); finishNow = false
  if (prep === 'prep') { await sleep(HOLD); if (w === world) { console.log; open('') } } }
setInterval(() => { if (loading) return; delay -= 10; if (delay <= 0 && !polling) poll(); if (!started && runId && !requesting) request() }, 10)
if (feed === 'event') { const w = new WebSocket(`ws://localhost:${port}/ws`, ['v12.stomp']); w.onopen = () => w.send('CONNECT\naccept-version:1.2\nhost:cello\nx-cello-client:unreal\nheart-beat:3000,5000\n\n\0'); w.onmessage = ({ data }) => { if (data.startsWith('CONNECTED')) { up = true; w.send('SUBSCRIBE\nid:0\ndestination:/topic/runs/active\n\n\0'); w.send('\n'); setInterval(() => w.send('\n'), 3000); delay = 0 } if (data.startsWith('MESSAGE')) delay = 0 } }
const calc = await call('POST', '/production-plans/2026-12-22/calculations', {})
const make = async (i) => { const r = calc.rows[i % 5]; return (await call('POST', '/previews', { calcId: calc.calcId, strategyId: r.strategyId, ruleSetVersion: r.ruleSetVersion, params: r.params, requiredOrderIds: r.requiredOrderIds })).runId }
const wait = async (id, ms = 15000) => { const t = Date.now(); while (Date.now() - t < ms) { const s = starts.find((x) => x.id === id); if (s) return s.at; await sleep(5) } return null }
await sleep(1500)
const res = { feed, prep, after: [], mid: [], burst: [] }, ids = []
for (let i = 0; i < 8; i++) { const t = Date.now(), id = await make(i); ids.push(id); const at = await wait(id); res.after.push(at && at - t); await sleep(200); finishNow = true; while (finishNow) await sleep(20); await sleep(HOLD + LOAD + 300 + Math.random() * 2000) }
const st = (await call('GET', '/operations/current')).unrealSilentSec
for (let i = 0; i < 4; i++) { const a = await make(i); await wait(a); await sleep(300 + Math.random() * 1500); const t = Date.now(), id = await make(i + 1); const at = await wait(id); res.mid.push(at && at - t) }
await sleep(300)
for (let i = 0; i < 3; i++) { const r0 = reloads, s0 = starts.length; await make(i); await sleep(150); await make(i + 1); await sleep(150); const t = Date.now(), id = await make(i + 2); const at = await wait(id); await sleep(1500); res.burst.push({ ms: at && at - t, reloads: reloads - r0, starts: starts.slice(s0).filter((s) => s.id === id).length }) }
const runs = await call('GET', '/stats/runs?from=2026-12-22&to=2026-12-22&type=preview'); const kpi = []
for (const id of ids) { const r = runs.find((x) => x.runId === id), c = await call('GET', `/runs/${id}/plan-vs-actual`); kpi.push({ id, status: r?.status, s: r?.deployment?.strategyId, c }) }
res.kpiSample = kpi.map(({ id, s, status, c }) => ({ id, s, status, c: JSON.stringify(c).slice(0, 400) })); res.dup = starts.length - new Set(starts.map((s) => s.id)).size; res.wrongStart = wrongStart; res.silent = st
writeFileSync(out, JSON.stringify(res, null, 1)); const m = (a) => (a.reduce((x, y) => x + y, 0) / a.length).toFixed(0)
console.log(feed, prep, '끝난 뒤 전환', m(res.after), JSON.stringify(res.after), '| 도중 전환', m(res.mid), '| 연속', JSON.stringify(res.burst), '| 중복 시작', res.dup, '더러운 시작', wrongStart, 'silent', st); process.exit(0)
