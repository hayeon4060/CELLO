import { kpiRows } from '../kpiCompare.js'
import { usePlanCompare } from '../planCompareView.js'

// 전략이 다르게 돈 실행(예전 빌드)이면 실제 값을 믿지 말라고 알린다
export function RuleWarning({ run }) {
  const { c } = usePlanCompare(run)
  return c?.ruleDiff ? <div className="notice error">규칙이 다른 실행 · 재실행 필요</div> : null
}

/** 실행 하나의 예상 KPI와 실제 KPI */
export default function KpiCompare({ run }) {
  if (!run.kpi?.executed) return <div className="notice">{run.status === 'COMPLETED' ? '실제 KPI 없음' : '완료 후 비교 가능'}</div>
  return (
    <section className="card">
      <div className="card-head"><h2>예상과 실제 KPI</h2><span className="muted small">같은 계산식</span></div>
      <RuleWarning run={run} />
      <table className="table roomy">
        <thead><tr><th>항목</th><th className="num">예상</th><th className="num">Unreal 실제</th><th className="num">차이</th></tr></thead>
        <tbody>{kpiRows(run.kpi.expected, run.kpi.executed).map((r) => (
          <tr key={r.key}><td>{r.label}</td><td className="num">{r.plan ?? '-'}</td><td className="num strong">{r.actual ?? '-'}</td><td className={`num strong ${r.worse ? 'late-text' : ''}`}>{r.diff ?? '-'}</td></tr>
        ))}</tbody>
      </table>
    </section>
  )
}
