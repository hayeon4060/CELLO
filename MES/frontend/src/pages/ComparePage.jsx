import { useState } from 'react'
import { PLAN_DATE } from '../api/client.js'
import { cellName, STRATEGY_LABEL } from '../api/strategy.js'
import PlanCompare from '../components/PlanCompare.jsx'
import { Loading } from '../components/ui.jsx'
import { OBJ, shortDate } from '../format.js'
import { clock, hours, lateText, PART, signed, usePlanCompare } from '../planCompareView.js'
import { useApi } from '../useApi.js'
import { pickRun, useUnrealRuns } from '../useUnrealRuns.js'

// 목적마다 백엔드 계산과 Unreal 실제의 총 공정 시간을 한 표에서 본다. 줄을 누르면 아래에 어디서 달라졌는지 나온다.
export default function ComparePage() {
  const { runs, running, error, reload } = useUnrealRuns()
  const latest = useApi(`/calculations/latest?planDate=${PLAN_DATE}`)
  const [picked, setPicked] = useState(null)
  if (!runs) return <Loading error={error} onRetry={reload} />

  // 지금 계획과 대수가 다른 예전 실행은 섞지 않는다
  const vehicles = latest.data?.basis.vehicles
  const mine = runs.filter((r) => !vehicles || r.plan.vehicles === vehicles)
  const goals = Object.keys(STRATEGY_LABEL).map((key) => ({ key, run: pickRun(mine, mine.includes(running) ? running : undefined, key) }))
  const done = goals.filter((g) => g.run?.status === 'COMPLETED')
  const shown = done.find((g) => g.key === picked) ?? done[0]
  const calcSec = (key) => latest.data?.rows.find((r) => r.strategyId === key)?.kpi.makespanSec
  return (
    <div className="page stats">
      <section className="card">
        <div className="card-head"><h2>목적별 총 공정 시간 · {shortDate(PLAN_DATE)}{vehicles ? ` · ${vehicles}대` : ''}</h2><span className="muted small">끝까지 돌린 목적 {done.length}/{goals.length} · <a href="#schedule">스케줄 최적화에서 ▶로 돌리기</a></span></div>
        <table className="table roomy goal-cmp">
          <thead><tr><th>목적</th><th className="num">백엔드 계산</th><th className="num">Unreal 실제</th><th className="num">차이</th><th>가장 크게 달라진 이유</th><th>처음 1분 넘게 달라진 곳</th><th>상태</th></tr></thead>
          <tbody>
            {goals.map(({ key, run }) => (run
              ? <RunRow key={`${run.runId}-${run.status}`} goal={key} run={run} calcSec={calcSec(key)} live={run === running} selected={key === shown?.key} onPick={() => setPicked(key)} />
              : <tr key={key} className="off"><GoalName goal={key} /><td className="num">{calcSec(key) ? hours(calcSec(key)) : '-'}</td><td className="num">-</td><td className="num">-</td><td>-</td><td>-</td><td className="muted">아직 안 돌림</td></tr>))}
          </tbody>
        </table>
      </section>
      {shown
        ? <><h2 className="sec-title">어디서 달라졌나 · {STRATEGY_LABEL[shown.key]} <small className="muted">{shown.run.runId} · {shown.run.plan.vehicles}대</small></h2><PlanCompare key={shown.run.runId} run={shown.run} /></>
        : <div className="notice">아직 끝까지 돌린 목적이 없어요. 스케줄 최적화의 안 비교 표에서 ▶를 누르고, 끝나면 여기에 어디서 달라졌는지 나와요.</div>}
    </div>
  )
}

const GoalName = ({ goal }) => <td><span className="dot-c" style={{ background: OBJ[goal].color }} /> <b>{STRATEGY_LABEL[goal]}</b></td>

// calcSec = 아직 비교 전일 때 보여 줄 최근 계산 값
function RunRow({ goal, run, calcSec, live, selected, onPick }) {
  const { c, error } = usePlanCompare(run)
  // 전략이 다르게 돈 실행(예전 빌드)은 숫자를 비교하지 않는다
  const total = !c?.ruleDiff && c?.total
  const diff = total && total.actual - total.plan
  const status = live ? `도는 중 · ${run.completed}/${run.plan.vehicles}대`
    : error ? '기록을 못 불러왔어요'
      : c?.error ? '비교할 수 없음'
        : c?.ruleDiff ? '다른 규칙으로 돌아서 제외'
          : run.status === 'COMPLETED' ? '완료' : `중간에 멈춤 · ${run.completed}/${run.plan.vehicles}대`
  return (
    <tr className={selected ? 'selected' : ''} tabIndex={0} onClick={onPick} onKeyDown={(e) => e.key === 'Enter' && onPick()} aria-selected={selected}>
      <GoalName goal={goal} />
      <td className="num">{total || calcSec ? hours(total ? total.plan : calcSec) : '-'}</td>
      <td className="num strong">{total ? hours(total.actual) : '-'}</td>
      <td className={`num strong ${diff >= 1800 ? 'late-text' : ''}`}>{total ? signed(diff) : '-'}</td>
      <td className="wrap">{total && c.parts[0] ? `${PART[c.parts[0].kind](c.parts[0])} ${signed(c.parts[0].sec)}` : '-'}</td>
      <td className="wrap">{total && c.late ? `${clock(c.late.t)} ${cellName(c.late.cellId)} · ${lateText(c.late)}` : '-'}</td>
      <td className={live ? 'run-now' : ''}>{status}</td>
    </tr>
  )
}
