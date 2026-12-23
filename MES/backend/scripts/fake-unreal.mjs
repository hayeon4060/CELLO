// Unreal 없이 운영·미리보기 화면을 시험하는 가짜 Unreal (Node 18+).
// 백엔드의 /api/runs/active를 보고, 그 실행의 예상 사건을 조금 늦춰(지연 비율) 실제 시간에 맞춰 실적으로 보낸다.
// 사용: node scripts/fake-unreal.mjs [백엔드 주소=http://localhost:8080] [배속=60] [지연 비율=1.05]
// shortcut: 예상 사건 시각에 비율만 곱한다. 실제 Unreal 사건(AGV 정체 등)과는 다르다. 시연용·연동 점검용으로만 쓴다.
const base = process.argv[2] ?? 'http://localhost:8080'
const speed = Number(process.argv[3] ?? 60)
const slow = Number(process.argv[4] ?? 1.05)
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))

async function call(method, path, body) {
  const res = await fetch(base + path, { method, headers: { 'Content-Type': 'application/json' }, body: body && JSON.stringify(body) })
  if (res.status === 204) return null
  const text = await res.text()
  if (!res.ok) throw new Error(`${method} ${path} → ${res.status} ${text}`)
  return text ? JSON.parse(text) : null
}

async function play(run) {
  console.log(`실행 ${run.runId} (${run.kind}, ${run.strategy.strategyId}) 시작 · ${speed}배속 · 지연 ${slow}배`)
  const plan = await call('GET', `/api/runs/${run.runId}/plan-events`)
  const events = plan.events.map((e) => { const t = Math.round(e.t * slow); return { ...e, t, ...(e.dueSec != null && { marginSec: e.dueSec - t }) } }).sort((a, b) => a.t - b.t)
  await call('POST', `/api/runs/${run.runId}/start`, {})
  let seq = 0
  let i = 0
  for (let simT = 0; i < events.length; simT += speed) {
    const batch = []
    while (i < events.length && events[i].t <= simT) batch.push(events[i++])
    const active = await call('GET', '/api/runs/active')
    if (!active || active.runId !== run.runId) { console.log('실행이 중지됐어요'); return }
    await call('POST', `/api/runs/${run.runId}/actuals`, { seq: ++seq, events: batch, speed })
    process.stdout.write(`\r시뮬 ${String(Math.floor(simT / 3600) + 6).padStart(2, '0')}:${String(Math.floor(simT / 60) % 60).padStart(2, '0')} · 사건 ${i}/${events.length}`)
    await sleep(1000)
  }
  await call('POST', `/api/runs/${run.runId}/complete`, { status: 'completed', endT: events.at(-1).t, lastSeq: seq }).catch(() => {})
  console.log('\n끝')
}

for (;;) {
  try {
    const run = await call('GET', '/api/runs/active')
    if (run) await play(run)
  } catch (e) {
    console.error(e.message)
  }
  await sleep(2000)
}
