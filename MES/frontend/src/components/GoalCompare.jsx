import { useState } from 'react'
import { PLAN_DATE } from '../api/client.js'
import { STRATEGY_LABEL } from '../api/strategy.js'
import { shortDate } from '../format.js'
import { hours, signed, usePlanCompare } from '../planCompareView.js'
import { afterReset, pickRun } from '../schedulePreview.js'
import { readCompareReset, resetCompare } from '../useUnrealRuns.js'
import KpiCompare from './KpiCompare.jsx'
import PlanCompare from './PlanCompare.jsx'
import { Dialog } from './ui.jsx'

// 목적마다 백엔드 계산과 Unreal 실제를 견주는 표와, 고른 목적이 어디서 달라졌는지. 스케줄 화면의 비교 탭이 쓴다.
// calc = 최근 계산 결과, first = 처음에 펼칠 목적
export default function GoalCompare({ runs, running, calc, first }) {
  const [clicked, setClicked] = useState(null)
  const [resetId, setResetId] = useState(readCompareReset)
  const [asking, setAsking] = useState(false)
  const picked = clicked && clicked.first === first ? clicked.key : first // 밖에서 다른 안을 고르면 그 안을 따라간다
  // 지금 계획과 대수가 다른 예전 실행은 섞지 않는다
  const vehicles = calc?.basis.vehicles
  const mine = afterReset(runs, resetId).filter((r) => !vehicles || r.plan.vehicles === vehicles)
  const goals = Object.keys(STRATEGY_LABEL).map((key) => ({ key, run: pickRun(mine, key) }))
  const done = goals.filter((g) => g.run?.status === 'COMPLETED')
  const shown = done.find((g) => g.key === picked) ?? done[0]
  const calcSec = (key) => calc?.rows.find((r) => r.strategyId === key)?.kpi.makespanSec
  return (
    <>
      <section className="card">
        <div className="card-head goal-cmp-head"><h2>목적별 총 공정 시간 · {shortDate(PLAN_DATE)}{vehicles ? ` · ${vehicles}대` : ''}</h2><span className="muted small">완료 {done.length}/{goals.length}</span>{mine.some((r) => r !== running) && <button type="button" className="btn small" onClick={() => setAsking(true)}>결과 리셋</button>}</div>
        <table className="table roomy goal-cmp">
          <thead><tr><th>목적</th><th className="num">백엔드 계산</th><th className="num">Unreal 실제</th><th className="num">차이</th><th>상태</th></tr></thead>
          <tbody>
            {goals.map(({ key, run }) => (run
              ? <RunRow key={`${run.runId}-${run.status}`} goal={key} run={run} calcSec={calcSec(key)} live={mine.includes(running) && running.deployment.strategyId === key ? running : null} selected={key === shown?.key} onPick={() => setClicked({ first, key })} />
              : <tr key={key} className="off"><GoalName goal={key} /><td className="num">{calcSec(key) ? hours(calcSec(key)) : '-'}</td><td className="num">-</td><td className="num">-</td><td className="muted">아직 안 돌림</td></tr>))}
          </tbody>
        </table>
      </section>
      {shown
        ? <><h2 className="sec-title">어디서 달라졌나 · {STRATEGY_LABEL[shown.key]} <small className="muted">{shown.run.runId} · {shown.run.plan.vehicles}대</small></h2><PlanCompare key={shown.run.runId} run={shown.run} totalAbove /><KpiCompare run={shown.run} /></>
        : <div className="notice">완료한 실행 없음 · ▶로 실행</div>}
      {asking && <Dialog title="결과 비교를 리셋할까요?" onClose={() => setAsking(false)} footer={
        <>
          <button type="button" className="btn" onClick={() => setAsking(false)}>취소</button>
          <button type="button" className="btn primary" onClick={() => { setResetId(resetCompare(runs, running)); setAsking(false) }}>리셋</button>
        </>
      }>
        <p>비교 화면만 비움 · DB 기록은 유지</p>
      </Dialog>}
    </>
  )
}

const GoalName = ({ goal }) => <td><b>{STRATEGY_LABEL[goal]}</b></td>

// calcSec = 아직 비교 전일 때 보여 줄 최근 계산 값
function RunRow({ goal, run, calcSec, live, selected, onPick }) {
  const { c, error } = usePlanCompare(run)
  // 전략이 다르게 돈 실행(예전 빌드)은 숫자를 비교하지 않는다
  const total = !c?.ruleDiff && c?.total
  const diff = total && total.actual - total.plan
  const status = live ? `${live === run ? '도는 중' : '재실행'} ${live.completed}/${live.plan.vehicles}대`
    : error ? '기록 못 읽음'
      : c?.error ? '비교할 수 없음'
        : c?.ruleDiff ? '규칙 달라 제외'
          : run.status === 'COMPLETED' ? '완료' : `멈춤 · ${run.completed}/${run.plan.vehicles}대`
  return (
    <tr className={selected ? 'selected' : ''} tabIndex={0} onClick={onPick} onKeyDown={(e) => e.key === 'Enter' && onPick()} aria-selected={selected}>
      <GoalName goal={goal} />
      <td className="num">{total || calcSec ? hours(total ? total.plan : calcSec) : '-'}</td>
      <td className="num strong">{total ? hours(total.actual) : '-'}</td>
      <td className={`num strong ${diff >= 1800 ? 'late-text' : ''}`}>{total ? signed(diff) : '-'}</td>
      <td className={live ? 'run-now' : ''}>{status}</td>
    </tr>
  )
}
