import { useEffect, useMemo, useRef, useState, useSyncExternalStore } from 'react'
import { api, isMock, PLAN_DATE } from '../api/client.js'
import { strategyLabel } from '../api/strategy.js'
import { cellStatusCounts } from '../cellStatus.js'
import CameraBar from '../components/CameraBar.jsx'
import PlanBoard from '../components/PlanBoard.jsx'
import StreamView from '../components/StreamView.jsx'
import SwitchLoading from '../components/SwitchLoading.jsx'
import { Dialog, Loading } from '../components/ui.jsx'
import { CELL_STATE, minText, shortDate, toMin } from '../format.js'
import { TOP_VIEW_SPEED, followSpeed, isFastChosen, isFastOn, onSpeed, pickFast, sendStreamCommand } from '../stream.js'
import { useApi } from '../useApi.js'
import { useFull } from '../useFull.js'
import { useLiveStatus, useTopic } from '../useLive.js'
import { useSwitchLoading } from '../useSwitchLoading.js'

const ALERT_KIND = { behindPlan: '계획보다 늦음', dueRisk: '납기 위험', autoDeployed: '자동 배포', approvalRequired: '승인 필요', autoDeployFailed: '자동 배포 실패', cellBlock: '블로킹', releaseWait: '투입 대기', agvBlock: 'AGV 정체', erpImported: 'ERP 계획 수신', erpImportFailed: 'ERP 수신 실패' }
const NOT_PROBLEM = ['autoDeployed', 'erpImported'] // 알려 주기만 하는 소식은 빨갛게 하지 않는다
const IDLE_TEXT = {
  NO_DEPLOYED_PLAN: '운영 계획 없음',
  READY: '운영 시작 대기',
  LAST_STOPPED: '운영 중지됨',
  LAST_COMPLETED: '운영 완료',
}
// 기록을 보여 줄 때 실제 운영은 어떤 상태인지
const RECORD_NOTE = {
  READY: '실제 운영: 시작 전',
  LAST_STOPPED: '실제 운영: 중지됨 · 재배포 필요',
}
const REPORT_LOST_SEC = 10
const CLOCK_MS = 5000
const REAL_TIME_RUN = 'cello.realTimeRun'
const minSec = (sec) => (sec < 60 ? `${sec}초` : `${Math.floor(sec / 60)}분`)
const shortCell = (id) => id.replace('-0', '') // CM-01 → CM1

// 탭 두 개. 생산 현황은 영상 위에 덮는다. 영상을 떼면 다시 연결하느라 기다려야 한다
// view = useFull에 넘긴 ref와 전체 화면 여부
function Tabs({ board, setBoard, view, children }) {
  return (
    <div className="page dashboard">
      <div className="view-tabs" role="tablist" aria-label="대시보드 화면">
        <button type="button" role="tab" aria-selected={!board} onClick={() => setBoard(null)}>공장 화면</button>
        <button type="button" role="tab" aria-selected={Boolean(board)} onClick={() => setBoard({})}>생산 현황</button>
      </div>
      <div className={`view ${view?.full ? 'full' : ''}`} ref={view?.ref}>
        {board && <div className="view-board page plans"><PlanBoard selected={board.lineId} onSelect={(lineId) => setBoard({ lineId })} /></div>}
        {children}
      </div>
    </div>
  )
}

export default function DashboardPage() {
  const [board, setBoard] = useState(null) // null = 공장 화면, { lineId } = 생산 현황과 고른 계획
  const viewRef = useRef(null)
  const [full, toggleFull] = useFull(viewRef) // 전체 화면에는 Unreal과 조작 줄만 남긴다
  const summary = useApi('/dashboard/summary')
  const alerts = useApi('/dashboard/alerts?limit=20')
  const [dialog, setDialog] = useState(null)
  const [kpi, setKpi] = useState(null)
  const [lastReport, setLastReport] = useState(null)
  const [now, setNow] = useState(() => Date.now())
  const live = useLiveStatus()
  // 운영 중이 아니면 오늘 배포안의 저장된 기록을 지금 시각까지만 보여 준다
  // 지난 날짜로 연 화면(VITE_PLAN_DATE)에는 그 뒤 날짜의 기록을 보여 주지 않는다
  const today = summary.data?.operation || summary.data?.pipeline.planDate > PLAN_DATE ? null : summary.data?.today
  const op = summary.data?.operation ?? today
  const { reload } = summary
  const reloadAlerts = alerts.reload
  const current = useMemo(() => summary.data && [{ ...summary.data.operation }], [summary.data]) // 운영이 없으면 {}
  const { loading, send: sendLoading, video, reconnect } = useSwitchLoading(current)
  const started = ({ runId, status }) => {
    setKpi(null) // 이전 운영의 숫자가 남지 않게
    sendLoading({ type: 'begin' })
    sendLoading({ type: 'made', runId, path: 'C' })
    sendLoading({ type: 'status', status })
    reload()
  }
  const switching = Boolean(loading)
  const cover = <SwitchLoading loading={loading} onReconnect={reconnect} onClose={() => sendLoading({ type: 'close' })} />

  useTopic('/topic/operations/current', () => { summary.reload(); alerts.reload() }) // 운영 알림은 실적에서 만들어져 /topic/alerts로 따로 오지 않는다
  useTopic('/topic/alerts', () => alerts.reload())
  useTopic(op && !today && `/topic/runs/${op.runId}/kpi`, (m) => { setKpi(m); setLastReport(Date.now()) })

  // 다른 창이나 Unreal 쪽에서 바꾼 배속도 따라가 1200배속 이상이면 여기서도 시점을 막는다
  const liveSpeed = today || !op?.t ? undefined : op.speed // 첫 실적이 오기 전에는 실제 배속이 아니다
  useEffect(() => followSpeed(liveSpeed), [liveSpeed])

  // 대시보드는 실제 공장을 보는 화면이라 배속 버튼이 없다. 미리보기에서 쓰던 배속이 운영으로 이어지면 실행마다 한 번 1배속으로 되돌린다
  useEffect(() => {
    if (!(liveSpeed > 1) || localStorage.getItem(REAL_TIME_RUN) === op.runId) return
    if (sendStreamCommand('sim.speed', { x: 1 })) localStorage.setItem(REAL_TIME_RUN, op.runId)
  }, [liveSpeed, op])
  // 미리보기에서 켠 빨리 감기가 운영으로 이어지면 끈다
  const fastOn = useSyncExternalStore(onSpeed, isFastOn)
  useEffect(() => { if ((fastOn || isFastChosen()) && op && !today) pickFast(false) }, [fastOn, op, today])

  // 보고 끊김(Unreal이 10초 넘게 안 보냄) 판단용 시계
  useEffect(() => {
    if (!op || today || isMock) return undefined
    const id = setInterval(() => setNow(Date.now()), 2000)
    return () => clearInterval(id)
  }, [op, today])

  // 오늘 화면은 시계를 따라가고, 자정·06:00에 날이 바뀌는 것도 여기서 따라간다
  const operating = Boolean(summary.data?.operation)
  useEffect(() => {
    if ((operating && !switching) || isMock) return undefined
    const id = setInterval(() => { reload(); reloadAlerts() }, CLOCK_MS)
    return () => clearInterval(id)
  }, [operating, switching, reload, reloadAlerts])

  if (!summary.data) return <Tabs board={board} setBoard={setBoard}><StreamView record="불러오는 중"><div className="overlay top-left"><Loading error={summary.error} onRetry={summary.reload} /></div></StreamView></Tabs>
  const { pipeline, operationState: state } = summary.data

  if (!op) {
    return (
      <Tabs board={board} setBoard={setBoard}>
        <StreamView record="운영 중 아님">
          {loading ? cover : pipeline.deployment?.planDate !== PLAN_DATE && state.state !== 'START_FAILED' ? <DayCard /> : <IdleCard state={state} deployment={pipeline.deployment} last={summary.data.last} onStarted={started} />}
        </StreamView>
      </Tabs>
    )
  }

  const reportAt = Math.max(lastReport ?? 0, Date.parse(op.lastReportAt ?? '') || 0)
  const waitingFirst = !reportAt // 운영을 시작했는데 Unreal이 아직 한 번도 보고하지 않았다
  const silentSec = isMock || today ? 0 : Math.floor((now - (reportAt || Date.parse(op.createdAt ?? '') || now)) / 1000)
  const completed = (today ? null : kpi?.completed) ?? op.progress.completed
  const p = { ...op.progress, completed, waiting: Math.max(0, op.progress.total - completed - op.progress.inProgress) }
  const late = toMin(op.forecast.lastCompleteAt) - toMin(op.forecast.planLastCompleteAt)
  const t = (today ? null : kpi?.t) ?? op.t
  const simClock = `${String(6 + Math.floor(t / 3600)).padStart(2, '0')}:${String(Math.floor((t % 3600) / 60)).padStart(2, '0')}`
  const allDone = p.completed >= p.total
  const cellCounts = cellStatusCounts(op)
  const cells = Object.fromEntries((op.cells ?? []).map((c) => [shortCell(c.cellId), c]))

  return (
    <Tabs board={board} setBoard={setBoard} view={{ ref: viewRef, full }}>
      <StreamView key={video.key} onFrame={video.onFrame} cells={cells} agvs={op.agvs} record={today && '저장된 기록'} onCellClick={(code) => setDialog({ cell: code })}>
        {cover}
        {live === 'closed' && <div className="band warn">실시간 연결 끊김 · 재연결 중</div>}
        {!loading && silentSec > REPORT_LOST_SEC && <div className="band bad">{waitingFirst ? `Unreal 시작 대기 ${minSec(silentSec)} · 실행 확인 필요` : `Unreal 보고 끊김 ${minSec(silentSec)} · 연결 확인 필요`}</div>}
        <div className="dash-left">
          <section className="overlay live-card" aria-label="운영 현황">
            <div className="live-head"><span className="live-pill">{today ? '기록' : op.status === 'PAUSED' ? '일시정지' : waitingFirst && !isMock ? '시작 대기' : 'LIVE'}</span> {today ? (op.operationId ? '운영 기록' : '미리보기 기록') : '운영 현황'} · {op.runId}</div>
            <div className="small muted">{strategyLabel(pipeline.deployment?.strategyId)} · {today ? (allDone ? `${op.forecast.lastCompleteAt} 완료` : `${simClock} 기준`) : `공장 시각 ${simClock}`}</div>
            {today && RECORD_NOTE[state.reason] && <div className="small warn-text">{RECORD_NOTE[state.reason]}</div>}
            <div className="small muted">공정 중 {p.inProgress}대 · 작업 {cellCounts.working} · 대기 {cellCounts.idle}{cellCounts.setup > 0 && ` · 전환 ${cellCounts.setup}`}{cellCounts.blocked > 0 && ` · 막힘 ${cellCounts.blocked}`}</div>
            <div className="live-actions">
              {today ? <StartButton state={state} deployment={pipeline.deployment} onStarted={started} /> : <button type="button" className="link-btn" onClick={() => setDialog('stop')} title="중간에 끝낼 때만">운영 중지</button>}
            </div>
          </section>
          <Alerts alerts={alerts} onLine={(lineId) => setBoard({ lineId })} />
        </div>
        <div className="overlay legend small" aria-label="셀 색 범례">
          <span className="muted">셀 클릭: 상세</span>
          {Object.values(CELL_STATE).map((s) => <span key={s.label}><i style={{ background: s.color }} />{s.label}</span>)}
        </div>
        <div className="dash-stats">
          <div className="overlay dstat"><span>완료</span><b>{p.completed} <small>/ {p.total}</small></b></div>
          <div className="overlay dstat main"><span>{today || allDone ? '마지막 완료' : '예상 마지막 완료'} · 계획 {op.forecast.planLastCompleteAt}</span><b className={late > 0 ? 'late-text' : ''}>{op.forecast.lastCompleteAt} {late > 0 && <small>+{late}분</small>}</b></div>
          <button type="button" className="overlay dstat main" onClick={() => setBoard({})} title="생산 현황 보기"><span>22시 이후{!today && ' 예상'} ›</span><b className={op.forecast.overLimitCount ? 'bad-text' : ''}>{op.forecast.overLimitCount}대 <small>{op.forecast.overLimitCount ? `연장 ${minText(op.forecast.overtimeSec ?? 0)}` : `여유 ${22 * 60 - toMin(op.forecast.lastCompleteAt)}분`}</small></b></button>
        </div>
        {!today && <CameraBar fast={op.speed >= TOP_VIEW_SPEED} full={full} onFull={toggleFull} />}
        {dialog?.cell && <CellDetail cell={(op.cells ?? []).find((c) => shortCell(c.cellId) === dialog.cell)} code={dialog.cell} onClose={() => setDialog(null)} />}
      </StreamView>

      {dialog === 'stop' && <StopDialog op={op} onClose={() => setDialog(null)} onDone={() => { setDialog(null); summary.reload() }} />}
    </Tabs>
  )
}

const canStart = (state, deployment) => Boolean(deployment) && (state.reason === 'READY' || state.state === 'START_FAILED')

function StartButton({ state, deployment, onStarted }) {
  const [busy, setBusy] = useState(false)
  const [fail, setFail] = useState(null)
  async function start() {
    setBusy(true)
    setFail(null)
    try {
      onStarted(await api('/operations', { method: 'POST', body: { deploymentId: deployment.deploymentId } }))
    } catch (e) {
      setFail(e)
      setBusy(false)
    }
  }
  if (!canStart(state, deployment)) return null
  return (
    <>
      <button type="button" className="btn primary" onClick={start} disabled={busy}>{busy ? '시작 중…' : state.state === 'START_FAILED' ? '운영 다시 시작' : '운영 시작'}</button>
      {fail && <div className="notice error">{fail.message}</div>}
    </>
  )
}

// 마지막 배포가 이 화면 날짜의 것이 아닐 때. 다른 날 결과 대신 이 날짜의 상태만 보여 준다
function DayCard() {
  const runs = useApi(`/stats/runs?from=${PLAN_DATE}&to=${PLAN_DATE}&type=operation`)
  const deployments = useApi(`/deployments?planDate=${PLAN_DATE}`)
  const plan = useApi(`/production-plans/${PLAN_DATE}`)
  if (!runs.data || !deployments.data || (!plan.data && !plan.error)) {
    return <div className="overlay center idle"><Loading error={runs.error ?? deployments.error} onRetry={() => { runs.reload(); deployments.reload() }} /></div>
  }
  const done = runs.data.find((r) => r.status === 'COMPLETED')
  if (done) {
    return <IdleCard state={{ reason: 'LAST_COMPLETED' }} deployment={done.deployment} last={{ planDate: done.planDate, completed: done.completed, total: done.plan.vehicles, lastCompleteAt: done.actualLastCompleteAt, planLastCompleteAt: done.planLastCompleteAt, overLimitCount: done.overLimitCount }} />
  }
  return (
    <div className="overlay center idle">
      <h2>{shortDate(PLAN_DATE)} {deployments.data.length ? '운영 전' : '배포 전'}</h2>
      <p className="muted">{plan.data ? `계획 ${plan.data.total.vehicles}대` : plan.error.status === 404 ? '계획 없음' : '계획 확인 실패'}</p>
      <div className="row-gap"><a className="btn primary" href="#schedule">스케줄 최적화로</a></div>
    </div>
  )
}

function IdleCard({ state, deployment, last, onStarted }) {
  const startable = canStart(state, deployment)
  const title = state.state === 'START_FAILED' ? '운영 시작 실패' : state.state === 'STARTING' ? 'Unreal 시작 대기…' : IDLE_TEXT[state.reason] ?? '운영 대기 중'
  return (
    <div className="overlay center idle">
      <h2>{title}</h2>
      {deployment && <p className="muted">배포: {strategyLabel(deployment.strategyId)} · {deployment.method === 'AUTO' ? `${deployment.deployedAt.slice(11, 16)} 자동 배포` : `${deployment.deployedBy} ${deployment.deployedAt.slice(11, 16)}`}{deployment.approvedLateCount ? ` · 납기 지연 ${deployment.approvedLateCount}대 승인` : ''}</p>}
      {last && <p>{shortDate(last.planDate)} <b>{last.completed} / {last.total}대</b> 완료 · 마지막 <b>{last.lastCompleteAt}</b> (계획 {last.planLastCompleteAt}) · 22시 이후 <b>{last.overLimitCount}대</b></p>}
      <div className="row-gap">
        <StartButton state={state} deployment={deployment} onStarted={onStarted} />
        {last && <a className="btn primary" href="#reports">계획과 실적 비교</a>}
        <a className={`btn ${startable || last ? '' : 'primary'}`} href="#schedule">스케줄 최적화로</a>
      </div>
    </div>
  )
}

function Alerts({ alerts, onLine }) {
  const [open, setOpen] = useState(true)
  if (!alerts.data) return <div className="overlay"><Loading error={alerts.error} onRetry={alerts.reload} /></div>
  return (
    <section className="overlay alert-card" aria-label="알림">
      <button type="button" className="alert-toggle" onClick={() => setOpen(!open)} aria-expanded={open}>
        <b>알림</b> {alerts.data.length > 0 && <span className="count">{alerts.data.length}</span>} <span className="muted">{open ? '접기 ▴' : '펼치기 ▾'}</span>
      </button>
      {open && (
        <ul className="alerts">
          {alerts.data.map((a) => (
            <li key={a.id}>
              <b className={NOT_PROBLEM.includes(a.kind) ? '' : 'bad-text'}>{a.at} {ALERT_KIND[a.kind] ?? '알림'}</b>
              <span>{a.text}</span>
              {a.lineId && <button type="button" className="link" onClick={() => onLine(a.lineId)}>차량 보기 ›</button>}
            </li>
          ))}
          {!alerts.data.length && <li className="muted">알림 없음</li>}
        </ul>
      )}
    </section>
  )
}

function CellDetail({ cell, code, onClose }) {
  return (
    <div className="overlay bottom-right cell-detail">
      <div className="live-head">{code} <span className="spacer" /><button type="button" className="icon-btn" onClick={onClose} aria-label="셀 상세 닫기">✕</button></div>
      {!cell ? <p className="muted small">정보 없음</p> : (
        <ul className="kv small">
          <li><span>상태</span><b>{CELL_STATE[cell.state]?.label ?? cell.state}</b></li>
          <li><span>작업 차량</span><b className="mono">{cell.vehicleId ?? '—'}</b></li>
          {cell.remainingSec > 0 && <li><span>남은 시간</span><b>{minText(cell.remainingSec)}</b></li>}
          <li><span>버퍼</span><b>{cell.queue} / 3칸</b></li>
          <li><span>가동률</span><b>{Math.round(cell.util * 100)}%</b></li>
        </ul>
      )}
    </div>
  )
}

function StopDialog({ op, onClose, onDone }) {
  const preview = useApi(`/operations/${op.operationId}/stop-preview`)
  const [busy, setBusy] = useState(false)
  const [fail, setFail] = useState(null)
  const left = preview.data?.notCompleted ?? op.progress.total - op.progress.completed
  async function stop() {
    setBusy(true)
    setFail(null)
    try {
      await api(`/operations/${op.operationId}/stop`, { method: 'POST' })
      onDone()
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
      <p>남은 차량 <b>{left}대</b>{preview.data?.lines ? ` (계획 ${preview.data.lines}건)` : ''} 생산 안 함 · 되돌릴 수 없음</p>
      {fail && <div className="notice error">중지 실패: {fail.message}</div>}
    </Dialog>
  )
}
