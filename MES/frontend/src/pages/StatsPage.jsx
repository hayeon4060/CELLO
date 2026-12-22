import { useState } from 'react'
import { PLAN_DATE } from '../api/client.js'
import PlanCompare from '../components/PlanCompare.jsx'
import TopbarSlot from '../components/TopbarSlot.jsx'
import { Loading, Pager, Stat } from '../components/ui.jsx'
import { minText, toMin } from '../format.js'
import { useApi } from '../useApi.js'

const STATUS = { RUNNING: '실행 중', COMPLETED: '완료', STOPPED: '중지', FAILED: '실패' }
const CAUSE_LIMIT = 30 // 완료 시각 차이가 30분 이상이면 주황
const BOTTLENECK = 0.9
const PAGE = 4
const shortCell = (id) => id.replace('-0', '')
const addDays = (iso, n) => new Date(Date.parse(`${iso}T00:00:00Z`) + n * 86400000).toISOString().slice(0, 10)
const signed = (n) => `${n > 0 ? '+' : ''}${n}분`
const byWho = (d) => (d.method === 'AUTO' ? '05:50 자동 배포' : `${d.deployedBy} ${d.deployedAt.slice(11, 16)}`)
// 기간: 하루 1회 운영이라 "최근 4회" = 최근 4일
const PERIODS = { recent4: ['최근 4회', addDays(PLAN_DATE, -3)], week: ['이번 주', addDays(PLAN_DATE, -6)], month: ['이번 달', `${PLAN_DATE.slice(0, 8)}01`] }
const diffOf = (r) => (r.actualLastCompleteAt ? toMin(r.actualLastCompleteAt) - toMin(r.planLastCompleteAt) : null)
const statusText = (r) => (r.status === 'COMPLETED' ? `완료 · ${r.actualLastCompleteAt}` : r.status === 'STOPPED' ? `중지 · ${r.completed}/${r.plan.vehicles}대에서` : `${STATUS[r.status] ?? r.status} · ${r.completed}/${r.plan.vehicles}대`)

export default function StatsPage() {
  const [period, setPeriod] = useState('recent4')
  const from = PERIODS[period][1]
  const runs = useApi(`/stats/runs?from=${from}&to=${PLAN_DATE}&type=operation`)
  const accuracy = useApi(`/stats/estimate-accuracy?from=${from}&to=${PLAN_DATE}`)
  const [picked, setPicked] = useState(null)
  const [page, setPage] = useState(0)
  const [view, setView] = useState('compare')

  const run = runs.data?.find((r) => r.runId === picked) ?? runs.data?.[0]
  const top = (
    <TopbarSlot>
      <label className="small muted">최근 실행 <select className="select" value={period} onChange={(e) => { setPeriod(e.target.value); setPage(0) }}>{Object.entries(PERIODS).map(([k, [label]]) => <option key={k} value={k}>{label}</option>)}</select></label>
      {run && <CsvButton runId={run.runId} />}
    </TopbarSlot>
  )
  if (!runs.data || !accuracy.data) return <>{top}<Loading error={runs.error ?? accuracy.error} onRetry={() => { runs.reload(); accuracy.reload() }} /></>
  const recent3 = accuracy.data.filter((a) => a.status === 'COMPLETED' && a.completeDiffMin != null).slice(0, 3)
  const avgDiff = recent3.length ? Math.round(recent3.reduce((s, a) => s + a.completeDiffMin, 0) / recent3.length) : null
  const pages = Math.max(1, Math.ceil(runs.data.length / PAGE))
  const shown = runs.data.slice(page * PAGE, page * PAGE + PAGE)

  return (
    <div className="page stats">
      {top}
      <section className="card">
        <div className="card-head"><h2>실행 이력</h2><span className="muted small">완료 시각 차이 = Unreal 실적 완료 − 백엔드 계획 완료 (분)</span></div>
        <table className="table roomy">
          <thead><tr><th>실행</th><th>생산일</th><th>계획</th><th>배포안 · 고른 방식</th><th>상태</th><th className="num">22:00 넘김 · 연장</th><th className="num">완료 시각 차이</th></tr></thead>
          <tbody>
            {shown.map((r) => {
              const diff = diffOf(r)
              return (
                <tr key={r.runId} className={r === run ? 'selected' : ''} style={r === run ? { boxShadow: 'inset 3px 0 0 #2563eb' } : undefined} tabIndex={0} onClick={() => setPicked(r.runId)} onKeyDown={(e) => e.key === 'Enter' && setPicked(r.runId)} aria-selected={r === run}>
                  <td><b>{r.runId}</b></td><td>{r.planDate.slice(5)}{r.planDate === PLAN_DATE && ' (D1)'}</td><td>{r.plan.lines}건 · {r.plan.vehicles}대</td>
                  <td>{r.deployment.label} <span className="muted small">· {byWho(r.deployment)}</span></td>
                  <td>{statusText(r)}</td>
                  <td className="num">{r.status === 'COMPLETED' ? `${r.overLimitCount}대 · ${Math.round(r.overtimeSec / 60)}분` : '-'}</td>
                  <td className={`num strong ${diff >= CAUSE_LIMIT ? 'late-text' : ''}`}>{diff == null ? '-' : signed(diff)}</td>
                </tr>
              )
            })}
            {!runs.data.length && <tr><td colSpan={7} className="muted center">이 기간에 운영 기록이 없어요</td></tr>}
          </tbody>
        </table>
        <div className="card-foot">
          <span className="muted small">{runs.data.length ? `${page * PAGE + 1}–${Math.min(runs.data.length, (page + 1) * PAGE)}` : 0} / {runs.data.length}회 · 행을 누르면 아래가 그 실행으로 바뀌어요</span>
          <Pager page={page} pages={pages} onPage={setPage} />
        </div>
      </section>

      {run && (
        <div className="sec-row">
          <h2 className="sec-title">계획 vs 실적 · {run.runId} · {run.deployment.label} <small className="muted">{run.planDate.slice(5)}{run.planDate === PLAN_DATE && ' (D1)'} · {run.plan.lines}건 · {run.plan.vehicles}대 · {statusText(run)}</small></h2>
          <div>{[['compare', '어디서 달라졌나'], ['summary', '가동률·정확도']].map(([k, label]) => <button type="button" key={k} className={`btn small ${view === k ? 'primary' : ''}`} aria-pressed={view === k} onClick={() => setView(k)}>{label}</button>)}</div>
        </div>
      )}
      {run && view === 'compare' && <PlanCompare key={run.runId} run={run} />}
      {run && view === 'summary' && <RunDetail key={run.runId} run={run} runs={runs.data} accuracy={accuracy.data} avgDiff={avgDiff} avgN={recent3.length} />}
    </div>
  )
}

function RunDetail({ run, runs, accuracy, avgDiff, avgN }) {
  const cells = useApi(`/stats/cell-util?from=${run.planDate}&to=${run.planDate}`)
  const lead = useApi(`/stats/lead-time?from=${run.planDate}&to=${run.planDate}&groupBy=model`)
  const pva = useApi(`/runs/${run.runId}/plan-vs-actual?sort=diff&limit=100`)
  const models = useApi('/master/models')
  if (!cells.data || !lead.data || !pva.data || !models.data) return <Loading error={cells.error ?? lead.error ?? pva.error ?? models.error} onRetry={() => { cells.reload(); lead.reload(); pva.reload(); models.reload() }} />

  const util = cells.data.cells
  const avgUtil = util.reduce((s, c) => s + c.actualUtil, 0) / util.length
  const best = util.reduce((m, c) => (c.actualUtil > m.actualUtil ? c : m), util[0])
  const count = lead.data.reduce((s, l) => s + l.count, 0)
  const avg = (k) => (count ? Math.round(lead.data.reduce((s, l) => s + l[k] * l.count, 0) / count) : 0)
  const agvSec = pva.data.reduce((s, v) => s + v.causes.filter((c) => c.kind === 'agvBlock').reduce((a, c) => a + c.sec, 0), 0)
  const maxAbs = Math.max(30, ...accuracy.map((a) => Math.abs(a.completeDiffMin ?? 0)))
  const diff = diffOf(run)
  const dep = (id) => runs.find((r) => r.runId === id)?.deployment
  const leadOf = Object.fromEntries(lead.data.map((l) => [l.model, l]))

  return (
    <>
      <div className="stat-row five">
        <Stat label="22:00 넘김 (계획 → 실적)" value={`${run.planOverLimitCount ?? 0}대 → ${run.overLimitCount}대${run.status === 'RUNNING' ? ' (예상)' : ''}`} sub={run.status === 'RUNNING' ? `실행 중 · 계획 마지막 완료 ${run.planLastCompleteAt}` : run.overtimeSec ? `연장 ${minText(run.overtimeSec)}` : '연장 없음'} />
        <Stat label="계산 정확도 (완료 시각 차이)" value={diff == null ? '-' : signed(diff)} tone={diff >= CAUSE_LIMIT ? 'warn' : ''} sub={avgDiff == null ? '완료된 실행이 없어요' : `최근 3회 평균 ${signed(avgDiff)} ${avgDiff > 0 ? '늦음' : ''}`} />
        <Stat label="평균 리드타임" value={`${avg('actualMin')}분`} sub={`계획 대비 ${signed(avg('actualMin') - avg('planMin'))}`} />
        <Stat label="셀 평균 가동률" value={`${Math.round(avgUtil * 100)}%`} sub={`최고 ${shortCell(best.cellId)} ${Math.round(best.actualUtil * 100)}%`} />
        <Stat label="AGV 정체 시간" value={agvSec >= 3600 ? `${(agvSec / 3600).toFixed(1)}시간` : minText(agvSec)} sub="AGV 겹침 대기 합" />
      </div>

      <div className="stats-grid">
        <section className="card">
          <div className="card-head"><h2>셀별 가동률 · {run.runId}</h2><span className="legend-mini"><i style={{ background: '#93c5fd' }} />계획 <i style={{ background: '#1d4ed8' }} />실적</span></div>
          <ul className="hbars">
            {util.map((c) => (
              <li key={c.cellId}>
                <b>{shortCell(c.cellId)}</b>
                <span className="pair">
                  <span style={{ width: `${c.planUtil * 100}%`, background: '#93c5fd' }} />
                  <span style={{ width: `${c.actualUtil * 100}%`, background: c.actualUtil >= BOTTLENECK ? '#b91c1c' : '#1d4ed8' }} />
                </span>
                <span className="muted small">{Math.round(c.actualUtil * 100)}%</span>
              </li>
            ))}
          </ul>
          <p className="muted small">병목 의심 기준 90% · 빨간 막대 = 실적 가동률 90% 이상</p>
        </section>

        <section className="card">
          <div className="card-head"><h2>계산 정확도 · 최근 실행</h2><span className="muted small">실적 완료 − 계획 완료</span></div>
          <ul className="acc">
            {[...accuracy].reverse().map((a) => {
              const d = dep(a.runId)
              return (
                <li key={a.runId}>
                  <span><b>{a.runId}</b><small className="muted">{d ? `${d.label} · ${byWho(d)}` : ''}</small></span>
                  {a.completeDiffMin == null
                    ? <><span /><span className="muted small">{STATUS[a.status] ?? a.status}</span></>
                    : <><span className="bar-track"><span style={{ width: `${(Math.abs(a.completeDiffMin) / maxAbs) * 100}%`, background: a.completeDiffMin >= CAUSE_LIMIT ? '#c2410c' : '#3b82f6' }} /></span><b className={a.completeDiffMin >= CAUSE_LIMIT ? 'late-text' : ''}>{signed(a.completeDiffMin)}</b></>}
                </li>
              )
            })}
          </ul>
          {avgDiff != null && (
            <div className={`callout ${avgDiff >= CAUSE_LIMIT ? 'warn' : ''}`}>
              <b>평균 {signed(avgDiff)} {avgDiff > 0 ? '늦게' : '빨리'} 끝나요 (완료된 {avgN}회).</b> {avgDiff >= CAUSE_LIMIT ? '기준정보의 작업 시간이 실제보다 짧게 잡혀 있을 수 있어요. CM 셀 시간부터 보면 좋아요.' : '계산이 실적과 꽤 맞아요.'}
            </div>
          )}
          <p className="muted small">계획 = 백엔드가 평균 작업시간으로 계산한 값, 실적 = Unreal이 편차를 넣어 돌린 결과예요.</p>
        </section>

        <section className="card">
          <div className="card-head"><h2>차종별 리드타임 · {run.runId} (투입 → 생산 완료)</h2></div>
          <table className="table roomy">
            <thead><tr><th>차종</th><th className="num">대수</th><th className="num">계획 평균</th><th className="num">실적 평균</th><th className="num">차이</th></tr></thead>
            <tbody>
              {models.data.map(({ model }) => {
                const l = leadOf[model]
                return <tr key={model}><td><b>차종 {model}</b></td><td className="num">{l?.count ?? 0}</td><td className="num">{l ? `${l.planMin}분` : '-'}</td><td className="num">{l ? `${l.actualMin}분` : '-'}</td><td className={`num ${l && l.actualMin - l.planMin >= 10 ? 'late-text' : ''}`}>{l ? signed(l.actualMin - l.planMin) : '-'}</td></tr>
              })}
              <tr className="total"><td><b>합계</b></td><td className="num"><b>{count}대</b></td><td colSpan={3} className="muted small">{run.status === 'COMPLETED' ? `생산 완료한 차량 (계획 ${run.plan.vehicles}대)` : `지금까지 생산 완료한 차량 (계획 ${run.plan.vehicles}대)`}</td></tr>
            </tbody>
          </table>
        </section>
      </div>
    </>
  )
}

// 리포트 내보내기(§11): 실행 1개의 차별 계획 vs 실적 CSV. 이미 있는 plan-vs-actual로 화면에서 만든다
function CsvButton({ runId }) {
  const { data } = useApi(`/runs/${runId}/plan-vs-actual?sort=diff&limit=500`)
  const csv = () => {
    const rows = [['vehicleId', 'planCompleteT', 'actualCompleteT', 'diffSec', 'causes'], ...data.map((v) => [v.vehicleId, v.planCompleteT, v.actualCompleteT, v.diffSec, v.causes.map((c) => `${c.kind}:${c.sec}`).join(' ')])]
    return URL.createObjectURL(new Blob([`\uFEFF${rows.map((r) => r.join(',')).join('\n')}`], { type: 'text/csv' }))
  }
  return <button type="button" className="btn" disabled={!data} onClick={() => { const a = document.createElement('a'); a.href = csv(); a.download = `${runId}.csv`; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 1000) }}>CSV 내보내기</button>
}
