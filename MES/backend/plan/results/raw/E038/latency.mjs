// 실행 요청(POST /previews)부터 감지까지의 시간을 여섯 방식으로 동시에 잰다. 화면이 있는 Unreal은 쓰지 않는 모의 클라이언트다.
// 같은 요청을 모든 방식이 함께 관찰하므로 요청 시점과 서버 상태가 같다. Unreal처럼 20ms(50장/초)마다만 일을 처리한다.
// 사용: node latency.mjs <서버> <요청 횟수> <결과 csv>
import { writeFileSync } from 'node:fs'
const [base, count, out] = [process.argv[2], Number(process.argv[3]), process.argv[4]]
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const now = () => performance.now()
const TICK = 20
const seen = {} // 방식별 { runId: 감지 시각 }
const active = async (q = '') => { const r = await fetch(`${base}/api/runs/active${q}`); return r.status === 204 ? '' : (await r.json()).runId }
let stop = false
const mark = (mode, id) => { seen[mode] ??= {}; if (id) seen[mode][id] ??= now() }

// 조회 방식: CELLOFactoryRun.cpp PollActive와 같이, 보낸 때부터 간격을 세고 응답 중에는 새로 보내지 않는다
async function poll(mode, sec) {
  let due = now() + Math.random() * sec * 1000
  let busy = false
  let got = null
  while (!stop) {
    await sleep(TICK)
    if (got !== null) { mark(mode, got); got = null }
    if (now() >= due && !busy) { busy = true; due = now() + sec * 1000; active().then((id) => { got = id }, () => {}).finally(() => { busy = false }) }
  }
}
// 이벤트 방식: 알림은 신호로만 쓰고, 실제 실행은 다시 조회해 확인한다
function stomp(mode) {
  return new Promise((ok) => {
    const ws = new WebSocket(base.replace('http', 'ws') + '/ws', ['v12.stomp'])
    ws.onopen = () => ws.send('CONNECT\naccept-version:1.2\nhost:cello\nheart-beat:0,0\n\n\0')
    let hint = false
    ws.onmessage = (m) => {
      if (m.data.startsWith('CONNECTED')) { ws.send('SUBSCRIBE\nid:0\ndestination:/topic/runs/active\n\n\0'); ok() }
      if (m.data.startsWith('MESSAGE')) hint = true
    }
    ;(async () => {
      let got = null
      while (!stop) {
        await sleep(TICK)
        if (got !== null) { mark(mode, got); got = null }
        if (hint) { hint = false; active().then((id) => { got = id }) }
      }
      ws.close()
    })()
  })
}
// 대기 응답 방식: 바뀔 때까지 서버가 답을 미룬다
async function longPoll(mode, waitSec) {
  let known = ''
  while (!stop) {
    const id = await active(`?waitSec=${waitSec}&known=${known}`)
    await sleep(Math.random() * TICK)
    known = id
    mark(mode, id)
  }
}
const calc = await (await fetch(`${base}/api/calculations/latest?planDate=2026-12-22`)).json()
const rows = calc.rows
const MODES = ['poll_2s', 'poll_1s', 'poll_0.5s', 'poll_0.2s', 'event_stomp', 'event_longpoll']
poll('poll_2s', 2); poll('poll_1s', 1); poll('poll_0.5s', 0.5); poll('poll_0.2s', 0.2)
await stomp('event_stomp'); longPoll('event_longpoll', 5)
await sleep(2500)
const lines = [['request_no', 'request_epoch_ms', 'run_id', 'strategy', 'post_reply_ms', ...MODES.map((m) => `${m}_ms`)].join(',')]
for (let i = 0; i < count; i++) {
  const r = rows[i % rows.length]
  await sleep(Math.random() * 400)
  const t0 = now()
  const epoch = Date.now()
  const res = await fetch(`${base}/api/previews`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ calcId: calc.calcId, strategyId: r.strategyId, ruleSetVersion: r.ruleSetVersion, params: r.params, requiredOrderIds: r.requiredOrderIds }) })
  const { runId } = await res.json()
  const posted = now() - t0
  await sleep(2150)
  lines.push([i + 1, epoch, runId, r.strategyId, posted.toFixed(1), ...MODES.map((m) => (seen[m]?.[runId] == null ? '' : (seen[m][runId] - t0).toFixed(1)))].join(','))
}
stop = true
writeFileSync(out, lines.join('\n') + '\n')
process.exit(0)
