import { cellName } from '../api/strategy.js'
import { cellText, changeText, clock, hours, lateText, PART, signed, STAGE, usePlanCompare } from '../planCompareView.js'
import { Loading, Stat } from './ui.jsx'

const TOP = 5 // 이유는 큰 것 5개만, 나머지는 한 줄로 더한다

// totalAbove = 총 공정 시간이 바로 위 표에 있어서 그 카드는 뺀다
export default function PlanCompare({ run, totalAbove }) {
  const { c, error, reload } = usePlanCompare(run)
  if (!c) return <Loading error={error} onRetry={reload} />
  if (c.error) return <div className="notice">{c.error === 'ORDERS' ? '예상과 실제의 주문이 달라서 비교할 수 없어요.' : '비교할 사건 기록이 아직 없어요.'}</div>

  const { total, late, change, bottleneck } = c
  const diff = total && total.actual - total.plan
  const top = c.parts?.slice(0, TOP)
  const rest = c.parts?.slice(TOP) ?? []
  return (
    <>
      {c.ruleDiff && <div className="callout warn cmp-note"><b>전략이 달라서 그대로 비교하면 안 돼요.</b> 예상은 {c.ruleDiff.plan.join(', ') || '없음'}, Unreal은 {c.ruleDiff.actual.join(', ') || '없음'} 규칙으로 돌았어요.</div>}
      <div className={`stat-row ${totalAbove ? 'three' : ''}`}>
        {!totalAbove && <Stat label="총 공정 시간 (예상 → 실제)" value={total ? signed(diff) : '-'} tone={diff >= 1800 ? 'warn' : ''} sub={total ? `${hours(total.plan)} → ${hours(total.actual)}` : '끝까지 돈 실행만 나와요'} />}
        <Stat label="처음 1분 넘게 달라진 곳" value={late ? `${clock(late.t)} ${cellName(late.cellId)}` : '없음'} sub={late && lateText(late)} />
        <Stat label="순서·셀이 처음 바뀐 때" value={change ? clock(change.t) : '안 바뀜'} sub={change ? changeText(change) : '투입 순서와 셀 선택이 예상과 같아요'} />
        <Stat label="병목 셀" value={bottleneck ? cellText(bottleneck.actual.cellId) : '-'} sub={bottleneck && (bottleneck.plan.cellId === bottleneck.actual.cellId ? '예상과 같아요' : `예상은 ${cellText(bottleneck.plan.cellId)}`)} />
      </div>
      <div className="cmp-grid">
        <section className="card">
          <div className="card-head"><h2>셀별 작업 시간표</h2><span className="legend-mini"><i style={{ background: '#93c5fd' }} />예상 <i style={{ background: '#1d4ed8' }} />실제 {total && <><i style={{ background: '#ea580c' }} />실제 완료 시각을 정한 작업</>}</span></div>
          <Timeline c={c} />
        </section>
        <section className="card">
          <div className="card-head"><h2>총 공정 시간이 달라진 이유</h2></div>
          {total ? (
            <table className="table roomy">
              <tbody>
                {top.map((p) => <tr key={p.key}><td className="wrap">{PART[p.kind](p)}</td><td className="num strong">{signed(p.sec)}</td></tr>)}
                {rest.length > 0 && <tr><td className="muted">나머지 {rest.length}곳</td><td className="num strong">{signed(rest.reduce((s, p) => s + p.sec, 0))}</td></tr>}
                <tr className="total"><td><b>합계</b></td><td className="num"><b>{signed(diff)}</b></td></tr>
              </tbody>
            </table>
          ) : <p className="muted">실행이 끝까지 돌면 나와요.</p>}
          <p className="muted small foot-note">마지막 차의 완료 시각을 정한 작업만 거꾸로 따라가 더했어요. Unreal이 AGV 막힘 기록을 아직 안 보내서, 막혀서 늦은 시간은 따로 안 나눠져요.</p>
        </section>
      </div>
    </>
  )
}

function Timeline({ c }) {
  const all = [...c.plan.ops, ...c.actual.ops]
  const end = Math.max(...all.map((o) => o.out ?? o.in))
  const cells = [...new Set(all.map((o) => o.cellId))].sort((a, b) => Object.keys(STAGE).indexOf(a.split('-')[0]) - Object.keys(STAGE).indexOf(b.split('-')[0]) || a.localeCompare(b))
  const step = end > 6 * 3600 ? 7200 : 3600
  const ticks = Array.from({ length: Math.floor(end / step) + 1 }, (_, i) => i * step)
  const mark = c.late && (c.change && c.change.t < c.late.t ? c.change.t : c.late.t)
  const left = (t) => `${(t / end) * 100}%`
  const bars = (ops, cellId, kind) => ops.filter((o) => o.cellId === cellId).map((o) => {
    const out = o.out ?? end
    return <i key={o.vehicleId} className={`${kind} ${c.path?.has(o) ? 'path' : ''}`} style={{ left: left(o.in), width: left(out - o.in) }} title={`${kind === 'plan' ? '예상' : '실제'} ${o.vehicleId} · ${clock(o.in)}~${o.out ? clock(o.out) : '작업 중'}`} />
  })
  return (
    <div className="tl">
      {cells.map((id) => <div className="tl-row" key={id}><b>{cellName(id)}</b><div>{bars(c.plan.ops, id, 'plan')}{bars(c.actual.ops, id, 'actual')}</div></div>)}
      <div className="tl-row axis"><b /><div>{ticks.map((t) => <span key={t} style={{ left: left(t) }}>{clock(t)}</span>)}</div></div>
      {mark != null && <div className="tl-mark"><i style={{ left: left(mark) }} title={`처음 달라진 때 ${clock(mark)}`} /></div>}
    </div>
  )
}
