import { useState } from 'react'
import { api } from '../api/client.js'
import StreamView from '../components/StreamView.jsx'
import WorkOrdersDialog from '../components/WorkOrdersDialog.jsx'
import { Dialog, Loading } from '../components/ui.jsx'
import { toMin } from '../format.js'
import { useApi } from '../useApi.js'

const ALERT_ICON = { behindPlan: '⏱', cellBlock: '▣', agvBlock: '⇄' }
const IDLE_TEXT = {
  NO_DEPLOYED_PLAN: '운영 중인 계획이 없어요',
  READY: '배포된 계획이 06:00 시작을 기다리고 있어요',
  LAST_STOPPED: '운영이 중지됐어요',
  LAST_COMPLETED: '오늘 운영이 끝났어요',
}

export default function DashboardPage() {
  const summary = useApi('/dashboard/summary')
  const alerts = useApi('/dashboard/alerts')
  const [dialog, setDialog] = useState(null)
  const [stopped, setStopped] = useState(null)

  if (!summary.data) return <div className="page dashboard"><StreamView><div className="overlay top-left"><Loading error={summary.error} onRetry={summary.reload} /></div></StreamView></div>
  const { operation: op, pipeline } = summary.data
  const state = stopped ? { state: 'IDLE', reason: 'LAST_STOPPED' } : summary.data.operationState

  if (state.state === 'IDLE') {
    return (
      <div className="page dashboard">
        <StreamView>
          <div className="overlay center idle">
            <h2>{IDLE_TEXT[state.reason] ?? '운영 대기 중'}</h2>
            {stopped && <p className="muted">완료 못 한 차량 {stopped.notCompleted}대</p>}
            <a className="btn primary" href="#schedule">스케줄 최적화로</a>
          </div>
        </StreamView>
      </div>
    )
  }

  const p = op.progress
  const late = toMin(op.forecast.lastCompleteAt) - toMin(op.forecast.planLastCompleteAt)
  const simClock = `${String(6 + Math.floor(op.t / 3600)).padStart(2, '0')}:${String(Math.floor((op.t % 3600) / 60)).padStart(2, '0')}`
  return (
    <div className="page dashboard">
      <StreamView>
        <div className="overlay top-left live-card">
          <div className="live-head"><span className="live-dot" /> 운영 중 · {pipeline.deployment.label} <span className="muted">· {simClock} · ×{op.speed}</span></div>
          <div className="progress"><span style={{ width: `${(p.completed / p.total) * 100}%` }} /><span className="in" style={{ width: `${(p.inProgress / p.total) * 100}%` }} /></div>
          <div className="small muted">완료 {p.completed} · 생산 중 {p.inProgress} · 대기 {p.waiting} / {p.total}대</div>
          <div className="mini-stats">
            <div><span>예상 마지막 완료</span><b className={late > 0 ? 'warn-text' : ''}>{op.forecast.lastCompleteAt}</b><small>{late > 0 ? `계획보다 +${late}분` : '계획대로'}</small></div>
            <div><span>22:00 넘김</span><b className={op.forecast.overLimitCount ? 'bad-text' : 'good-text'}>{op.forecast.overLimitCount}대</b></div>
            <div><span>셀 평균 가동률</span><b>{Math.round(op.cellUtilAvg * 100)}%</b><small>병목 {op.bottleneckCell}</small></div>
            <div><span>AGV</span><b>{op.agvActive} / {op.agvCount}</b><small>운행 중</small></div>
          </div>
          <div className="row-gap">
            <button type="button" className="btn small" onClick={() => setDialog('orders')}>작업지시 보기</button>
            <button type="button" className="btn small danger" onClick={() => setDialog('stop')}>운영 중지</button>
          </div>
          <h3 className="sub-title">알림</h3>
          {!alerts.data ? <Loading error={alerts.error} onRetry={alerts.reload} /> : (
            <ul className="alerts">
              {alerts.data.map((a) => <li key={a.id} className={a.kind}><span aria-hidden="true">{ALERT_ICON[a.kind] ?? '!'}</span><span className="mono">{a.at}</span><span>{a.text}</span></li>)}
              {!alerts.data.length && <li className="muted">알림 없음</li>}
            </ul>
          )}
        </div>
      </StreamView>

      {dialog === 'orders' && <WorkOrdersDialog scheduleId={pipeline.deployment.scheduleId} label={pipeline.deployment.label} onClose={() => setDialog(null)} />}
      {dialog === 'stop' && <StopDialog op={op} onClose={() => setDialog(null)} onDone={(r) => { setStopped(r); setDialog(null) }} />}
    </div>
  )
}

function StopDialog({ op, onClose, onDone }) {
  const [busy, setBusy] = useState(false)
  const [fail, setFail] = useState(null)
  const left = op.progress.total - op.progress.completed
  async function stop() {
    setBusy(true)
    setFail(null)
    try {
      onDone(await api(`/operations/${op.operationId}/stop`, { method: 'POST' }))
    } catch (e) {
      setFail(e)
      setBusy(false)
    }
  }
  return (
    <Dialog title="운영을 중지할까요?" onClose={onClose} footer={
      <>
        <button type="button" className="btn" onClick={onClose}>계속 운영</button>
        <button type="button" className="btn danger" onClick={stop} disabled={busy}>{busy ? '중지 중…' : '중지'}</button>
      </>
    }>
      <p>아직 완료 안 된 차량 <b>{left}대</b>는 생산되지 않고 "중지"로 기록돼요. 되돌릴 수 없어요.</p>
      {fail && <div className="notice error">중지 실패: {fail.message}</div>}
    </Dialog>
  )
}
