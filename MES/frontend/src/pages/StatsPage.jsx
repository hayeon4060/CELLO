import { useState } from 'react'
import { PLAN_DATE } from '../api/client.js'
import KpiCompare from '../components/KpiCompare.jsx'
import PlanCompare from '../components/PlanCompare.jsx'
import TopbarSlot from '../components/TopbarSlot.jsx'
import { Loading, Pager, Stat } from '../components/ui.jsx'
import { minText, shortDate, toMin } from '../format.js'
import { useApi } from '../useApi.js'

const STATUS = { READY: '시작 대기', PAUSED: '일시정지', RUNNING: '실행 중', COMPLETED: '완료', STOPPED: '중지', FAILED: '실패' }
const CAUSE_LIMIT = 30 // 완료 시각 차이가 30분 이상이면 주황
const BOTTLENECK = 0.9
const PAGE = 4
const shortCell = (id) => id.replace('-0', '')
const addDays = (iso, n) => new Date(Date.parse(`${iso}T00:00:00Z`) + n * 86400000).toISOString().slice(0, 10)
const signed = (n) => `${n > 0 ? '+' : ''}${n}분`
const byWho = (d) => (d.method === 'AUTO' ? `${d.deployedAt.slice(11, 16)} 자동 배포` : `${d.deployedBy} ${d.deployedAt.slice(11, 16)}`)
const PERIODS = { recent4: ['최근 4일', addDays(PLAN_DATE, -3)], week: ['이번 주', addDays(PLAN_DATE, -6)], month: ['이번 달', `${PLAN_DATE.slice(0, 8)}01`] }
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
        <div className="card-head"><h2>실행 이력</h2></div>
        <table className="table roomy">
          <thead><tr><th>실행</th><th>생산일</th><th>계획</th><th>배포안 · 고른 방식</th><th>상태</th><th className="num">22:00 넘김 · 연장</th><th className="num" title="Unreal 실적 완료 − 백엔드 계획 완료">완료 시각 차이</th></tr></thead>
          <tbody>
            {shown.map((r) => {
              const diff = diffOf(r)
              return (
                <tr key={r.runId} className={r === run ? 'selected' : ''} tabIndex={0} onClick={() => setPicked(r.runId)} onKeyDown={(e) => e.key === 'Enter' && setPicked(r.runId)} aria-selected={r === run}>
                  <td><b>{r.runId}</b></td><td>{shortDate(r.planDate)}</td><td>{r.plan.lines}건 · {r.plan.vehicles}대</td>
                  <td>{r.deployment.label} <span className="muted small">· {byWho(r.deployment)}{r.approvedLateCount ? ` · 지연 ${r.approvedLateCount}대 승인` : ''}</span></td>
                  <td>{statusText(r)}</td>
                  <td className="num">{r.status === 'COMPLETED' ? `${r.overLimitCount}대 · ${Math.round(r.overtimeSec / 60)}분` : '-'}</td>
                  <td className={`num strong ${diff >= CAUSE_LIMIT ? 'late-text' : ''}`}>{diff == null ? '-' : signed(diff)}</td>
                </tr>
              )
            })}
            {!runs.data.length && <tr><td colSpan={7} className="muted center">이 기간에 운영 기록이 없어요</td></tr>}
          </tbody>
        </table>
        {pages > 1 && (
          <div className="card-foot">
            <span className="muted small">{page * PAGE + 1}–{Math.min(runs.data.length, (page + 1) * PAGE)} / {runs.data.length}회</span>
            <Pager page={page} pages={pages} onPage={setPage} />
          </div>
        )}
      </section>

      {run && (
        <div className="sec-row">
          <h2 className="sec-title">{run.runId} · {run.deployment.label}</h2>
          <div className="view-tabs" role="tablist" aria-label="고른 실행 보기">{[['compare', '어디서 달라졌나'], ['kpi', '예상과 실제 KPI'], ['summary', '가동률·정확도']].map(([k, label]) => <button type="button" role="tab" key={k} aria-selected={view === k} onClick={() => setView(k)}>{label}</button>)}</div>
        </div>
      )}
      {run && view === 'compare' && <PlanCompare key={run.runId} run={run} />}
      {run && view === 'kpi' && <KpiCompare key={run.runId} run={run} />}
      {run && view === 'summary' && <RunDetail key={run.runId} run={run} runs={runs.data} accuracy={accuracy.data} avgDiff={avgDiff} avgN={recent3.length} />}
    </div>
  )
}

function RunDetail({ run, runs, accuracy, avgDiff, avgN }) {
  const cells = useApi(`/stats/cell-util?from=${run.planDate}&to=${run.planDate}&runId=${run.runId}`)
  const lead = useApi(`/stats/lead-time?from=${run.planDate}&to=${run.planDate}&groupBy=model&runId=${run.runId}`)
  if (!cells.data || !lead.data) return <Loading error={cells.error ?? lead.error} onRetry={() => { cells.reload(); lead.reload() }} />

  const stopped = run.status === 'STOPPED' // 끝까지 안 돌아서 하루 전체와 견주는 값은 뺀다
  const util = cells.data.cells
  const avgUtil = util.reduce((s, c) => s + c.actualUtil, 0) / util.length
  const count = lead.data.reduce((s, l) => s + l.count, 0)
  const avg = (k) => Math.round(lead.data.reduce((s, l) => s + l[k] * l.count, 0) / count)
  const maxAbs = Math.max(30, ...accuracy.map((a) => Math.abs(a.completeDiffMin ?? 0)))
  const dep = (id) => runs.find((r) => r.runId === id)?.deployment

  return (
    <>
      {(!stopped || avgDiff != null) && (
        <div className="stat-row fit">
          {!stopped && <Stat label="22:00 넘김 (계획 → 실적)" value={`${run.planOverLimitCount ?? 0}대 → ${run.overLimitCount}대${run.status === 'RUNNING' ? ' (예상)' : ''}`} tone={run.overLimitCount ? 'bad' : ''} sub={run.status === 'RUNNING' ? `실행 중 · 계획 마지막 완료 ${run.planLastCompleteAt}` : run.overtimeSec ? `연장 ${minText(run.overtimeSec)}` : '연장 없음'} />}
          {avgDiff != null && <Stat label={`계산 정확도 · 최근 ${avgN}회 평균`} value={signed(avgDiff)} tone={avgDiff >= CAUSE_LIMIT ? 'warn' : ''} sub={avgDiff >= CAUSE_LIMIT ? '기준정보의 작업 시간이 짧게 잡혀 있을 수 있어요' : avgDiff === 0 ? '계획과 같은 시각에 끝나요' : `계획보다 ${avgDiff > 0 ? '늦게' : '빨리'} 끝나요`} />}
        </div>
      )}

      <div className="stats-grid">
        <section className="card">
          <div className="card-head"><h2>셀별 가동률 <small className="muted">평균 {Math.round(avgUtil * 100)}%</small></h2><span className="legend-mini"><i style={{ background: '#cbd5e1' }} />계획 <i style={{ background: '#64748b' }} />실적</span></div>
          <ul className="hbars">
            {util.map((c) => (
              <li key={c.cellId}>
                <b>{shortCell(c.cellId)}</b>
                <span className="pair">
                  <span style={{ width: `${c.planUtil * 100}%`, background: '#cbd5e1' }} />
                  <span style={{ width: `${c.actualUtil * 100}%`, background: !stopped && c.actualUtil >= BOTTLENECK ? '#dc2626' : '#64748b' }} />
                </span>
                <span className="muted small">{Math.round(c.actualUtil * 100)}%</span>
              </li>
            ))}
          </ul>
          <p className="muted small">{stopped ? '중지할 때까지의 가동률이에요' : '빨간 막대 = 90% 이상, 병목일 수 있어요'}</p>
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
                    : <><span className="bar-track"><span style={{ width: `${(Math.abs(a.completeDiffMin) / maxAbs) * 100}%`, background: a.completeDiffMin >= CAUSE_LIMIT ? '#ea580c' : '#64748b' }} /></span><b className={a.completeDiffMin >= CAUSE_LIMIT ? 'late-text' : ''}>{signed(a.completeDiffMin)}</b></>}
                </li>
              )
            })}
          </ul>
        </section>

        <section className="card">
          <div className="card-head"><h2>차종별 리드타임 {count > 0 && <small className="muted">평균 {avg('actualMin')}분 (계획 대비 {signed(avg('actualMin') - avg('planMin'))})</small>}</h2><span className="muted small">투입 → 생산 완료</span></div>
          {!count ? <p className="muted">생산 완료한 차가 없어요</p> : (
            <table className="table roomy">
              <thead><tr><th>차종</th><th className="num">대수</th><th className="num">계획 평균</th><th className="num">실적 평균</th><th className="num">차이</th></tr></thead>
              <tbody>
                {lead.data.filter((l) => l.count).sort((x, y) => x.model.localeCompare(y.model)).map((l) => (
                  <tr key={l.model}><td>차종 {l.model}</td><td className="num">{l.count}</td><td className="num">{l.planMin}분</td><td className="num">{l.actualMin}분</td><td className={`num ${l.actualMin - l.planMin >= 10 ? 'late-text' : ''}`}>{signed(l.actualMin - l.planMin)}</td></tr>
                ))}
              </tbody>
            </table>
          )}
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
