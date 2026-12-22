import { useEffect, useMemo, useState } from 'react'
import { api, isMock } from '../api/client.js'
import { strategyLabel } from '../api/strategy.js'
import StreamView from '../components/StreamView.jsx'
import SwitchLoading from '../components/SwitchLoading.jsx'
import WorkOrdersDialog from '../components/WorkOrdersDialog.jsx'
import { Dialog, Loading } from '../components/ui.jsx'
import { CELL_STATE, minText, toMin } from '../format.js'
import { SIM_SPEEDS, TOP_VIEW_SPEED, onFreeCamera, sendStreamCommand } from '../stream.js'
import { useApi } from '../useApi.js'
import { useLiveStatus, useTopic } from '../useLive.js'
import { useSwitchLoading } from '../useSwitchLoading.js'

const ALERT_KIND = { behindPlan: '계획보다 늦음', dueRisk: '납기 위험', autoDeployed: '05:50 자동 배포', cellBlock: '블로킹', releaseWait: '투입 대기', agvBlock: 'AGV 정체', erpImported: 'ERP 계획 수신', erpImportFailed: 'ERP 수신 실패' }
const IDLE_TEXT = {
  NO_DEPLOYED_PLAN: '운영 중인 계획이 없어요',
  READY: '배포된 안이 운영 시작을 기다리고 있어요',
  LAST_STOPPED: '운영이 중지됐어요',
  LAST_COMPLETED: '오늘 운영이 끝났어요',
}
// Unreal 카메라 프리셋 이름(PR 34): overview · inbound · cells · outbound · top(지붕을 빼고 위에서)
const CAMERA = [['overview', '공장 전체'], ['inbound', '입고'], ['cells', '셀 구역'], ['outbound', '출고'], ['top', '위에서 보기']]
const REPORT_LOST_SEC = 10
const CLOCK_MS = 5000
const shortCell = (id) => id.replace('-0', '') // CM-01 → CM1

export default function DashboardPage() {
  const summary = useApi('/dashboard/summary')
  const alerts = useApi('/dashboard/alerts?limit=20')
  const [dialog, setDialog] = useState(null)
  const [kpi, setKpi] = useState(null)
  const [lastReport, setLastReport] = useState(null)
  const [now, setNow] = useState(() => Date.now())
  const [speedChoice, setSpeedChoice] = useState(null)
  const live = useLiveStatus()
  // 운영 중이 아니면 오늘 배포안의 저장된 기록을 지금 시각까지만 보여 준다
  const today = summary.data?.operation ? null : summary.data?.today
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

  if (!summary.data) return <div className="page dashboard"><StreamView record="불러오는 중"><div className="overlay top-left"><Loading error={summary.error} onRetry={summary.reload} /></div></StreamView></div>
  const { pipeline, operationState: state } = summary.data

  if (!op) {
    return (
      <div className="page dashboard">
        <StreamView record="운영 중이 아니에요">
          {loading ? cover : <IdleCard state={state} deployment={pipeline.deployment} onStarted={started} />}
        </StreamView>
      </div>
    )
  }

  const reportAt = Math.max(lastReport ?? 0, Date.parse(op.lastReportAt ?? '') || 0)
  const silentSec = isMock || today || !reportAt ? 0 : Math.floor((now - reportAt) / 1000)
  const completed = (today ? null : kpi?.completed) ?? op.progress.completed
  const p = { ...op.progress, completed, waiting: Math.max(0, op.progress.total - completed - op.progress.inProgress) }
  const late = toMin(op.forecast.lastCompleteAt) - toMin(op.forecast.planLastCompleteAt)
  const t = (today ? null : kpi?.t) ?? op.t
  const simClock = `${String(6 + Math.floor(t / 3600)).padStart(2, '0')}:${String(Math.floor((t % 3600) / 60)).padStart(2, '0')}`
  const allDone = p.completed >= p.total
  const cells = Object.fromEntries((op.cells ?? []).map((c) => [shortCell(c.cellId), c]))
  const selectedSpeed = speedChoice?.runId === op.runId ? speedChoice.speed : op.speed

  return (
    <div className="page dashboard">
      <StreamView key={video.key} onFrame={video.onFrame} cells={cells} agvs={op.agvs} record={today && '저장된 Unreal 기록으로 그린 공장'} onCellClick={(code) => setDialog({ cell: code })}>
        {cover}
        {live === 'closed' && <div className="band warn">실시간 연결이 끊겼어요 · 3초마다 다시 연결 중</div>}
        {silentSec > REPORT_LOST_SEC && <div className="band bad">Unreal 보고가 {silentSec}초째 없어요 · 계속되면 "연결 끊김"으로 기록돼요</div>}
        <div className="dash-left">
          <section className="overlay live-card" aria-label="운영 현황">
            <div className="live-head"><span className="live-pill">{today ? '지금' : op.status === 'PAUSED' ? '일시정지' : 'LIVE'}</span> {today ? '오늘 공장' : '운영 현황'} · {op.runId}</div>
            <div className="small muted">배포안 {strategyLabel(pipeline.deployment?.strategyId)} · {pipeline.planDate.slice(5).replace('-', '/')} {today ? (allDone ? `${op.forecast.lastCompleteAt}에 모두 완료` : simClock) : `(D1) ${simClock} · x${selectedSpeed}`}</div>
            <div className="small muted">AGV {op.agvCount}대 중 운행 {op.agvActive} · 복귀 {op.agvCount - op.agvActive}</div>
            <div className="live-actions">
              <button type="button" className="btn small outline" onClick={() => setDialog('orders')}>작업 대상 보기</button>
              {today ? <StartButton state={state} deployment={pipeline.deployment} onStarted={started} /> : <>
                <span className="muted small">다 만들면 자동 완료</span>
                <button type="button" className="link-btn" onClick={() => setDialog('stop')}>운영 중지</button>
              </>}
            </div>
          </section>
          <Alerts alerts={alerts} />
        </div>
        <div className="overlay legend small" aria-label="셀 색 범례">
          <span className="muted">테두리 = 공정 · 안쪽 색 = 상태 · 셀을 누르면 상세</span>
          {Object.values(CELL_STATE).map((s) => <span key={s.label}><i style={{ background: s.color }} />{s.label}</span>)}
        </div>
        <div className="dash-stats">
          <div className="overlay dstat"><span>완료</span><b>{p.completed} <small>/ {p.total}</small></b></div>
          <div className={`overlay dstat ${late > 0 ? 'late' : ''}`}><span>{allDone ? '마지막 완료' : '예상 마지막 완료'} · 계획 {op.forecast.planLastCompleteAt}</span><b className={late > 0 ? 'warn-text' : ''}>{op.forecast.lastCompleteAt} {late > 0 && <small className="warn-text">+{late}분</small>}</b></div>
          <a href="#plans" className="overlay dstat"><span>22:00 넘김 예상</span><b className={op.forecast.overLimitCount ? 'bad-text' : 'good-text'}>{op.forecast.overLimitCount}대 <small>{op.forecast.overLimitCount ? `연장 ${minText(op.forecast.overtimeSec ?? 0)}` : `여유 ${22 * 60 - toMin(op.forecast.lastCompleteAt)}분`}</small></b><em>생산계획 보기 ›</em></a>
          <div className="overlay dstat"><span>셀 가동률</span><b>{Math.round(op.cellUtilAvg * 100)}%</b></div>
        </div>
        {!today && <>
          <CameraBar locked={selectedSpeed >= TOP_VIEW_SPEED} />
          <SpeedBar speed={selectedSpeed} onChange={(speed) => setSpeedChoice({ runId: op.runId, speed })} />
        </>}
        {dialog?.cell && <CellDetail cell={(op.cells ?? []).find((c) => shortCell(c.cellId) === dialog.cell)} code={dialog.cell} onClose={() => setDialog(null)} />}
      </StreamView>

      {dialog === 'orders' && <WorkOrdersDialog planDate={pipeline.planDate} label={strategyLabel(pipeline.deployment?.strategyId)} onClose={() => setDialog(null)} />}
      {dialog === 'stop' && <StopDialog op={op} onClose={() => setDialog(null)} onDone={() => { setDialog(null); summary.reload() }} />}
    </div>
  )
}

function SpeedBar({ speed, onChange }) {
  const [note, setNote] = useState('')
  const choose = (next) => {
    if (!sendStreamCommand('sim.speed', { x: next })) {
      setNote('영상 연결 후 바꿀 수 있어요')
      return
    }
    onChange(next)
    setNote('')
  }
  return (
    <div className="overlay speed-bar" role="toolbar" aria-label="시뮬레이션 배속">
      <span className="muted small">배속</span>
      {SIM_SPEEDS.map((value) => <button type="button" key={value} className={`speed ${speed === value ? 'on' : ''}`} aria-pressed={speed === value} onClick={() => choose(value)}>{value}×</button>)}
      {note && <span className="warn-text small" role="status">{note}</span>}
    </div>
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

function IdleCard({ state, deployment, onStarted }) {
  const startable = canStart(state, deployment)
  const title = state.state === 'START_FAILED' ? 'Unreal이 운영을 시작하지 못했어요' : state.state === 'STARTING' ? 'Unreal 시작을 기다리는 중…' : IDLE_TEXT[state.reason] ?? '운영 대기 중'
  return (
    <div className="overlay center idle">
      <h2>{title}</h2>
      {deployment && <p className="muted">배포된 안: {strategyLabel(deployment.strategyId)} · {deployment.method === 'AUTO' ? '05:50 자동 배포' : `${deployment.deployedBy} ${deployment.deployedAt.slice(11, 16)}`}</p>}
      {startable && <p className="muted small">보통은 06:00에 자동으로 시작해요. 지금 바로 시작하려면 아래 버튼을 누르세요.</p>}
      <div className="row-gap">
        <StartButton state={state} deployment={deployment} onStarted={onStarted} />
        <a className={`btn ${startable ? '' : 'primary'}`} href="#schedule">스케줄 최적화로</a>
      </div>
    </div>
  )
}

function Alerts({ alerts }) {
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
              <b className="bad-text">{a.at} {ALERT_KIND[a.kind] ?? '알림'}</b>
              <span>{a.text}</span>
              {a.lineId && <a href="#plans">차량 보기 ›</a>}
            </li>
          ))}
          {!alerts.data.length && <li className="muted">알림 없음</li>}
        </ul>
      )}
    </section>
  )
}

function CameraBar({ locked }) {
  const [chosen, setView] = useState('overview')
  // 1200배속이면 위에서 보기로 고정하고, 배속을 낮춰도 그 시점에 머문다.
  if (locked && chosen !== 'top') setView('top')
  const view = locked ? 'top' : chosen
  const [note, setNote] = useState('')
  const send = (name) => {
    if (locked) return
    setView(name)
    const sent = name === 'free' ? sendStreamCommand('camera.free') : sendStreamCommand('camera.preset', { name })
    setNote(sent ? '' : '영상이 연결되면 시점이 바뀌어요')
  }
  // 영상 위에서 끌면 Unreal이 자유 시점으로 바뀐다. 버튼 표시도 맞춘다.
  useEffect(() => onFreeCamera(() => { if (!locked) setView('free') }), [locked])
  return (
    <div className="overlay camera-bar" role="toolbar" aria-label="3D 카메라 시점">
      <span className="muted small">3D 카메라 시점</span>
      {CAMERA.map(([name, label]) => <button type="button" key={name} className={`btn small ${view === name ? 'primary' : ''}`} aria-pressed={view === name} onClick={() => send(name)} disabled={locked}>{label}</button>)}
      <button type="button" className={`btn small ${view === 'free' ? 'primary' : ''}`} aria-pressed={view === 'free'} onClick={() => send('free')} disabled={locked} title="영상 위에서 끌기 = 둘러보기 · 오른쪽 끌기 = 이동 · 휠 = 확대 · WASD·QE = 이동">자유 시점</button>
      {locked && <span className="muted small">1200×에서는 위에서 보기로 고정</span>}
      {note && <span className="warn-text small" role="status">{note}</span>}
    </div>
  )
}

function CellDetail({ cell, code, onClose }) {
  return (
    <div className="overlay bottom-right cell-detail">
      <div className="live-head">{code} <span className="spacer" /><button type="button" className="icon-btn" onClick={onClose} aria-label="셀 상세 닫기">✕</button></div>
      {!cell ? <p className="muted small">이 셀 정보가 아직 없어요</p> : (
        <ul className="kv small">
          <li><span>상태</span><b>{CELL_STATE[cell.state]?.label ?? cell.state}</b></li>
          <li><span>작업 차량</span><b className="mono">{cell.vehicleId ?? '—'}</b></li>
          <li><span>남은 시간</span><b>{cell.remainingSec ? minText(cell.remainingSec) : '—'}</b></li>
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
      <p>생산 완료 안 된 차량 <b>{left}대</b>{preview.data?.lines ? ` (계획 ${preview.data.lines}건)` : ''}는 생산되지 않고 "중지"로 기록돼요. 되돌릴 수 없어요.</p>
      {fail && <div className="notice error">중지 실패: {fail.message}</div>}
    </Dialog>
  )
}
