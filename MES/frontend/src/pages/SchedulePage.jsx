import { useEffect, useState } from 'react'
import { api } from '../api/client.js'
import { DEFAULT_LIMITS } from '../api/mock.js'
import StreamView from '../components/StreamView.jsx'
import WorkOrdersDialog from '../components/WorkOrdersDialog.jsx'
import { Card, Dialog, Loading } from '../components/ui.jsx'
import { OBJ, minText, toMin } from '../format.js'
import { useApi } from '../useApi.js'

const PLAN_DATE = '2026-12-15'
// 목적마다 한도 하나. step = −/+ 한 번에 바뀌는 양
const GOALS = [
  { key: 'MAKESPAN', label: '생산성 최대', limit: 'latestCompleteAt', text: '완료 마지노선', step: 10, unit: '' },
  { key: 'SLACK', label: '납기 여유 최대', limit: 'minSlackMin', text: '최소 여유', step: 10, unit: '분 이상' },
  { key: 'SETUP', label: '공정 전환 최소', limit: 'maxSetupCount', text: '전환', step: 1, unit: '회 이하' },
  { key: 'BALANCE', label: '자원 부하 균형', limit: 'maxCellUtilSpreadPct', text: '가동률 편차', step: 1, unit: '% 이하' },
]
const hm = (min) => `${String(Math.floor(min / 60)).padStart(2, '0')}:${String(min % 60).padStart(2, '0')}`

function bump(limit, value, dir, step) {
  if (limit === 'latestCompleteAt') return hm(Math.min(24 * 60 - 10, Math.max(6 * 60, toMin(value) + dir * step)))
  return Math.max(0, value + dir * step)
}

export default function SchedulePage() {
  const latest = useApi(`/calculations/latest?planDate=${PLAN_DATE}`)
  const [objectives, setObjectives] = useState(GOALS.map((g) => g.key))
  const [limits, setLimits] = useState(DEFAULT_LIMITS)
  const [calc, setCalc] = useState(null)
  const [busy, setBusy] = useState(false)
  const [calcError, setCalcError] = useState(null)
  const [selectedKey, setSelectedKey] = useState(null)
  const [folded, setFolded] = useState(false)
  const [dialog, setDialog] = useState(null)
  const [deployed, setDeployed] = useState(null)

  const result = calc ?? latest.data
  const rows = result?.rows ?? []
  const row = rows.find((r) => r.key === selectedKey) ?? rows.find((r) => r.isDefault) ?? rows[0]
  const changed = result && (JSON.stringify(objectives) !== JSON.stringify(result.objectives) || JSON.stringify(limits) !== JSON.stringify(result.limits))

  async function calculate() {
    if (!objectives.length) return
    setBusy(true)
    setCalcError(null)
    try {
      setCalc(await api(`/production-plans/${PLAN_DATE}/calculations`, { method: 'POST', body: { objectives, limits } }))
    } catch (e) {
      setCalcError(e)
    } finally {
      setBusy(false)
    }
  }

  const toggle = (key) => setObjectives((o) => (o.includes(key) ? o.filter((k) => k !== key) : GOALS.map((g) => g.key).filter((k) => k === key || o.includes(k))))

  if (!result) return <Loading error={latest.error} onRetry={latest.reload} />

  return (
    <div className={`page schedule ${folded ? 'folded' : ''}`}>
      {folded ? (
        <button type="button" className="rail" onClick={() => setFolded(false)} aria-label="조건·안 비교 펼치기">
          <span>▶</span><span className="rail-text">조건 · 안 비교</span>
          {row && <span className="rail-pick" style={{ background: OBJ[row.key].color }}>{OBJ[row.key].short}</span>}
        </button>
      ) : (
        <Card className="left" title="조건 · 계산" right={<button type="button" className="icon-btn" onClick={() => setFolded(true)} aria-label="왼쪽 접기">◀</button>}>
          <p className="muted small">계획 {PLAN_DATE.slice(5).replace('-', '/')} · {result.basis.vehicles}대 · 기준정보 v{result.basis.masterVersion}</p>
          <ul className="goals">
            {GOALS.map((g) => {
              const on = objectives.includes(g.key)
              const v = limits[g.limit]
              return (
                <li key={g.key} className={on ? '' : 'off'}>
                  <label><input type="checkbox" checked={on} onChange={() => toggle(g.key)} /> <span className="sw" style={{ background: OBJ[g.key].color }} />{g.label}</label>
                  <span className="limit">
                    <span className="muted">{g.text}</span>
                    <button type="button" className="step" disabled={!on} onClick={() => setLimits({ ...limits, [g.limit]: bump(g.limit, v, -1, g.step) })} aria-label={`${g.text} 줄이기`}>−</button>
                    <b>{v}{g.unit}</b>
                    <button type="button" className="step" disabled={!on} onClick={() => setLimits({ ...limits, [g.limit]: bump(g.limit, v, 1, g.step) })} aria-label={`${g.text} 늘리기`}>+</button>
                  </span>
                </li>
              )
            })}
          </ul>
          <button type="button" className="btn primary block" onClick={calculate} disabled={busy || !objectives.length}>{busy ? '계산 중…' : '계산하기'}</button>
          <p className={`small ${changed ? 'warn-text' : 'muted'}`}>
            {!objectives.length ? '목적을 하나 이상 골라 주세요' : changed ? '조건이 바뀌었어요. 계산하기를 눌러야 아래 표가 바뀝니다' : `${result.calculatedAt.slice(11, 16)} 계산 · ${result.elapsedMs / 1000}초`}
          </p>
          {calcError && <div className="notice error">계산 실패: {calcError.message}</div>}

          <h3 className="sub-title">안 비교</h3>
          <div className="table-wrap">
            <table className="table compact">
              <thead><tr><th>안</th><th className="num">넘김</th><th className="num">완료</th><th className="num">여유</th><th className="num">전환</th><th className="num">편차</th></tr></thead>
              <tbody>
                {rows.map((r) => (
                  <tr key={r.key} className={`${r === row ? 'selected' : ''} ${r.status === 'LIMIT_FAILED' ? 'failed' : ''}`} onClick={() => setSelectedKey(r.key)} tabIndex={0} onKeyDown={(e) => e.key === 'Enter' && setSelectedKey(r.key)} title={r.status === 'LIMIT_FAILED' ? '한도를 못 맞춘 안 (참고용)' : r.label}>
                    <td><span className="sw" style={{ background: OBJ[r.key].color }} />{OBJ[r.key].short}{r.isDefault && <span className="tag">기본</span>}</td>
                    <td className={`num ${r.kpi.overLimitCount ? 'bad-text' : ''}`}>{r.kpi.overLimitCount}</td>
                    <td className={`num ${r.failed?.includes('latestCompleteAt') ? 'bad-text' : ''}`}>{r.kpi.lastCompleteAt}</td>
                    <td className={`num ${r.failed?.includes('minSlackMin') || r.kpi.minSlackSec < 0 ? 'bad-text' : ''}`}>{minText(r.kpi.minSlackSec)}</td>
                    <td className={`num ${r.failed?.includes('maxSetupCount') ? 'bad-text' : ''}`}>{r.kpi.setupCount}</td>
                    <td className={`num ${r.failed?.includes('maxCellUtilSpreadPct') ? 'bad-text' : ''}`}>{r.kpi.cellUtilSpreadPct}%</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
          <p className="muted small">넘김 = 22:00 넘는 차량 수. 빨간 칸 = 한도 못 맞춤. 줄을 누르면 오른쪽에서 그 안을 재생해요.</p>

          {row && <Picked scheduleId={row.scheduleId} />}
        </Card>
      )}

      <div className="right">
        {row && <Preview key={row.scheduleId} row={row} />}
        <div className="bottom-bar">
          {row && <span><span className="sw" style={{ background: OBJ[row.key].color }} /><b>{row.label}</b> {row.status === 'LIMIT_FAILED' && <span className="bad-text">한도 못 맞춤</span>}</span>}
          {deployed && <span className="good-text">배포됨: {deployed.label} ({deployed.deployedAt.slice(11, 16)})</span>}
          <span className="spacer" />
          <button type="button" className="btn" disabled={!row} onClick={() => setDialog('orders')}>작업지시 보기</button>
          <button type="button" className="btn primary" disabled={!row} onClick={() => setDialog('deploy')}>이 안을 운영에 배포</button>
        </div>
      </div>

      {dialog === 'orders' && <WorkOrdersDialog scheduleId={row.scheduleId} label={row.label} onClose={() => setDialog(null)} />}
      {dialog === 'deploy' && <DeployDialog row={row} onClose={() => setDialog(null)} onDone={(d) => { setDeployed(d); setDialog(null) }} />}
    </div>
  )
}

function Picked({ scheduleId }) {
  const { data, error, reload } = useApi(`/schedules/${scheduleId}`)
  if (!data) return <Loading error={error} onRetry={reload} />
  const util = Object.entries(data.cellUtil)
  return (
    <>
      <h3 className="sub-title">선택안 · 투입 순서</h3>
      <ol className="chips">{data.lineOrder.map((id) => <li key={id}>{id.slice(-2)}</li>)}</ol>
      <h3 className="sub-title">셀 예상 가동률</h3>
      <ul className="util">
        {util.map(([cell, u]) => (
          <li key={cell}><span>{cell}</span><span className="bar"><span style={{ width: `${u * 100}%`, background: u >= 0.95 ? '#dc2626' : '#3b82f6' }} /></span><b>{Math.round(u * 100)}%</b></li>
        ))}
      </ul>
    </>
  )
}

function Preview({ row }) {
  const [live, setLive] = useState(null)
  const [error, setError] = useState(null)
  const [playing, setPlaying] = useState(true)
  const [speed, setSpeed] = useState(10)
  const [t, setT] = useState(0)

  useEffect(() => {
    let alive = true
    api('/previews', { method: 'POST', body: { scheduleId: row.scheduleId } }).then((r) => alive && setLive(r.live), (e) => alive && setError(e))
    return () => { alive = false }
  }, [row.scheduleId])

  // shortcut: 시뮬 시각을 화면에서 흘린다. 백엔드 STOMP(/topic/previews/{id})가 열리면 그 값을 받는다.
  useEffect(() => {
    if (!playing || !live) return undefined
    const id = setInterval(() => setT((s) => Math.min(s + speed, 16 * 3600)), 1000)
    return () => clearInterval(id)
  }, [playing, speed, live])

  const clock = hm(6 * 60 + Math.floor(t / 60))
  return (
    <StreamView seed={row.key.length}>
      {error && <div className="overlay top-left notice error">재생 요청 실패: {error.message}</div>}
      {live && (
        <div className="overlay top-left pace">
          <span><span className="muted">예상</span> <b>{live.estLastCompleteAt}</b></span>
          <span><span className="muted">실제 페이스</span> <b className={toMin(live.projectedLastCompleteAt) > toMin(live.estLastCompleteAt) ? 'warn-text' : ''}>{live.projectedLastCompleteAt}</b></span>
          <span><span className="muted">AGV 대기</span> <b>{minText(live.agvWaitSec)}</b></span>
        </div>
      )}
      <div className="overlay bottom-center player">
        <button type="button" className="icon-btn" onClick={() => setPlaying(!playing)} aria-label={playing ? '일시정지' : '재생'}>{playing ? '❚❚' : '▶'}</button>
        <button type="button" className="icon-btn" onClick={() => setT(0)} aria-label="처음부터">⟲</button>
        {[1, 10, 30, 60].map((s) => <button type="button" key={s} className={`speed ${speed === s ? 'on' : ''}`} onClick={() => setSpeed(s)}>×{s}</button>)}
        <span className="mono">{clock}</span>
      </div>
    </StreamView>
  )
}

function DeployDialog({ row, onClose, onDone }) {
  const { data, error, reload } = useApi(`/schedules/${row.scheduleId}/deploy-preview`)
  const [busy, setBusy] = useState(false)
  const [fail, setFail] = useState(null)
  async function deploy() {
    setBusy(true)
    setFail(null)
    try {
      onDone(await api(`/schedules/${row.scheduleId}/deploy`, { method: 'POST' }))
    } catch (e) {
      setFail(e)
      setBusy(false)
    }
  }
  return (
    <Dialog title="이 안을 운영에 배포할까요?" onClose={onClose} footer={
      <>
        <button type="button" className="btn" onClick={onClose}>취소</button>
        <button type="button" className="btn primary" onClick={deploy} disabled={!data || busy || data.outdated}>{busy ? '배포 중…' : '배포'}</button>
      </>
    }>
      {!data ? <Loading error={error} onRetry={reload} /> : (
        <>
          <ul className="kv">
            <li><span>안</span><b>{data.label}</b></li>
            <li><span>차량</span><b>{data.vehicles}대 · 06:00 투입 시작</b></li>
            <li><span>기준정보</span><b>v{data.masterVersion}</b></li>
          </ul>
          {data.overLimitCount > 0 && <div className="notice error">22:00을 넘는 차량이 {data.overLimitCount}대예요 (잔업 {minText(data.overtimeSec)}). 그래도 배포할 수 있어요.</div>}
          {data.outdated && <div className="notice error">계산 뒤에 생산계획이나 기준정보가 바뀌었어요. 다시 계산해 주세요.</div>}
          <p className="muted small">배포하면 작업지시가 확정되고 Unreal이 이 순서로 운영을 시작해요. 05:50까지 고르지 않으면 기본 목적 1등 안이 자동 배포돼요.</p>
          {fail && <div className="notice error">배포 실패: {fail.message}</div>}
        </>
      )}
    </Dialog>
  )
}
