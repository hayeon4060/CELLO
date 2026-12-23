import { kpiRows } from '../kpiCompare.js'
import { usePlanCompare } from '../planCompareView.js'

// 전략이 다르게 돈 실행(예전 빌드)이면 실제 값을 믿지 말라고 알린다
export function RuleWarning({ run }) {
  const { c } = usePlanCompare(run)
  return c?.ruleDiff ? <div className="notice error">이 Unreal 결과는 다른 규칙으로 돌아서 그대로 견주면 안 돼요. 다시 돌려 주세요.</div> : null
}

/** 실행 하나의 예상 KPI와 실제 KPI */
export default function KpiCompare({ run }) {
  if (!run.kpi?.executed) return <div className="notice">{run.status === 'COMPLETED' ? '이 실행에는 저장된 실제 KPI가 없어요.' : '끝까지 돌아야 예상과 실제를 견줄 수 있어요.'}</div>
  return (
    <section className="card">
      <div className="card-head"><h2>예상과 실제 KPI</h2><span className="muted small">둘 다 같은 계산식으로 냈어요</span></div>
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
