import { useEffect, useState } from 'react'
import { api, PLAN_DATE } from '../api/client.js'
import { DEFAULT_RULE_VERSION, RULE_VERSIONS, failedLimits, ruleVersionText, strategyLabel, toRow } from '../api/strategy.js'
import StreamView from '../components/StreamView.jsx'
import WorkOrdersDialog from '../components/WorkOrdersDialog.jsx'
import { Dialog, Loading } from '../components/ui.jsx'
import { CELL_TINT, OBJ, minText, shortDate, toMin } from '../format.js'
import { useApi } from '../useApi.js'
import { SIM_SPEEDS, sendStreamCommand } from '../stream.js'
import { useTopic } from '../useLive.js'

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
              <thead><tr><th>안</th><th className="num">넘김</th><th className="num">완료</th><th className="num">여유</th><th className="num">전환</th><th className="num">편차</th></tr></thead>
              <tbody>
                {rows.map((r) => {
                  const fail = (k) => (r.failed?.includes(k) ? 'bad-text' : '')
                  const bold = (k) => (BOLD[r.key] === k ? 'strong' : '')
                  return (
                    <tr key={r.key} className={`${r === row ? 'selected' : ''} ${r.status !== 'OK' ? 'failed' : ''}`} style={{ boxShadow: `inset 3px 0 0 ${OBJ[r.key].color}` }} onClick={() => setSelectedKey(r.key)} tabIndex={0} onKeyDown={(e) => e.key === 'Enter' && setSelectedKey(r.key)} aria-selected={r === row} title={r.status === 'INVALID' ? `계산 규칙 위반: ${r.violations.join(', ')}` : r.status === 'LIMIT_FAILED' ? '한도를 못 맞춘 안 (참고용)' : r.label}>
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
        {row ? <Preview key={`${result.calcId}-${row.key}`} calcId={result.calcId} row={row} /> : <StreamView />}
        <div className="sch-actions">
          <button type="button" className="btn" onClick={() => setDialog('orders')}>작업 대상 보기</button>
          <span className="spacer" />
          {row?.kpi.overLimitCount > 0 && <span className="bad-text strong">22:00 넘김 {row.kpi.overLimitCount}대</span>}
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

function Preview({ calcId, row }) {
  const [live, setLive] = useState(null)
  const [previewId, setPreviewId] = useState(null)
  useTopic(previewId && `/topic/previews/${previewId}`, (m) => setLive((l) => ({ ...l, ...(m.live ?? m) })))
  const [error, setError] = useState(null)
  const [playing, setPlaying] = useState(true)
  const [speed, setSpeed] = useState(10)
  const [t, setT] = useState(0)

  useEffect(() => {
    let alive = true
    api('/previews', { method: 'POST', body: { calcId, ...row.strategy } }).then((r) => { if (alive) { setLive(r.live); setPreviewId(r.previewId) } }, (e) => alive && setError(e))
    return () => { alive = false }
  }, [calcId, row.strategy])

  // shortcut: 시뮬 시각을 화면에서 흘린다. 백엔드 STOMP(/topic/previews/{id})가 열리면 그 값을 받는다.
  useEffect(() => {
    if (!playing || !live) return undefined
    const id = setInterval(() => setT((s) => Math.min(s + speed, 16 * 3600)), 1000)
    return () => clearInterval(id)
  }, [playing, speed, live])

  const clock = hm(6 * 60 + Math.floor(t / 60))
  const span = live ? (toMin(live.estLastCompleteAt) - 6 * 60) * 60 : 1
  return (
    <StreamView>
      {error && (
        <div className="overlay top-left pace">
          <b>{row.label}</b>
          <span className="small late-text">{error.code === 'BUSY' ? '지금 운영 중이라 미리보기를 못 해요. 운영 화면은 대시보드에서 보세요' : `재생 요청 실패: ${error.message}`}</span>
        </div>
      )}
      {live && (
        <div className="overlay top-left pace">
          <b>{row.label}</b>
          <span className="small muted">예상 {live.estLastCompleteAt} · 실제 페이스 <b className={toMin(live.projectedLastCompleteAt) > toMin(live.estLastCompleteAt) ? 'late-text' : ''}>{live.projectedLastCompleteAt}</b> · AGV 대기 {minText(live.agvWaitSec)}</span>
        </div>
      )}
      <div className="overlay top-right player">
        <button type="button" className="pbtn" onClick={() => { sendStreamCommand(playing ? 'sim.pause' : 'sim.resume'); setPlaying(!playing) }} aria-label={playing ? '일시정지' : '재생'}>{playing ? '❚❚' : '▶'}</button>
        {SIM_SPEEDS.map((s) => <button type="button" key={s} className={`pbtn ${speed === s ? 'on' : ''}`} onClick={() => { if (sendStreamCommand('sim.speed', { x: s })) setSpeed(s) }} aria-pressed={speed === s}>{s}×</button>)}
        <b className="mono">D1 {clock}</b>
      </div>
      <div className="play-progress" role="progressbar" aria-label="재생 위치" aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(Math.min(1, t / span) * 100)}><span style={{ width: `${Math.min(1, t / span) * 100}%` }} /></div>
    </StreamView>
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
