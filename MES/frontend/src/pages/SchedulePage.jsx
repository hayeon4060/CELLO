import { useEffect, useRef, useState, useSyncExternalStore } from 'react'
import { api, PLAN_DATE } from '../api/client.js'
import { bestRow, DEFAULT_RULE_VERSION, limitsOf, strategyLabel, toRow } from '../api/strategy.js'
import CameraBar from '../components/CameraBar.jsx'
import GoalCompare from '../components/GoalCompare.jsx'
import { RuleWarning } from '../components/KpiCompare.jsx'
import RequiredDialog from '../components/RequiredDialog.jsx'
import RulesForm from '../components/RulesForm.jsx'
import StreamView from '../components/StreamView.jsx'
import SwitchLoading from '../components/SwitchLoading.jsx'
import TodayPlanDialog from '../components/TodayPlanDialog.jsx'
import { Dialog, Loading } from '../components/ui.jsx'
import { GOAL_SHORT, hm, minText, shortDate, toMin } from '../format.js'
import { clickPlan, shouldShowSchedulePreview } from '../schedulePreview.js'
import { useApi } from '../useApi.js'
import { GOALS, readRules } from '../savedRules.js'
import { DEFAULT_SPEED, SIM_SPEEDS, followSpeed, isFastChosen, isFastOn, lastSpeed, nextSpeed, onSpeed, pickFast, pickStreamSpeed, sendStreamCommand, startFast, startSpeed } from '../stream.js'
import { useTopic } from '../useLive.js'
import { isWaiting } from '../switchLoading.js'
import { useSwitchLoading } from '../useSwitchLoading.js'
import { useFull } from '../useFull.js'
import { startRun, stopRun, useUnrealRuns } from '../useUnrealRuns.js'

// 안 이름 아래에 작게 보일 그 안의 목적 숫자. 생산성 최대의 완료 시각은 표에 칸이 있어서 뺀다
const AIM = { SLACK: (k) => `여유 ${minText(k.minSlackSec)}`, SETUP: (k) => `전환 ${k.setupCount}회`, BALANCE: (k) => `편차 ${k.cellUtilSpreadPct}%p` }
// 받침 있으면 "을", 없으면 "를"
const eul = (word) => { const c = word.charCodeAt(word.length - 1); return c >= 0xac00 && c <= 0xd7a3 && (c - 0xac00) % 28 ? '을' : '를' }

// 받침이 없거나 ㄹ이면 "로", 아니면 "으로"
const ro = (word) => { const c = (word.charCodeAt(word.length - 1) - 0xac00) % 28; return c === 0 || c === 8 ? '로' : '으로' }

export default function SchedulePage() {
  const latest = useApi(`/calculations/latest?planDate=${PLAN_DATE}`)
  const plan = useApi(`/production-plans/${PLAN_DATE}`)
  const stored = useApi('/schedule-rules') // DB에 기억한 조건. 없으면 404
  const [changedSaved, setSaved] = useState() // 이 화면에서 저장하거나 지운 뒤의 값(지웠으면 null)
  const saved = changedSaved === undefined ? readRules(stored.data) : changedSaved
  const [saveError, setSaveError] = useState(null)
  const [calc, setCalc] = useState(null)
  const [busy, setBusy] = useState(false)
  const [calcError, setCalcError] = useState(null)
  const [selectedKey, setSelectedKey] = useState(null)
  const [folded, setFolded] = useState(false)
  const [tab, setTab] = useState('video') // 오른쪽: video(Unreal 영상) 또는 compare(계산·실제 비교)
  const [dialog, setDialog] = useState(null)
  const viewRef = useRef(null)
  const [full, toggleFull] = useFull(viewRef)
  const deployments = useApi(`/deployments?planDate=${PLAN_DATE}`)
  const settings = useApi('/master/operation')
  const operation = useApi('/operations/current')
  useTopic('/topic/operations/current', operation.reload)
  const operating = Boolean(operation.data?.operation) // 운영이 도는 동안에는 미리보기를 돌릴 수 없다
  const [plansChanged, setPlansChanged] = useState(false)
  const { runs, all, running, local, reload: reloadRuns } = useUnrealRuns(true)
  const liveSpeed = running?.speed
  useEffect(() => followSpeed(liveSpeed), [liveSpeed, all]) // 목록을 다시 받을 때마다 본다. 방금 고른 배속이 안 먹었으면 몇 초 뒤 실제 값으로 돌아온다
  const knownSpeed = useSyncExternalStore(onSpeed, lastSpeed)
  const fastChosen = useSyncExternalStore(onSpeed, isFastChosen)
  const fastOn = useSyncExternalStore(onSpeed, isFastOn)
  const fast = fastChosen || fastOn
  const [speedNote, setSpeedNote] = useState('')
  const { loading, send: sendLoading, video, reconnect } = useSwitchLoading(all, local)
  const pickSpeed = (x) => {
    const sent = x === 'fast' ? pickFast(true) : (!fast || pickFast(false)) && pickStreamSpeed(x)
    setSpeedNote(sent ? '' : '영상 연결 필요')
  }
  const [launching, setLaunching] = useState(false)
  // 도는 중에는 Unreal의 실제 배속, 아니면 다음 안을 시작할 배속
  const speed = (running || launching || loading ? knownSpeed : nextSpeed()) || DEFAULT_SPEED
  const [runError, setRunError] = useState(null)
  // ERP가 계획을 다시 보내면(§12) 지금 결과가 오래됐다고 알린다
  useTopic(`/topic/production-plans/${PLAN_DATE}`, (m) => { plan.reload(); if (m?.outdated) setPlansChanged(true) })
  const reloadDeployments = deployments.reload
  useTopic('/topic/alerts', () => reloadDeployments()) // 자동 배포는 알림으로 온다
  const deployed = deployments.data?.at(-1)

  // 아직 계산한 적이 없으면 latest가 404 → 빈 표로 시작
  const none = latest.error?.status === 404
  const result = calc ?? latest.data
  const limits = result ? limitsOf(result.rows[0]) : saved?.limits ?? {} // 지금 표를 만든 목표값. 없는 키는 목표 없음
  const rows = (result?.rows ?? []).map((r) => ({ ...toRow(r), isDefault: r.strategyId === settings.data?.defaultObjective }))
  const silent = Boolean(local?.silent)
  const starting = launching || isWaiting(loading)
  const switching = launching || (isWaiting(loading) && running?.runId !== loading.runId) // 목록에는 아직 이전 실행이 남아 있다
  // 표에서 파랗게 보이는 안. Unreal 화면에서는 지금 도는 안과 늘 같고, 아무것도 안 돌고 안 골랐으면 없다
  const onKey = tab === 'video' && running && !silent && !starting ? running.deployment.strategyId : selectedKey
  const picked = rows.find((r) => r.key === onKey)
  const required = result?.rows[0]?.requiredOrderIds ?? [] // 꼭 지킬 주문
  const best = required.length || rows.some((r) => r.goal) ? bestRow(rows) : null
  const row = picked ?? best ?? rows.find((r) => r.isDefault) ?? rows[0]
  // 지금 표를 만든 조건. 아직 결과가 없으면 기억한 조건이나 기본값
  const rules = result
    ? { objectives: GOALS.map((g) => g.key).filter((k) => rows.some((r) => r.key === k)), limits, ruleVersion: result.rows[0]?.ruleSetVersion ?? DEFAULT_RULE_VERSION }
    : { objectives: saved?.objectives ?? GOALS.map((g) => g.key), limits, ruleVersion: saved?.ruleVersion ?? DEFAULT_RULE_VERSION }
  const outdated = result?.outdated || plansChanged
  const allLate = rows.length > 0 && rows.every((r) => r.status === 'INVALID' || r.kpi.lateCount > 0)

  async function calculate(next, orders = required) {
    setBusy(true)
    setCalcError(null)
    try {
      const limitsChanged = GOALS.some((g) => next.limits[g.limit] !== rules.limits[g.limit])
      if (!result || outdated || limitsChanged || String(next.objectives) !== String(rules.objectives) || next.ruleVersion !== rules.ruleVersion || orders !== required) {
        // 파라미터는 비워 보내면 계산기 기본값(docs/11 §3). 계획이 바뀌어 없어진 주문은 뺀다
        const requiredOrderIds = orders.filter((id) => !plan.data || plan.data.items.some((l) => l.lineId === id))
        const made = await api(`/production-plans/${PLAN_DATE}/calculations`, { method: 'POST', body: { strategies: ['FIFO', ...next.objectives].map((strategyId) => ({ strategyId, ruleSetVersion: next.ruleVersion, params: {} })), requiredOrderIds, limits: next.limits } })
        setCalc(made)
        const madeRows = made.rows.map(toRow)
        if (requiredOrderIds.length || madeRows.some((r) => r.goal)) setSelectedKey(bestRow(madeRows)?.key ?? null)
        setPlansChanged(false)
      }
      setDialog((d) => (d === 'rules' || d === 'required' ? null : d))
    } catch (e) {
      setCalcError(e)
    } finally {
      setBusy(false)
    }
  }
  // "조건 적용": 기억하기를 켰으면 이 조건을 저장하고, 껐으면 지운다
  async function applyRules(next, remember) {
    setBusy(true)
    setSaveError(null)
    try {
      if (remember) await api('/schedule-rules', { method: 'PUT', body: next })
      else if (saved) await api('/schedule-rules', { method: 'DELETE' })
      setSaved(remember ? next : null)
    } catch (e) {
      setSaveError(e) // 저장이 안 돼도 계산은 한다
    }
    await calculate(next)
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
      if (!oldRunId) startSpeed(args[2]) // 도는 안을 바꿀 때는 Unreal이 배속을 잇는다. 여기서 보내면 다른 탭에서 방금 바꾼 배속을 덮어쓴다
    } catch (e) {
      sendLoading({ type: 'fail', text: e.code === 'BUSY' ? '운영 중 · 종료 후 가능' : e.message })
    }
  })

  if (stored.loading || (!result && !none)) return <Loading error={latest.error} onRetry={latest.reload} />
  const needCalc = busy || !result || outdated
  // 방금 끝난 실행. 다음 안을 돌리기 전까지 결과 비교로 이끈다
  const finished = !running && !starting && runs?.[0]?.status === 'COMPLETED' ? runs[0] : null
  const showPreview = shouldShowSchedulePreview({ running, launching, loading, silent })
  const start = (r, oldRunId) => {
    setSelectedKey(r.key)
    setTab('video')
    launch([result.calcId, r.strategy, speed], oldRunId)
  }
  // 다른 안이 돌고 있으면 멈춰도 되는지 먼저 묻는다
  const play = (r) => (running ? setDialog({ swap: r }) : start(r))
  // 안을 누르면 그 안을 Unreal로 돌린다. 결과 비교를 보던 중이면 고르기만 한다
  const pick = (r) => {
    const todo = clickPlan({ strategyId: r.key, status: r.status, onVideo: tab === 'video', running, starting, needCalc, silent, operating })
    if (todo === 'run') return play(r)
    if (todo === 'select') setSelectedKey(r.key)
  }
  const pickInRail = (r) => {
    pick(r)
    if (tab !== 'video' || starting) return
    if (needCalc) return setFolded(false) // 계산부터 해야 해서 카드를 펼쳐 보여 준다
    if (r.status === 'INVALID') setRunError({ message: '규칙 위반 · 실행 불가' })
  }
  // 이 계산 그대로 Unreal에서 끝까지 돌린 가장 최근 실행. 계산이 바뀌기 전에 돌린 것은 예상 완료가 달라서 빠진다
  const realRun = (r) => runs?.find((x) => x.status === 'COMPLETED' && x.deployment.strategyId === r.key && x.plan.vehicles === r.kpi.vehicles && x.planLastCompleteAt === r.kpi.lastCompleteAt && String(x.requiredOrderIds) === String(r.strategy.requiredOrderIds))
  const runButton = (r) => <RunButton row={r} running={silent || switching ? null : running} needCalc={needCalc} operating={operating} disabled={starting || operating || needCalc || r.status === 'INVALID'} onStart={() => play(r)} />

  return (
    <div className="page schedule">
      <div className={`sch-side ${folded ? 'folded' : ''}`}>
      {folded ? (
        <nav className="rail" aria-label="안 고르기">
          {busy && <span className="spin" role="status" aria-label="계산 중" title="계산 중" />}
          {rows.map((r) => (
            <button type="button" key={r.key} className={`rail-pick ${r === picked ? 'on' : ''}`} onClick={() => pickInRail(r)} title={`${tab === 'video' ? '클릭: 이 안으로 변경\n' : ''}${r.label} · 22시 이후 ${r.kpi.overLimitCount}대 · 완료 ${r.kpi.lastCompleteAt}`} aria-pressed={r === picked}>{GOAL_SHORT[r.key]}</button>
          ))}
        </nav>
      ) : (
        <section className="card left" aria-label="조건과 안 비교">
          <div className="sch-head">
            <button type="button" className="plan-open" onClick={() => setDialog('plan')} title="ERP가 보낸 오늘 계획 목록 보기">{shortDate(PLAN_DATE)} 계획 {plan.data && `${plan.data.total.vehicles}대`} ›</button>
            <span className="spacer" />
            {!deployed && <Deadline settings={settings.data} />}
            {result && <button type="button" className="btn small" onClick={() => { setCalcError(null); setDialog('rules') }}>조건</button>}
          </div>
          {!result && <RulesForm rules={rules} remembered={Boolean(saved)} busy={busy} error={calcError} onApply={applyRules} />}
          {result && outdated && <div className="calc-row"><span className="warn-text">계획·기준정보 변경됨</span><button type="button" className="btn primary" onClick={() => calculate(rules)} disabled={busy}>{busy ? <><span className="spin" aria-hidden="true" />계산 중</> : '다시 계산'}</button></div>}
          {saveError && <div className="notice error">조건 저장 실패: {saveError.message}</div>}
          {result && calcError && dialog !== 'rules' && dialog !== 'required' && <div className="notice error">계산 실패: {calcError.message}</div>}
          {result && <table className={`table cmp ${busy ? 'stale' : ''}`} aria-busy={busy}>
            <thead><tr><th aria-label="실행" /><th>안</th><th className="num" title="납기에 늦는 차">납기 지연</th><th className="num" title="22:00을 넘기는 차">22시 이후</th><th className="num">완료</th></tr></thead>
            <tbody>
              {rows.map((r) => {
                const bad = r.goal?.details.filter((d) => !d.met).length
                const aim = AIM[r.key]?.(r.kpi)
                // 안 이름 아래 글자 [글자, 빨강]
                const tags = (r.status === 'INVALID' ? [['규칙 위반', true]] : r.required || r.goal ? [
                  r === best && ['추천'],
                  r.required && [`필수 ${r.required.items.length - r.required.lateCount}/${r.required.items.length}`, r.required.lateCount > 0],
                  r.goal && [`목표 ${r.goal.details.length - bad}/${r.goal.details.length}`, bad > 0],
                ] : [aim && [aim]]).concat([deployed?.strategyId === r.key && ['배포됨']]).filter(Boolean)
                return (
                  <tr key={r.key} className={`${r === picked ? 'selected' : ''} ${r.status === 'INVALID' ? 'failed' : ''}`} onClick={() => pick(r)} tabIndex={0} onKeyDown={(e) => e.key === 'Enter' && pick(r)} aria-selected={r === picked} title={r.status === 'INVALID' ? `계산 규칙 위반: ${r.violations.join(', ')}` : undefined}>
                    <td>{runButton(r)}</td>
                    <td><b>{r.label}</b>{tags.length > 0 && <span className="tag">{tags.map(([text, red]) => <span key={text} className={red ? 'bad-text' : ''}>{text}</span>)}</span>}</td>
                    <td className={`num ${r.kpi.lateCount ? 'bad-text' : ''}`}>{r.kpi.lateCount}대</td>
                    <td className={`num ${r.kpi.overLimitCount ? 'bad-text' : ''}`}>{r.kpi.overLimitCount}대</td>
                    <td className={`num ${r.goal?.details.some((d) => d.key === 'latestCompleteAt' && !d.met) ? 'bad-text' : ''}`}>{r.kpi.lastCompleteAt}</td>
                  </tr>
                )
              })}
            </tbody>
          </table>}
          {result && !outdated && (required.length > 0 || allLate) && <div className="calc-row"><span className={required.length ? '' : 'warn-text'}>{required.length ? `꼭 지킬 주문 ${required.length}건` : '납기 모두 지키는 안 없음'}</span><button type="button" className="btn small" disabled={busy} onClick={() => { setCalcError(null); setDialog('required') }}>{required.length ? '바꾸기' : '꼭 지킬 주문 고르기'}</button></div>}
          {result && row?.goal && <GoalResult row={row} />}
          <span className="spacer" />
          <button type="button" className={`btn deploy ${needCalc ? '' : 'primary'}`} disabled={busy || !picked || picked.status === 'INVALID'} onClick={() => setDialog('deploy')} title={picked ? '운영에 배포' : '안 선택 필요'}>배포</button>
        </section>
      )}
      <button type="button" className="fold-handle" onClick={() => setFolded(!folded)} aria-expanded={!folded} aria-label={folded ? '왼쪽 카드 펼치기' : '왼쪽 카드 접기'} title={folded ? '펼치기' : '접기'}>{folded ? '›' : '‹'}</button>
      </div>

      <div className="right">
        {runError && <div className="notice error">Unreal 실행 실패: {runError.code === 'BUSY' ? '운영 중 · 종료 후 가능' : runError.message}</div>}
        {!runError && local?.error && <div className="notice error">{local.error} · ▶로 재시작</div>}
        <div className="view-tabs" role="tablist" aria-label="오른쪽 화면">
          <button type="button" role="tab" aria-selected={tab === 'video'} onClick={() => setTab('video')}>Unreal</button>
          <button type="button" role="tab" aria-selected={tab === 'compare'} onClick={() => setTab('compare')}>결과 비교{finished && tab === 'video' && <i title="완료된 실행 있음" />}</button>
        </div>
        {/* 비교 탭은 영상 위에 덮는다. 영상을 떼면 다시 연결하느라 기다려야 한다 */}
        <div className={`view ${full ? 'full' : ''}`} ref={viewRef}>
        {tab === 'compare' && <div className="view-compare page stats">{runs ? <GoalCompare runs={runs} running={running} calc={result} first={finished && !selectedKey ? finished.deployment.strategyId : row?.key} /> : <Loading />}</div>}
        {/* 배포는 실행이 아니다. ▶로 미리보기를 만든 뒤에만 Unreal 영상에 붙는다. */}
        {showPreview ? <StreamView key={`${local?.up ? 'on' : 'off'}-${video.key}`} onFrame={video.onFrame}>
          <SwitchLoading loading={loading} onRetry={() => launch(loading.args, loading.runId)} onReconnect={reconnect} onClose={() => sendLoading({ type: 'close' })} />
          {running && !switching ? <Preview key={running.runId} run={running} local={local} busy={launching} onStop={() => { sendLoading({ type: 'close' }); runUnreal(() => stopRun(running.runId)) }} /> : (
            (finished || unrealText(local, switching)) && <div className="overlay top-left pace">{finished && <span className="muted">{finished.runId}</span>}<b>{finished ? `${finished.deployment.label} · ${finished.completed}대 완료 · ${finished.actualLastCompleteAt}` : unrealText(local, switching)}</b>{finished && !full && <button type="button" className="link" onClick={() => setTab('compare')}>결과 비교 ›</button>}</div>
          )}
          <CameraBar full={full} onFull={toggleFull}>
            <div className="ctl" role="group" aria-label="배속">
              <span className="muted">배속</span>
              {SIM_SPEEDS.map((s) => <button type="button" key={s} className={!fast && speed === s ? 'on' : ''} onClick={() => pickSpeed(s)} aria-pressed={!fast && speed === s} aria-label={`${s}배속`}>{s}<i>×</i></button>)}
              <button type="button" className={fast ? 'on' : ''} onClick={() => pickSpeed('fast')} aria-pressed={fast} title="빨리 감기 · 화면은 띄엄띄엄">최대</button>
              {speedNote && <em role="status">{speedNote}</em>}
            </div>
          </CameraBar>
        </StreamView> : tab === 'video' && <SchedulePreviewEmpty operating={operating} silent={silent} left={running} finished={finished} onCompare={() => setTab('compare')} />}
        </div>
      </div>

      {dialog === 'rules' && <Dialog title="계산 조건" onClose={() => !busy && setDialog(null)}><RulesForm rules={rules} remembered={Boolean(saved)} busy={busy} error={calcError} onApply={applyRules} onCancel={() => setDialog(null)} /></Dialog>}
      {dialog === 'required' && <RequiredDialog plan={plan} row={row} required={required} busy={busy} error={calcError} onApply={(ids) => calculate(rules, ids)} onClose={() => setDialog(null)} />}
      {dialog === 'plan' && <TodayPlanDialog plan={plan} onClose={() => setDialog(null)} />}
      {dialog?.swap && <Dialog title={`${dialog.swap.label}${ro(dialog.swap.label)} 바꿔 돌릴까요?`} onClose={() => setDialog(null)} footer={
        <>
          <button type="button" className="btn" onClick={() => setDialog(null)}>계속 돌리기</button>
          <button type="button" className="btn primary" onClick={() => { start(dialog.swap, running?.runId); setDialog(null) }}>멈추고 바꾸기</button>
        </>
      }>
        <p>{running ? `"${running.deployment.label}" ${running.completed}/${running.plan.vehicles}대에서 중단 · 이어서 실행 불가` : '이전 실행 완료됨'}</p>
      </Dialog>}
      {dialog === 'deploy' && <DeployDialog row={row} real={realRun(row)} result={result} outdated={outdated} current={deployed} onClose={() => setDialog(null)} onDone={async () => {
        // 배포는 미리보기 실행과 별개다. 배포 전에 돌리던 Unreal이 스케줄 화면에 남지 않게 닫는다.
        if (running) await stopRun(running.runId).catch(() => {})
        sendLoading({ type: 'close' })
        deployments.reload()
        setDialog(null)
        location.hash = 'dashboard'
      }} />}
    </div>
  )
}

// 안 하나가 목표마다 맞췄는지. 완료 시각은 위 표와 같은 값으로 보인다
function GoalResult({ row }) {
  const one = (v) => Math.round(v * 10) / 10
  return (
    <table className="table goal-result" aria-label="목표 결과">
      <thead><tr><th>{row.label}</th><th className="num">목표</th><th className="num">결과</th><th className="num">차이</th></tr></thead>
      <tbody>
        {row.goal.details.map((d) => {
          const g = GOALS.find((x) => x.limit === d.key)
          const time = d.key === 'latestCompleteAt'
          return (
            <tr key={d.key}>
              <td>{g.text}</td>
              <td className="num">{g.sign} {d.target}{g.unit}</td>
              <td className="num">{d.actual == null ? '-' : time ? row.kpi.lastCompleteAt : `${one(d.actual)}${g.unit}`}</td>
              <td className={`num ${d.met ? '' : 'bad-text'}`}>{d.met ? '달성' : d.gap == null ? '미달' : `${one(d.gap)}${time ? '분' : g.unit}`}</td>
            </tr>
          )
        })}
      </tbody>
    </table>
  )
}

// 아무것도 안 돌 때. left = 도는 중에 Unreal 연결이 끊긴 실행
function SchedulePreviewEmpty({ operating, silent, left, finished, onCompare }) {
  return (
    <section className="schedule-preview-empty">
      <h2>{operating ? '운영 중' : silent ? 'Unreal 연결 안 됨' : finished ? `${finished.deployment.label} 완료` : '대기 중'}</h2>
      {!operating && silent && left && <p>{left.deployment.label} · {left.completed}/{left.plan.vehicles}대에서 끊김</p>}
      {!operating && !silent && <p>안을 누르면 시작</p>}
      {operating && <a className="btn primary" href="#dashboard">대시보드</a>}
      {!operating && finished && <button type="button" className="btn primary" onClick={onCompare}>결과 비교</button>}
    </section>
  )
}

// 05:50 선택 마감까지 남은 시간. 배포한 뒤에는 안 비교 표의 그 줄에 "배포됨"이 붙는다
function Deadline({ settings }) {
  if (!settings) return null
  // shortcut: 브라우저 시계로 남은 시간을 센다. 서버 시각이 필요하면 summary에 now를 받는다
  const left = toMin(settings.selectDeadline) - (new Date().getHours() * 60 + new Date().getMinutes())
  const label = GOALS.find((g) => g.key === settings.defaultObjective)?.label ?? settings.defaultObjective
  return <span className="small late-text" title={`미선택 시 ${label} 자동 배포 · 납기 지연 있으면 승인 필요`}>{settings.selectDeadline} 마감 · {left > 0 ? `${Math.floor(left / 60)}:${String(left % 60).padStart(2, '0')} 남음` : '지남'}</span>
}

function RunButton({ row, running, needCalc, operating, disabled, onStart }) {
  if (running?.deployment.strategyId === row.key) return running.status === 'READY'
    ? <span className="run-live wait" role="img" aria-label="Unreal 대기 중" title="Unreal 대기 중"><span className="spin" /></span>
    : <span className={`run-live ${running.status === 'PAUSED' ? 'paused' : ''}`} role="img" aria-label={running.status === 'PAUSED' ? '일시정지' : 'Unreal 실행 중'} title={running.status === 'PAUSED' ? '일시정지' : 'Unreal 실행 중'}><i /><i /><i /></span>
  const label = `${row.label} Unreal로 돌리기`
  return <button type="button" className={"run-btn"} disabled={disabled} onClick={(e) => { e.stopPropagation(); onStart() }} onKeyDown={(e) => e.stopPropagation()} aria-label={label} title={operating ? '운영 중' : needCalc ? '계산 필요' : running ? '이 안으로 변경' : label}>▶</button>
}

const SLOW_OPEN_SEC = 40

const openingText = (sec) => `Unreal 켜는 중 · ${sec ?? 0}초${sec > SLOW_OPEN_SEC ? ' · 평소보다 늦음 · PC 부하 확인' : ''}`
function unrealText(local, launching) {
  if (launching) return 'Unreal에 보내는 중…'
  if (local?.silent) return null // 왼쪽 메뉴와 영상 아래에 이미 "연결 안 됨"이 있다
  if (local?.other) return '▶로 실행'
  if (local?.alive && !local.up) return openingText(local.openingSec)
  if (local?.alive && !local.ready) return '다음 안 준비 중…'
  if (local && !local.alive) return '▶로 실행'
  return '▶로 실행'
}

// 지금 Unreal이 돌리는 안. 시각과 예상 완료는 백엔드가 실적을 받을 때마다 보낸다.
function Preview({ run, local, busy, onStop }) {
  const [live, setLive] = useState(null)
  useTopic(`/topic/previews/${run.runId}`, (m) => setLive(m.live))
  // Unreal이 이 실행을 시작한 뒤에 켠다. 안을 바꾸는 중에 미리 보내면 이전 실행과 함께 꺼진다
  const started = Boolean(live) || run.status === 'RUNNING'
  useEffect(() => { if (started) startFast() }, [started])
  const paused = run.status === 'PAUSED'
  const [playing, setPlaying] = useState(!paused)
  const [seen, setSeen] = useState(paused)
  if (seen !== paused) { // 새로고침했거나 다른 창에서 멈췄어도 서버가 아는 상태를 따른다
    setSeen(paused)
    setPlaying(!paused)
  }
  const [note, setNote] = useState('')
  const toggle = () => {
    const sent = sendStreamCommand(playing ? 'sim.pause' : 'sim.resume')
    setNote(sent ? '' : '영상 연결 필요')
    if (sent) setPlaying(!playing)
  }
  const t = live?.t ?? 0
  const span = (toMin(run.planLastCompleteAt) - 6 * 60) * 60
  const pct = Math.min(1, t / span) * 100
  return (
    <>
      <div className="overlay top-left pace">
        <span className="muted">{run.runId}</span>
        <b>{run.deployment.label} · {run.completed}/{run.plan.vehicles}대{live?.inProgress > 0 && ` · 공정 중 ${live.inProgress}대`}</b>
        <span className="muted" title={!live && local?.other ? '안 움직이면 끝내기 후 Unreal 재시작' : undefined}>{live ? <>완료 예상 {live.estLastCompleteAt} → <b className={toMin(live.projectedLastCompleteAt) > toMin(live.estLastCompleteAt) ? 'late-text' : ''}>{live.projectedLastCompleteAt}</b></> : local?.other ? 'Unreal 대기 중…' : local?.up ? '곧 시작' : openingText(local?.openingSec)}</span>
      </div>
      <div className="overlay top-right player">
        <span className="muted" title="06:00 시작">공장 시각 <b className="mono">{hm(6 * 60 + Math.floor(t / 60))}</b></span>
        <div>
          <button type="button" className="pbtn" title={playing ? '이어서 실행 가능' : '이어서 실행'} onClick={toggle}>{playing ? '❚❚ 일시정지' : '▶ 이어서'}</button>
          <button type="button" className="pbtn" title="종료 · 이어서 실행 불가" disabled={busy} onClick={onStop}>끝내기</button>
        </div>
        {note && <span className="small warn-text" role="status">{note}</span>}
      </div>
      <div className="play-progress" role="progressbar" aria-label="진행" aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(pct)}><span style={{ width: `${pct}%` }} /></div>
    </>
  )
}

// real = 이 안을 Unreal로 끝까지 돌린 실행. 없으면 계산값만 보여 준다
function DeployDialog({ row, real, result, outdated, current, onClose, onDone }) {
  const [busy, setBusy] = useState(false)
  const [fail, setFail] = useState(null)
  const [approved, setApproved] = useState(false)
  const k = row.kpi
  const needApproval = k.lateCount > 0 // 서버도 승인 없이는 거절한다
  const isRequired = (l) => row.strategy.requiredOrderIds.includes(l.lineId)
  const lateRequired = row.late.filter(isRequired).length
  async function deploy() {
    setBusy(true)
    setFail(null)
    try {
      // 순서 대신 전략·규칙 버전·파라미터·필수 주문을 확정한다. Unreal이 이 전략으로 투입한다.
      await onDone(await api(`/production-plans/${PLAN_DATE}/deployments`, { method: 'POST', body: { calcId: result.calcId, ...row.strategy, approved } }))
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
        <button type="button" className="btn primary" onClick={deploy} disabled={busy || outdated || (needApproval && !approved)}>{busy ? '배포 중…' : needApproval ? '승인하고 배포' : '배포하고 대시보드로'}</button>
      </>
    }>
      {needApproval && (
        <div className="notice error">
          <b>납기에 늦는 차 {k.lateCount}대{row.late.length > 0 && ` · 최대 ${minText(Math.max(...row.late.map((l) => l.maxLateSec)))}`}</b>
          {lateRequired > 0 && <div>꼭 지킬 주문 {lateRequired}건 포함</div>}
          <details><summary>늦는 주문 {row.late.length}건 보기</summary><ul className="late-list">{row.late.map((l) => <li key={l.lineId}>{l.lineId} · {l.vehicles}대 · 최대 {minText(l.maxLateSec)}{isRequired(l) && ' · 꼭 지킬 주문'}</li>)}</ul></details>
          <label><input type="checkbox" checked={approved} disabled={busy} onChange={() => setApproved(!approved)} /> 확인 및 승인</label>
        </div>
      )}
      <table className="table roomy">
        <thead><tr><th>결과</th><th className="num">계산</th><th className="num">Unreal 실제</th></tr></thead>
        <tbody>
          <tr><td>마지막 완료</td><td className="num">{k.lastCompleteAt}</td><td className="num strong">{real?.actualLastCompleteAt ?? '-'}</td></tr>
          <tr><td>22시 이후</td><td className="num">{k.overLimitCount}대</td><td className={`num strong ${real?.overLimitCount ? 'bad-text' : ''}`}>{real ? `${real.overLimitCount}대` : '-'}</td></tr>
          <tr><td>납기 지연</td><td className="num">{k.lateCount}대</td><td className="num strong">{real?.kpi?.executed ? `${real.kpi.executed.lateCount}대` : '-'}</td></tr>
        </tbody>
      </table>
      {!real && <p className="muted small">Unreal 완료 기록 없음</p>}
      {real && <RuleWarning run={real} />}
      {current && <p className="muted small">{same ? '이미 배포됨' : `"${strategyLabel(current.strategyId)}" 대신 적용`}</p>}
      {outdated && <div className="notice error">계획·기준정보 변경됨 · 다시 계산 필요</div>}
      {fail && <div className="notice error">{fail.code === 'OUTDATED' ? '계획·기준정보 변경됨 · 다시 계산 필요' : `배포 실패: ${fail.message}`}</div>}
    </Dialog>
  )
}
