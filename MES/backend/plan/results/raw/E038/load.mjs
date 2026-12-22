// 요청이 없을 때 한 방식만 돌려 서버 CPU·메모리·DB 조회를 잰다. 사용: node load.mjs <서버> <서버 pid> <db> <방식> <초>
import { execSync } from 'node:child_process'
import { readFileSync } from 'node:fs'
const [base, pid, db, mode, secs] = process.argv.slice(2)
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const cpu = () => { const f = readFileSync(`/proc/${pid}/stat`, 'utf8').split(') ')[1].split(' '); return (Number(f[11]) + Number(f[12])) * 10 }
const rss = () => Number(readFileSync(`/proc/${pid}/status`, 'utf8').match(/VmRSS:\s+(\d+)/)[1]) / 1024
const sql = (q) => execSync(`psql -h localhost -p 15432 -U cello ${db} -Atc "${q}"`).toString().trim()
const Q = `select coalesce(sum(calls),0)||' '||coalesce(round(sum(total_exec_time)::numeric,1),0) from pg_stat_statements s join pg_database d on d.oid=s.dbid where datname='${db}' and query ilike '%sim_run%' and query not ilike '%pg_stat%'`
let calls = 0, bytes = 0, stop = false
const get = async (q = '') => { calls++; const r = await fetch(`${base}/api/runs/active${q}`); const t = await r.text(); bytes += t.length; return r.status === 200 ? JSON.parse(t).runId : '' }
const poll = async (s) => { while (!stop) { const t = Date.now(); await get(); await sleep(Math.max(0, s * 1000 - (Date.now() - t))) } }
if (mode.startsWith('poll_')) poll(Number(mode.slice(5)))
if (mode === 'stomp_5') {
  const ws = new WebSocket(base.replace('http', 'ws') + '/ws', ['v12.stomp'])
  ws.onopen = () => { ws.send('CONNECT\naccept-version:1.2\nhost:c\nheart-beat:0,0\n\n\0') }
  ws.onmessage = (m) => m.data.startsWith('CONNECTED') && ws.send('SUBSCRIBE\nid:0\ndestination:/topic/runs/active\n\n\0')
  poll(5)
}
if (mode === 'longpoll_5') (async () => { let k = ''; while (!stop) k = await get(`?waitSec=5&known=${k}`) })()
await sleep(3000)
const [c0, q0, n0, b0] = [cpu(), sql(Q).split(' ').map(Number), calls, bytes]
let peak = 0
for (let i = 0; i < secs; i++) { await sleep(1000); peak = Math.max(peak, rss()) }
const [c1, q1] = [cpu(), sql(Q).split(' ').map(Number)]
const m = 60 / secs
console.log([mode, secs, ((calls - n0) * m).toFixed(0), ((q1[0] - q0[0]) * m).toFixed(0), ((q1[1] - q0[1]) * m).toFixed(1), ((c1 - c0) * m).toFixed(0), ((c1 - c0) / secs / 10).toFixed(2), peak.toFixed(0)].join(','))
process.exit(0)
