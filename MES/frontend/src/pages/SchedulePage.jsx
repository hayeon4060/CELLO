import { useRef, useState } from 'react'
import { api, PLAN_DATE } from '../api/client.js'
import { DEFAULT_RULE_VERSION, RULE_VERSIONS, failedLimits, ruleVersionText, strategyLabel, toRow } from '../api/strategy.js'
import CameraBar from '../components/CameraBar.jsx'
import StreamView from '../components/StreamView.jsx'
import SwitchLoading from '../components/SwitchLoading.jsx'
import WorkOrdersDialog from '../components/WorkOrdersDialog.jsx'
import { Dialog, Loading } from '../components/ui.jsx'
import { CELL_TINT, OBJ, minText, shortDate, toMin } from '../format.js'
import { useApi } from '../useApi.js'
import { SIM_SPEEDS, sendStreamCommand } from '../stream.js'
import { useTopic } from '../useLive.js'
import { isWaiting } from '../switchLoading.js'
import { useSwitchLoading } from '../useSwitchLoading.js'
import { pickRun, startRun, stopRun, useUnrealRuns } from '../useUnrealRuns.js'

// 화면 기본 한도. 백엔드로 보내지 않고 화면에서 결과를 거른다(새 전략 계약에는 한도 필드가 없음).
const DEFAULT_LIMITS = { latestCompleteAt: '21:30', minSlackMin: 60, maxSetupCount: 25, maxCellUtilSpreadPct: 10 }
// 목적마다 한도 하나. step = −/+ 한 번에 바뀌는 양. sign/unit = 목업 표기(≤ 21:30, ≥ 60분)
const GOALS = [
  { key: 'MAKESPAN', label: '생산성 최대', limit: 'latestCompleteAt', text: '완료 마지노선', sign: '≤', step: 10, unit: '' },
  { key: 'SLACK', label: '납기 여유 최대', limit: 'minSlackMin', text: '최소 여유', sign: '≥', step: 10, unit: '분' },
  { key: 'SETUP', label: '공정 전환 최소', limit: 'maxSetupCount', text: '전환 횟수', sign: '≤', step: 1, unit: '회' },
  { key: 'BALANCE', label: '자원 부하 균형', limit: 'maxCellUtilSpreadPct', text: '가동률 편차', sign: '≤', step: 1, unit: '%p' },
]
// 목적별로 굵게 보일 지표 칸
const BOLD = { MAKESPAN: 'done', SLACK: 'slack', SETUP: 'setup', BALANCE: 'spread' }
const hm = (min) => `${String(Math.floor(min / 60)).padStart(2, '0')}:${String(min % 60).padStart(2, '0')}`
// 받침 있으면 "을", 없으면 "를"
const eul = (word) => { const c = word.charCodeAt(word.length - 1); return c >= 0xac00 && c <= 0xd7a3 && (c - 0xac00) % 28 ? '을' : '를' }

function bump(limit, value, dir, step) {
  if (limit === 'latestCompleteAt') return hm(Math.min(24 * 60 - 10, Math.max(6 * 60, toMin(value) + dir * step)))
  return Math.max(0, value + dir * step)
}

export default function SchedulePage() {
  const latest = useApi(`/calculations/latest?planDate=${PLAN_DATE}`)
  const [objectives, setObjectives] = useState(GOALS.map((g) => g.key))
  const [limits, setLimits] = useState(DEFAULT_LIMITS)
  const [usedLimits, setUsedLimits] = useState(DEFAULT_LIMITS) // 지금 표를 만들 때 쓴 한도
  const [pickedVersion, setPickedVersion] = useState(null)
  const [calc, setCalc] = useState(null)
  const [busy, setBusy] = useState(false)
  const [calcError, setCalcError] = useState(null)
  const [selectedKey, setSelectedKey] = useState(null)
  const [folded, setFolded] = useState(false)
  const [dialog, setDialog] = useState(null)
  const deployments = useApi(`/deployments?planDate=${PLAN_DATE}`)
  const settings = useApi('/master/operation')
  const [plansChanged, setPlansChanged] = useState(false)
  const [pickedSpeed, setPickedSpeed] = useState(null) // 이 화면에서 고른 배속. 고르기 전에는 Unreal의 배속을 건드리지 않는다
  const speed = pickedSpeed ?? DEFAULT_SPEED
  const { runs, all, running, local, reload: reloadRuns } = useUnrealRuns(true)
  const { loading, send: sendLoading, video, reconnect } = useSwitchLoading(all, local)
  const shownSpeed = pickedSpeed ?? (running || local?.other ? null : DEFAULT_SPEED) // 돌던 화면을 다시 열었거나 따로 켠 Unreal이면 지금 배속을 모르니 표시하지 않는다
  const [launching, setLaunching] = useState(false)
  const [runError, setRunError] = useState(null)
  // ERP가 계획을 다시 보내면(§12) 지금 결과가 오래됐다고 알린다
  useTopic(`/topic/production-plans/${PLAN_DATE}`, (m) => m?.outdated && setPlansChanged(true))
  const deployed = deployments.data?.at(-1)

  // 아직 계산한 적이 없으면 latest가 404 → 빈 표로 시작
  const none = latest.error?.status === 404
  const result = calc ?? latest.data
  // 계산 결과 줄 → 화면 줄. 한도는 계산기로 가지 않고, 계산하기를 누를 때 화면에서 검사해 "조건 미달"로 흐리게 한다.
  const rows = (result?.rows ?? []).map(toRow).map((r) => {
    const failed = r.status === 'OK' ? failedLimits(r.key, r.kpi, usedLimits) : []
    return { ...r, failed, status: r.status === 'OK' && failed.length ? 'LIMIT_FAILED' : r.status, isDefault: r.key === settings.data?.defaultObjective }
  })
  const row = rows.find((r) => r.key === selectedKey) ?? rows.find((r) => r.isDefault) ?? rows[0]
  // 고르기 전에는 지금 표를 만든 규칙 버전을 보여 준다. 결과가 없으면 기본 버전.
  const resultVersion = result?.rows[0]?.ruleSetVersion
  const ruleVersion = pickedVersion ?? resultVersion ?? DEFAULT_RULE_VERSION
  // 체크한 목적(+FIFO)이나 한도, 규칙 버전이 지금 표와 다르면 다시 계산해야 한다.
  const asked = ['FIFO', ...objectives]
  const changed = result && (JSON.stringify(asked) !== JSON.stringify(rows.map((r) => r.key)) || JSON.stringify(limits) !== JSON.stringify(usedLimits) || ruleVersion !== resultVersion)

  async function calculate() {
    if (!objectives.length) return
    setBusy(true)
    setCalcError(null)
    try {
      // 파라미터는 비워 보내면 계산기 기본값(docs/11 §3). 필수 주문 지정은 아직 화면에 없다.
      setCalc(await api(`/production-plans/${PLAN_DATE}/calculations`, { method: 'POST', body: { strategies: asked.map((strategyId) => ({ strategyId, ruleSetVersion: ruleVersion, params: {} })), requiredOrderIds: [] } }))
      setUsedLimits(limits)
      setPlansChanged(false)
    } catch (e) {
      setCalcError(e)
    } finally {
      setBusy(false)
    }
  }

  const acting = useRef(false) // 버튼이 꺼지기 전에 연달아 눌러도 한 번만
  async function runUnreal(action) {
    if (acting.current) return
    acting.current = true
    setLaunching(true)
    setRunError(null)
    try {
      await action()
    } catch (e) {
      setRunError(e)
    } finally {
      acting.current = false
      setLaunching(false)
      reloadRuns()
    }
  }

  // 안 하나를 돌리고 새 영상이 보일 때까지 로딩을 띄운다. 오류도 로딩 자리에 보여 준다
  const launch = (args, oldRunId) => runUnreal(async () => {
    sendLoading({ type: 'begin', args })
    try {
      if (oldRunId) await stopRun(oldRunId).catch(() => {}) // 이미 끝난 실행이면 실패해도 된다. 아직 돌고 있으면 startRun이 막는다
      sendLoading({ type: 'made', ...await startRun(...args) })
    } catch (e) {
      sendLoading({ type: 'fail', text: e.code === 'BUSY' ? '지금 운영 중이에요. 운영을 끝낸 뒤 눌러 주세요' : e.message })
    }
  })

  const toggle = (key) => setObjectives((o) => (o.includes(key) ? o.filter((k) => k !== key) : GOALS.map((g) => g.key).filter((k) => k === key || o.includes(k))))

  if (!result && !none) return <Loading error={latest.error} onRetry={latest.reload} />
  const outdated = result?.outdated || plansChanged
  const needCalc = busy || !result || changed || outdated || !objectives.length
  const elapsed = rows.reduce((s, r) => s + (r.kpi.computeMillis ?? 0), 0)

  return (
    <div className={`page schedule ${folded ? 'folded' : ''}`}>
      {folded ? (
        <nav className="rail" aria-label="안 고르기">
          <button type="button" className="rail-open" onClick={() => setFolded(false)} aria-label="조건·안 비교 펼치기">›</button>
          {rows.map((r) => (
            <button type="button" key={r.key} className={`rail-pick ${r === row ? 'on' : ''}`} style={{ color: OBJ[r.key].color }} onClick={() => setSelectedKey(r.key)} title={`${r.label} · 넘김 ${r.kpi.overLimitCount}대 · 완료 ${r.kpi.lastCompleteAt}`} aria-pressed={r === row}>{OBJ[r.key].short}</button>
          ))}
        </nav>
      ) : (
        <section className="card left" aria-label="조건과 안 비교">
          <div className="sch-sec">
            <div className="sch-head">
              <b>{shortDate(PLAN_DATE)}{result ? ` · ${result.basis.vehicles}대` : ''}</b>
              <Deadline deployed={deployed} settings={settings.data} />
              <span className="spacer" />
              <button type="button" className="fold-btn" onClick={() => setFolded(true)} aria-label="왼쪽 접기">‹</button>
            </div>
            <div className="sch-label">조건 · 계산</div>
            <ul className="goals">
              {GOALS.map((g) => {
                const on = objectives.includes(g.key)
                const v = limits[g.limit]
                return (
                  <li key={g.key} className={on ? '' : 'off'}>
                    <label><input type="checkbox" checked={on} disabled={busy} onChange={() => toggle(g.key)} /><span className="dot-c" style={{ background: OBJ[g.key].color }} />{g.label}</label>
                    <b className="limit-v" title={g.text}>{g.sign} {v}{g.unit}</b>
                    <button type="button" className="step" disabled={!on || busy} onClick={() => setLimits({ ...limits, [g.limit]: bump(g.limit, v, -1, g.step) })} aria-label={`${g.text} 줄이기`}>−</button>
                    <button type="button" className="step" disabled={!on || busy} onClick={() => setLimits({ ...limits, [g.limit]: bump(g.limit, v, 1, g.step) })} aria-label={`${g.text} 늘리기`}>+</button>
                  </li>
                )
              })}
            </ul>
            <label className="rule-version">규칙 버전
              <select value={ruleVersion} disabled={busy} onChange={(e) => setPickedVersion(e.target.value)}>
                {RULE_VERSIONS.map((v) => <option key={v.value} value={v.value}>{v.label}</option>)}
              </select>
            </label>
            {RULE_VERSIONS.find((v) => v.value === ruleVersion)?.note && <p className="small muted">{RULE_VERSIONS.find((v) => v.value === ruleVersion).note}</p>}
            {needCalc
              ? <button type="button" className="btn primary block" onClick={calculate} disabled={busy || !objectives.length}>{busy ? <><span className="spin" aria-hidden="true" />계산 중…</> : '계산하기'}</button>
              : <div className="btn block calc-done" role="status">✓ 계산됨 · {(elapsed / 1000).toFixed(2)}초</div>}
            {needCalc && !busy && <p className="small warn-text">{!objectives.length ? '목적을 하나 이상 골라 주세요' : !result ? '계산하기를 누르면 안 비교 표가 나와요' : changed ? '조건이 바뀌었어요. 계산하기를 눌러야 표가 바뀌어요' : '생산계획이나 기준정보가 바뀌었어요. 다시 계산해 주세요'}</p>}
            {calcError && <div className="notice error">계산 실패: {calcError.message}</div>}
          </div>

          <div className="sch-sec flush">
            <div className="sch-label pad">안 비교</div>
            {busy && <div className="calc-loading" role="status"><span className="spin" aria-hidden="true" />전략 {asked.length}개를 계산하고 있어요</div>}
            <table className={`table cmp ${busy ? 'stale' : ''}`} aria-busy={busy}>
              <thead><tr><th>실행</th><th>안</th><th className="num">넘김</th><th className="num">완료</th><th className="num">여유</th><th className="num">전환</th><th className="num">편차</th></tr></thead>
              <tbody>
                {rows.map((r) => {
                  const fail = (k) => (r.failed?.includes(k) ? 'bad-text' : '')
                  const bold = (k) => (BOLD[r.key] === k ? 'strong' : '')
                  return (
                    <tr key={r.key} className={`${r === row ? 'selected' : ''} ${r.status !== 'OK' ? 'failed' : ''}`} style={{ boxShadow: `inset 3px 0 0 ${OBJ[r.key].color}` }} onClick={() => setSelectedKey(r.key)} tabIndex={0} onKeyDown={(e) => e.key === 'Enter' && setSelectedKey(r.key)} aria-selected={r === row} title={r.status === 'INVALID' ? `계산 규칙 위반: ${r.violations.join(', ')}` : r.status === 'LIMIT_FAILED' ? '한도를 못 맞춘 안 (참고용)' : r.label}>
                      <td><RunButton row={r} run={pickRun(runs?.filter((x) => x.plan.vehicles === result?.basis.vehicles), running, r.key)} running={running} disabled={launching || isWaiting(loading) || needCalc || r.status === 'INVALID'} onStart={() => { setSelectedKey(r.key); setPickedSpeed(speed); sendStreamCommand('sim.speed', { x: speed }); launch([result.calcId, r.strategy, speed]) }} /></td>
                      <td><b>{r.label}</b>{r.status === 'LIMIT_FAILED' && <span className="tag fail">조건 미달</span>}{r.status === 'INVALID' && <span className="tag fail">규칙 위반</span>}</td>
                      <td className={`num ${r.kpi.overLimitCount ? 'bad-text' : ''}`}>{r.kpi.overLimitCount}대</td>
                      <td className={`num ${fail('latestCompleteAt')} ${bold('done')}`}>{r.kpi.lastCompleteAt}</td>
                      <td className={`num ${fail('minSlackMin') || (r.kpi.minSlackSec < 0 ? 'bad-text' : '')} ${bold('slack')}`}>{minText(r.kpi.minSlackSec)}</td>
                      <td className={`num ${fail('maxSetupCount')} ${bold('setup')}`}>{r.kpi.setupCount}회</td>
                      <td className={`num ${fail('maxCellUtilSpreadPct')} ${bold('spread')}`}>{r.kpi.cellUtilSpreadPct}</td>
                    </tr>
                  )
                })}
              </tbody>
            </table>
          </div>

          {row && <Picked row={row} />}
        </section>
      )}

      <div className="right">
        {runError && <div className="notice error">Unreal 실행 실패: {runError.code === 'BUSY' ? '지금 운영 중이에요. 운영을 끝낸 뒤 눌러 주세요' : runError.message}</div>}
        {!runError && local?.error && <div className="notice error">{local.error}. ▶를 누르면 다시 켜요</div>}
        {/* Unreal이 새로 뜨면 영상에 다시 붙는다 */}
        <StreamView key={`${local?.up ? 'on' : 'off'}-${video.key}`} onReady={() => pickedSpeed && sendStreamCommand('sim.speed', { x: pickedSpeed })} onFrame={video.onFrame}>
          <SwitchLoading loading={loading} onRetry={() => launch(loading.args, loading.runId)} onReconnect={reconnect} onClose={() => sendLoading({ type: 'close' })} />
          {running ? <Preview key={running.runId} run={running} local={local} busy={launching} onStop={() => { sendLoading({ type: 'close' }); runUnreal(() => stopRun(running.runId)) }} /> : (
            <div className="overlay top-left pace"><b>{unrealText(local, launching)}</b><a className="small" href="#compare">목적별 계산·실제 비교 보기</a></div>
          )}
        </StreamView>
        <div className="sch-actions">
          <button type="button" className="btn" onClick={() => setDialog('orders')}>작업 대상 보기</button>
          <CameraBar short />
          <div className="ctl" role="group" aria-label="배속">
            <span className="muted">배속</span>
            {SIM_SPEEDS.map((s) => <button type="button" key={s} className={shownSpeed === s ? 'on' : ''} onClick={() => { sendStreamCommand('sim.speed', { x: s }); setPickedSpeed(s) }} aria-pressed={shownSpeed === s}>{s}×</button>)}
          </div>
          <span className="spacer" />
          {row?.kpi.overLimitCount > 0 && <span className="bad-text strong" title="22:00 넘김">넘김 {row.kpi.overLimitCount}대</span>}
          <button type="button" className="btn primary big" disabled={busy || !row || row.status === 'INVALID'} onClick={() => setDialog('deploy')}>이 안을 운영에 배포</button>
        </div>
      </div>

      {dialog === 'orders' && <WorkOrdersDialog planDate={PLAN_DATE} label={row?.label} onClose={() => setDialog(null)} />}
      {dialog === 'deploy' && <DeployDialog row={row} result={result} outdated={outdated} current={deployed} onClose={() => setDialog(null)} onDone={() => { deployments.reload(); setDialog(null); location.hash = 'dashboard' }} />}
    </div>
  )
}

// 05:50 선택 마감 배지. 배포가 있으면 배포 정보, 없으면 남은 시간.
function Deadline({ deployed, settings }) {
  if (!settings) return null
  const label = GOALS.find((g) => g.key === settings.defaultObjective)?.label ?? settings.defaultObjective
  if (deployed) return <span className="badge ok" title="운영 시작(06:00) 전까지 다른 안으로 바꿀 수 있어요">배포됨 · {strategyLabel(deployed.strategyId)}</span>
  // shortcut: 브라우저 시계로 남은 시간을 센다. 서버 시각이 필요하면 summary에 now를 받는다
  const left = toMin(settings.selectDeadline) - (new Date().getHours() * 60 + new Date().getMinutes())
  return <span className="badge warn" title={`안 고르면 ${label} 자동 배포`}>{settings.selectDeadline} 마감 · {left > 0 ? `${Math.floor(left / 60)}:${String(left % 60).padStart(2, '0')} 남음` : '지남'}</span>
}

// 선택안: 전략과 파라미터 + 셀 예상 가동률 세로 막대. 투입 순서는 Unreal이 이 전략으로 정해서 여기엔 없다.
function Picked({ row }) {
  const params = Object.entries(row.strategy.params)
  return (
    <div className="sch-sec gray grow">
      <div className="sch-picked">선택안 <span className="dot-c" style={{ background: OBJ[row.key].color }} /><b>{row.label}</b></div>
      <div className="sch-label">전략 · 파라미터</div>
      <ol className="seq">
        <li title="규칙 버전"><b>{row.strategy.strategyId}</b> {ruleVersionText(row.key, row.strategy.ruleSetVersion)}</li>
        {params.length ? params.map(([k, v]) => <li key={k}><b>{k}</b> {String(v)}</li>) : <li>기본값</li>}
      </ol>
      <p className="small muted">투입 순서·시각은 Unreal이 이 전략으로 정해요</p>
      <div className="sch-label">셀 가동률 (예상)</div>
      <div className="vbars" role="img" aria-label={Object.entries(row.cellUtil).map(([c, u]) => `${c} ${Math.round(u * 100)}%`).join(', ')}>
        {Object.entries(row.cellUtil).map(([cell, u]) => (
          <div key={cell} className="vbar">
            <span className="v">{Math.round(u * 100)}</span>
            <span className="b" style={{ height: `${u * 100}%`, background: CELL_TINT[cell.slice(0, 2)] }} />
            <span className="c">{cell}</span>
          </div>
        ))}
      </div>
    </div>
  )
}

// 안 하나를 Unreal로 돌리는 버튼. 도는 중이면 진행, 끝까지 돌았으면 ✓를 붙인다.
function RunButton({ row, run, running, disabled, onStart }) {
  if (running && run === running) return <b className="run-now" title="Unreal이 이 안을 돌리는 중">{run.completed}/{run.plan.vehicles}</b>
  const done = run?.status === 'COMPLETED'
  const label = `${row.label} Unreal로 ${done ? '다시 ' : ''}돌리기`
  return <button type="button" className={`run-btn ${done ? 'done' : ''}`} disabled={disabled || Boolean(running)} onClick={(e) => { e.stopPropagation(); onStart() }} onKeyDown={(e) => e.stopPropagation()} aria-label={label} title={running ? '다른 안이 도는 중이에요' : label}>▶{done && ' ✓'}</button>
}

const DEFAULT_SPEED = 300 // 1200배는 시점이 고정돼서 처음에는 움직임이 보이는 300배로 둔다
const SLOW_OPEN_SEC = 40

const openingText = (sec) => `Unreal을 켜는 중 · ${sec ?? 0}초째${sec > SLOW_OPEN_SEC ? ' · 평소(15초쯤)보다 늦어요. PC에서 다른 무거운 작업이 도는지 봐 주세요' : ''}`
function unrealText(local, launching) {
  if (launching) return 'Unreal에 안을 보내고 있어요…'
  if (local?.other) return '따로 켠 Unreal이 있어요. ▶를 누르면 그 Unreal이 서버에서 받아 돌려요'
  if (local?.alive && !local.up) return openingText(local.openingSec)
  if (local?.alive && !local.ready) return '다음 안을 받을 준비 중이에요'
  if (local && !local.alive) return 'Unreal이 꺼져 있어요. ▶를 누르면 켜고 바로 돌려요'
  return '안 비교 표의 ▶를 누르면 그 안으로 Unreal이 돌아요'
}

// 지금 Unreal이 돌리는 안. 시각과 예상 완료는 백엔드가 실적을 받을 때마다 보낸다.
function Preview({ run, local, busy, onStop }) {
  const [live, setLive] = useState(null)
  useTopic(`/topic/previews/${run.runId}`, (m) => setLive(m.live))
  const [playing, setPlaying] = useState(true)
  const t = live?.t ?? 0
  const span = (toMin(run.planLastCompleteAt) - 6 * 60) * 60
  const pct = Math.min(1, t / span) * 100
  return (
    <>
      <div className="overlay top-left pace">
        <b>{run.deployment.label} · {run.completed}/{run.plan.vehicles}대</b>
        <span className="small muted">{live ? <>계산 {live.estLastCompleteAt} · 지금 속도면 <b className={toMin(live.projectedLastCompleteAt) > toMin(live.estLastCompleteAt) ? 'late-text' : ''}>{live.projectedLastCompleteAt}</b></> : local?.other ? '따로 켠 Unreal이 받기를 기다려요. 안 움직이면 그만 돌리기를 누르고 그 Unreal을 닫은 뒤 다시 눌러 주세요' : local?.up ? '작업지시를 보냈어요. 곧 움직여요' : openingText(local?.openingSec)}</span>
      </div>
      <div className="overlay top-right player">
        <button type="button" className="pbtn" onClick={() => { sendStreamCommand(playing ? 'sim.pause' : 'sim.resume'); setPlaying(!playing) }} aria-label={playing ? '일시정지' : '재생'}>{playing ? '❚❚' : '▶'}</button>
        <button type="button" className="pbtn" disabled={busy} onClick={onStop}>그만 돌리기</button>
        <b className="mono">D1 {hm(6 * 60 + Math.floor(t / 60))}</b>
      </div>
      <div className="play-progress" role="progressbar" aria-label="진행" aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(pct)}><span style={{ width: `${pct}%` }} /></div>
    </>
  )
}

function DeployDialog({ row, result, outdated, current, onClose, onDone }) {
  const [busy, setBusy] = useState(false)
  const [fail, setFail] = useState(null)
  const k = row.kpi
  async function deploy() {
    setBusy(true)
    setFail(null)
    try {
      // 순서 대신 전략·규칙 버전·파라미터·필수 주문을 확정한다. Unreal이 이 전략으로 투입한다.
      onDone(await api(`/production-plans/${PLAN_DATE}/deployments`, { method: 'POST', body: { calcId: result.calcId, ...row.strategy } }))
    } catch (e) {
      setFail(e)
      setBusy(false)
    }
  }
  const same = current?.calcId === result.calcId && current?.strategyId === row.key
  return (
    <Dialog title={`${row.label}${eul(row.label)} 운영에 배포할까요?`} onClose={onClose} footer={
      <>
        <button type="button" className="btn" onClick={onClose}>취소</button>
        <button type="button" className="btn primary" onClick={deploy} disabled={busy || outdated}>{busy ? '배포 중…' : '배포하고 대시보드로'}</button>
      </>
    }>
      <dl className="kv2">
        <dt>선택안</dt><dd><b>{row.label} · 규칙 {ruleVersionText(row.key, row.strategy.ruleSetVersion)}</b></dd>
        <dt>작업 대상</dt><dd>{k.vehicles}대 ({shortDate(PLAN_DATE)} 생산분)</dd>
        <dt>22:00 넘김 예상</dt><dd>{k.overLimitCount ? <b className="bad-text">{k.overLimitCount}대</b> : <b className="good-text">없음</b>}</dd>
        <dt>연장 필요</dt><dd>{k.overtimeSec > 0 ? minText(k.overtimeSec) : '없음 (22:00 안에 끝나요)'}</dd>
        <dt>기준정보</dt><dd>v{result.basis.masterVersion}</dd>
      </dl>
      {current && !same && <div className="notice">지금 배포된 "{strategyLabel(current.strategyId)}"을 이 안으로 바꿔요. 운영 시작(06:00) 전까지만 바꿀 수 있어요.</div>}
      {same && <div className="notice">이 안은 이미 배포돼 있어요. 다시 배포하면 작업 대상을 새로 확정해요.</div>}
      {k.overLimitCount > 0 && <div className="notice error">22:00을 넘는 차량이 {k.overLimitCount}대예요 (잔업 {minText(k.overtimeSec)}). 그래도 배포할 수 있어요.</div>}
      {outdated && <div className="notice error">계산 뒤에 생산계획이나 기준정보가 바뀌었어요. 다시 계산해 주세요.</div>}
      <p className="muted small">배포하면 이 전략으로 Unreal 공장에서 06:00부터 운영을 시작해요. 투입 순서는 Unreal이 정해요.</p>
      {fail && <div className="notice error">{fail.code === 'OUTDATED' ? '계산 뒤에 계획이나 기준정보가 바뀌었어요. 다시 계산한 뒤 배포하세요.' : fail.code === 'INVALID_STATE' ? `${fail.message}. 운영 중이면 중지한 뒤, 아니면 다시 계산한 뒤 배포하세요.` : `배포 실패: ${fail.message}`}</div>}
    </Dialog>
  )
}
