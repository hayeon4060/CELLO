import { cellName } from '../api/strategy.js'
import { cellText, changeText, clock, hours, lateText, PART, signed, STAGE, usePlanCompare } from '../planCompareView.js'
import { Loading, Stat } from './ui.jsx'

const TOP = 5 // 이유는 큰 것 5개만, 나머지는 한 줄로 더한다

// totalAbove = 총 공정 시간이 바로 위 표에 있어서 그 카드는 뺀다
export default function PlanCompare({ run, totalAbove }) {
  const { c, error, reload } = usePlanCompare(run)
  if (!c) return <Loading error={error} onRetry={reload} />
  if (c.error) return <div className="notice">{c.error === 'ORDERS' ? '주문이 달라 비교 불가' : '비교할 기록 없음'}</div>

  const { total, late, change, bottleneck } = c
  const diff = total && total.actual - total.plan
  const top = c.parts?.slice(0, TOP)
  const rest = c.parts?.slice(TOP) ?? []
  return (
    <>
      {c.ruleDiff && <div className="callout warn cmp-note"><b>규칙이 달라 비교 불가</b> · 예상 {c.ruleDiff.plan.join(', ') || '없음'} / Unreal {c.ruleDiff.actual.join(', ') || '없음'}</div>}
      <div className="stat-row fit">
        {!totalAbove && total && <Stat label="총 공정 시간 (예상 → 실제)" value={signed(diff)} tone={diff >= 1800 ? 'warn' : ''} sub={`${hours(total.plan)} → ${hours(total.actual)}`} />}
        <Stat label="첫 차이 (1분 초과)" value={late ? `${clock(late.t)} ${cellName(late.cellId)}` : '없음'} sub={late && lateText(late)} />
        <Stat label="첫 순서·셀 변경" value={change ? clock(change.t) : '없음'} sub={change ? changeText(change) : '예상과 같음'} />
        {bottleneck && <Stat label="병목 셀" value={cellText(bottleneck.actual.cellId)} sub={(bottleneck.plan.cellId === bottleneck.actual.cellId ? '예상과 같음' : `예상: ${cellText(bottleneck.plan.cellId)}`)} />}
      </div>
      <div className={`cmp-grid ${total ? '' : 'one'}`}>
        <section className="card">
          <div className="card-head"><h2>셀별 작업 시간표</h2><span className="legend-mini"><i style={{ background: '#cbd5e1' }} />예상 <i style={{ background: '#64748b' }} />실제 {total && <><i style={{ background: '#ea580c' }} />완료 시각 결정 작업 </>}{late && <><i className="line" />첫 차이</>}</span></div>
          <Timeline c={c} />
        </section>
        {total && (
          <section className="card">
            <div className="card-head"><h2>총 공정 시간 차이 원인</h2></div>
            <table className="table roomy">
              <tbody>
                {top.map((p) => <tr key={p.key}><td className="wrap">{PART[p.kind](p)}</td><td className="num strong">{signed(p.sec)}</td></tr>)}
                {rest.length > 0 && <tr><td className="muted">나머지 {rest.length}곳</td><td className="num strong">{signed(rest.reduce((s, p) => s + p.sec, 0))}</td></tr>}
                <tr className="total"><td><b>합계</b></td><td className="num"><b>{signed(diff)}</b></td></tr>
              </tbody>
            </table>
            <p className="muted small foot-note">마지막 차 기준 · AGV 막힘 미구분</p>
          </section>
        )}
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
  const bars = (kind, cellId) => c[kind].ops.filter((o) => o.cellId === cellId).map((o) => {
    const out = o.out ?? c[kind].end
    return <i key={o.vehicleId} className={`${kind} ${c.path?.has(o) ? 'path' : ''}`} style={{ left: left(o.in), width: left(out - o.in) }} title={`${kind === 'plan' ? '예상' : '실제'} ${o.vehicleId} · ${clock(o.in)}~${o.out ? clock(o.out) : '안 끝남'}`} />
  })
  return (
    <div className="tl">
      {cells.map((id) => <div className="tl-row" key={id}><b>{cellName(id)}</b><div>{bars('plan', id)}{bars('actual', id)}</div></div>)}
      <div className="tl-row axis"><b /><div>{ticks.map((t) => <span key={t} style={{ left: left(t) }}>{clock(t)}</span>)}</div></div>
      {mark != null && <div className="tl-mark"><i style={{ left: left(mark) }} /></div>}
    </div>
  )
}
