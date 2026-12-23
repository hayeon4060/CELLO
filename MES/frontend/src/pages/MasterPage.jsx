import { useState } from 'react'
import { api } from '../api/client.js'
import TopbarSlot from '../components/TopbarSlot.jsx'
import { Dialog, Loading } from '../components/ui.jsx'
import { describeChanges, min, OBJECTIVE, TYPE_NAME, TYPES } from '../masterDiff.js'
import { useApi } from '../useApi.js'

const OPTIONS = [['ADAS', 'ADAS 패키지', '레이더·카메라 추가, 검차에서 캘리브레이션'], ['SUNROOF', '파노라마 선루프', '트림 셀에서 장착'], ['SEAT', '프리미엄 시트', '전동·통풍 시트']]
const SECTIONS = { stdTimes: ['std-times', '표준 작업시간·옵션 가산'], cellTypes: ['cell-types', '셀 셋업'], operation: ['operation', 'AGV·운영·아침 선택'] }

// 숫자 칸: 0 이상 정수만 받는다(빈칸·음수는 저장 못 하게 표시)
const valid = (v) => Number.isInteger(v) && v >= 0

export default function MasterPage() {
  const models = useApi('/master/models')
  const std = useApi('/master/std-times')
  const cells = useApi('/master/cell-types')
  const ops = useApi('/master/operation')
  const version = useApi('/master/version')
  const [draft, setDraft] = useState(null)
  const [confirm, setConfirm] = useState(null)
  const [adding, setAdding] = useState(false)
  const [message, setMessage] = useState('')

  const all = [models, std, cells, ops, version]
  const failed = all.find((r) => r.error)
  if (all.some((r) => !r.data)) return <Loading error={failed?.error} onRetry={() => all.forEach((r) => r.reload())} />

  const saved = { stdTimes: std.data, cellTypes: cells.data, operation: ops.data }
  const cur = draft ?? saved
  const editing = draft !== null
  const baseOf = (m, t) => cur.stdTimes.base.find((b) => b.model === m && b.cellType === t)?.sec ?? 0
  const addOf = (o, t) => cur.stdTimes.optionAdd.find((a) => a.option === o && a.cellType === t && a.model == null)?.sec ?? 0
  const changedKeys = Object.keys(SECTIONS).filter((k) => JSON.stringify(cur[k]) !== JSON.stringify(saved[k]))

  const setBase = (m, t, v) => setDraft({ ...cur, stdTimes: { ...cur.stdTimes, base: cur.stdTimes.base.map((b) => (b.model === m && b.cellType === t ? { ...b, sec: v * 60 } : b)) } })
  const setAdd = (o, t, v) => {
    const rest = cur.stdTimes.optionAdd.filter((a) => !(a.option === o && a.cellType === t && a.model == null))
    setDraft({ ...cur, stdTimes: { ...cur.stdTimes, optionAdd: v ? [...rest, { option: o, cellType: t, model: null, sec: v * 60 }] : rest } })
  }
  const setSetup = (t, field, v) => setDraft({ ...cur, cellTypes: cur.cellTypes.map((c) => (c.cellType === t ? { ...c, setup: { ...c.setup, [field]: v * 60, ...(t === 'FX' && { samePowertrainSec: v * 60, diffPowertrainSec: v * 60 }) } } : c)) })
  const setOp = (patch) => setDraft({ ...cur, operation: { ...cur.operation, ...patch } })

  const allValid = cur.stdTimes.base.every((b) => valid(b.sec)) && cur.stdTimes.optionAdd.every((a) => valid(a.sec))
    && cur.cellTypes.every((c) => valid(c.setup.samePowertrainSec) && valid(c.setup.diffPowertrainSec)) && cur.operation.agvSpeedMps > 0

  async function askSave() {
    setMessage('')
    try {
      const [path] = SECTIONS[changedKeys[0]]
      const { affected } = await api(`/master/${path}?dryRun=true`, { method: 'PUT', body: cur[changedKeys[0]] })
      setConfirm({ affected, changes: describeChanges(saved, cur, models.data) })
    } catch (e) {
      setMessage(`저장 준비 실패: ${e.message}`)
    }
  }

  async function save() {
    try {
      let v = version.data.masterVersion
      // shortcut: 섹션마다 PUT 하나라 두 군데를 고치면 버전이 2 오른다. 백엔드에 한 번에 저장하는 API가 생기면 하나로 묶는다
      for (const k of changedKeys) v = (await api(`/master/${SECTIONS[k][0]}`, { method: 'PUT', body: cur[k] })).masterVersion
      setConfirm(null)
      setDraft(null)
      setMessage(`v${v}로 저장했어요. 오늘 계산 결과에는 "기준정보 바뀜" 표시가 붙어요.`)
      all.forEach((r) => r.reload())
    } catch (e) {
      setConfirm(null)
      setMessage(`저장 실패: ${e.message}. 입력한 값은 그대로 있어요.`)
    }
  }

  const num = (value, onChange, label, step = 1) => editing
    ? <input type="number" min="0" step={step} className={`num-input ${value === '' || Number(value) < 0 ? 'invalid' : ''}`} value={value} aria-label={label} onChange={(e) => onChange(e.target.value === '' ? NaN : Number(e.target.value))} />
    : <span>{value}</span>
  const shown = (v) => (Number.isNaN(v) ? '' : v)

  // 편집 중이 아니면 입력칸 대신 글자로 보여 준다
  const field = (label, text, control) => <><span className="f-label">{label}</span>{editing && control ? control : <b>{text}</b>}</>
  const box = (value, onChange, label, step = 1) => <input type="number" min="0" step={step} className={`box-input ${Number.isNaN(value) || value < 0 ? 'invalid' : ''}`} value={shown(value)} aria-label={label} onChange={(e) => onChange(e.target.value === '' ? NaN : Number(e.target.value))} />
  const { shifts } = cur.operation

  return (
    <div className={`page master ${editing ? 'editing' : ''}`}>
      <TopbarSlot>
        {editing ? (
          <>
            <button type="button" className="btn" onClick={() => setDraft(null)}>취소</button>
            <button type="button" className="btn primary" disabled={!changedKeys.length || !allValid} onClick={askSave} title={allValid ? '' : '빈칸이나 음수가 있어요'}>변경사항 저장</button>
          </>
        ) : <button type="button" className="btn primary" onClick={() => { setMessage(''); setDraft(structuredClone(saved)) }}>편집</button>}
      </TopbarSlot>
      <div className="info-line">
        <span className="muted">v{version.data.masterVersion} · 스케줄 계산과 Unreal 공장이 함께 쓰는 값이에요 (모두 임시값)</span>
        {editing && <b>편집 중</b>}
        {message && <span className={message.includes('실패') ? 'bad-text' : ''} role="status">{message}</span>}
      </div>

      <div className="master-grid">
        <div className="master-col">
          <section className="card">
            <div className="card-head">
              <h2>차종 {models.data.length}종 · 공정별 표준 작업시간 (분) {!editing && <button type="button" className="btn small" onClick={() => setAdding(true)}>+ 새 차종</button>}</h2>
              <span className="muted small">옵션을 뺀 기본값</span>
            </div>
            <div className="table-wrap">
              <table className="table roomy">
                <thead><tr><th>차종</th><th>형태</th><th>파워트레인</th>{TYPES.map((t) => <th key={t} className="num">{TYPE_NAME[t]}</th>)}<th className="num">합계</th></tr></thead>
                <tbody>
                  {models.data.map((m) => (
                    <tr key={m.model}>
                      <td>{m.model}</td><td>{m.name}</td><td>{m.powertrain}</td>
                      {TYPES.map((t) => <td key={t} className="num">{num(shown(min(baseOf(m.model, t))), (v) => setBase(m.model, t, v), `${m.model} ${TYPE_NAME[t]} 분`)}</td>)}
                      <td className="num">{TYPES.reduce((s, t) => s + min(baseOf(m.model, t)), 0) || '—'}분</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </section>

          <section className="card">
            <div className="card-head"><h2>옵션 {OPTIONS.length}개 · 가산 시간</h2><span className="muted small">차종 기본 시간에 더해요</span></div>
            <table className="table roomy">
              <thead><tr><th>옵션</th><th>코드</th><th>가산 시간 (공정별)</th><th>내용</th></tr></thead>
              <tbody>
                {OPTIONS.map(([o, name, text]) => (
                  <tr key={o}>
                    <td><b>{name}</b></td><td className="mono muted">{o}</td>
                    <td className="adds">{TYPES.filter((t) => editing || addOf(o, t)).map((t, i) => <span key={t}>{i > 0 && !editing && '\u00a0· '}{TYPE_NAME[t]} +{num(shown(min(addOf(o, t))), (v) => setAdd(o, t, v), `${o} ${TYPE_NAME[t]} 가산 분`)}분</span>)}</td>
                    <td className="wrap">{text}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </section>
        </div>

        <div className="master-col">
          <section className="card">
            <div className="card-head"><h2>셀 {cur.cellTypes.length}종 · {cur.cellTypes.reduce((s, c) => s + c.count, 0)}개</h2><span className="muted small">같은 차종이 이어지거나 셀을 처음 쓸 때는 0분</span></div>
            <table className="table roomy">
              <thead><tr><th>셀</th><th>종류</th><th className="num">개수</th><th>셋업 (차종이 바뀔 때만)</th><th className="num">버퍼 (고정)</th><th className="num">위치</th></tr></thead>
              <tbody>
                {cur.cellTypes.map((c) => (
                  <tr key={c.cellType}>
                    <td><b>{c.cellType}1~{c.cellType}{c.count}</b></td><td>{c.name}</td><td className="num">{c.count}</td>
                    <td>
                      {c.cellType === 'CM' && <>HEV↔EV {num(shown(min(c.setup.diffPowertrainSec)), (v) => setSetup('CM', 'diffPowertrainSec', v), '샤시 HEV↔EV 셋업 분')}분 · 같은 PT {num(shown(min(c.setup.samePowertrainSec)), (v) => setSetup('CM', 'samePowertrainSec', v), '샤시 같은 파워트레인 셋업 분')}분</>}
                      {c.cellType === 'FX' && <>차종 바뀌면 {num(shown(min(c.setup.diffPowertrainSec)), (v) => setSetup('FX', 'diffPowertrainSec', v), '유연 셋업 분')}분</>}
                      {!['CM', 'FX'].includes(c.cellType) && <span className="muted">없음</span>}
                    </td>
                    <td className="num">{cur.operation.bufferSize}칸</td><td className="num">{c.column}열</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </section>

          <section className="card">
            <div className="card-head"><h2>AGV·운영·아침 선택</h2></div>
            <div className="form-2">
              {field('AGV 대수', `${cur.operation.agvCount}대 (맵 고정)`)}
              {field('AGV 속도 (m/s)', cur.operation.agvSpeedMps, box(cur.operation.agvSpeedMps, (v) => setOp({ agvSpeedMps: v }), 'AGV 속도', 0.1))}
              {field('근무 시간', `${shifts[0].start} ~ ${shifts.at(-1).end}`, <span className="box-pair"><input type="time" className="box-input" value={shifts[0].start} aria-label="근무 시작" onChange={(e) => setOp({ shifts: [{ ...shifts[0], start: e.target.value }, shifts[1]] })} /> ~ <input type="time" className="box-input" value={shifts.at(-1).end} aria-label="근무 끝" onChange={(e) => setOp({ shifts: [shifts[0], { ...shifts[1], end: e.target.value }] })} /></span>)}
              {field('작업시간 편차 (Unreal, %)', cur.operation.workTimeVariationPct, box(cur.operation.workTimeVariationPct, (v) => setOp({ workTimeVariationPct: v }), '작업시간 편차 %'))}
              {field('아침 선택 마감', cur.operation.selectDeadline, <input type="time" className="box-input" value={cur.operation.selectDeadline} aria-label="아침 선택 마감" onChange={(e) => setOp({ selectDeadline: e.target.value })} />)}
              {field('기본 목적', OBJECTIVE[cur.operation.defaultObjective], <select className="box-input" value={cur.operation.defaultObjective} aria-label="기본 목적" onChange={(e) => setOp({ defaultObjective: e.target.value })}>{Object.entries(OBJECTIVE).map(([k, v]) => <option key={k} value={k}>{v}</option>)}</select>)}
            </div>
            <p className="muted small">완료 목표는 근무 끝이에요. 마감까지 안 고르면 <b>기본 목적의 1등 안</b>이 자동으로 배포돼요.</p>
          </section>
        </div>
      </div>

      {confirm && (
        <Dialog title="기준정보를 저장할까요?" onClose={() => setConfirm(null)} footer={<><button type="button" className="btn" onClick={() => setConfirm(null)}>취소</button><button type="button" className="btn primary" onClick={save}>저장</button></>}>
          <ul className="small">
            <li>오늘 계산 결과 {confirm.affected.calculations}건에는 "기준정보 바뀜" 표시만 붙어요</li>
            <li>운영 중이거나 배포된 작업지시 {confirm.affected.deployments}건은 이전 버전 그대로 끝까지 가요</li>
            <li>새 값은 스케줄 화면에서 다음 계산부터 반영돼요</li>
          </ul>
          <h3 className="sub-title">바뀐 값 {confirm.changes.length}개</h3>
          <ul className="small">{confirm.changes.map((c) => <li key={c}>{c}</li>)}</ul>
        </Dialog>
      )}
      {adding && <NewModel models={models.data} stdTimes={std.data} onClose={() => setAdding(false)} onDone={(m) => { setAdding(false); setMessage(`차종 ${m}을 추가했어요`); all.forEach((r) => r.reload()) }} />}
    </div>
  )
}

function NewModel({ models, stdTimes, onClose, onDone }) {
  const [f, setF] = useState({ model: '', name: '', powertrain: 'EV', mins: ['', '', '', '', ''] })
  const [busy, setBusy] = useState(false)
  const [fail, setFail] = useState('')
  const code = f.model.trim().toUpperCase()
  const problem = !/^[A-Z]$/.test(code) ? '차종 코드는 영문 한 글자예요'
    : models.some((m) => m.model === code) ? `차종 ${code}이 이미 있어요`
      : !f.name.trim() ? '형태를 적어 주세요'
        : f.mins.some((v) => v === '' || !Number.isInteger(Number(v)) || Number(v) <= 0) ? '5공정 시간을 모두 1분 이상 정수로 적어 주세요' : ''
  async function submit() {
    setBusy(true)
    setFail('')
    try {
      await api('/master/models', { method: 'POST', body: { model: code, name: f.name.trim(), powertrain: f.powertrain, processFlow: TYPES } })
      // 표준시간은 기존 표에 새 차종 줄을 더해 통째로 저장(§3.2 PUT은 전체 교체)
      await api('/master/std-times', { method: 'PUT', body: { ...stdTimes, base: [...stdTimes.base, ...TYPES.map((t, i) => ({ model: code, cellType: t, sec: Number(f.mins[i]) * 60 }))] } })
      onDone(code)
    } catch (e) {
      setFail(e.message)
      setBusy(false)
    }
  }
  return (
    <Dialog title="새 차종 등록" onClose={onClose} footer={<><button type="button" className="btn" onClick={onClose}>취소</button><button type="button" className="btn primary" disabled={!!problem || busy} onClick={submit}>{busy ? '저장 중…' : '차종 저장'}</button></>}>
      <label className="field">차종 코드 <input value={f.model} maxLength={1} onChange={(e) => setF({ ...f, model: e.target.value })} placeholder="I" /></label>
      <label className="field">형태 <input value={f.name} onChange={(e) => setF({ ...f, name: e.target.value })} placeholder="소형 전기 SUV" /></label>
      <fieldset className="field"><legend>파워트레인</legend>
        {['EV', 'HEV'].map((p) => <label key={p}><input type="radio" name="pt" checked={f.powertrain === p} onChange={() => setF({ ...f, powertrain: p })} /> {p}</label>)}
      </fieldset>
      <fieldset className="field"><legend>공정별 표준 시간 (분) · 5공정 모두 거쳐요</legend>
        <div className="row-gap">{TYPES.map((t, i) => <label key={t}>{TYPE_NAME[t]} <input type="number" min="1" className="num-input" value={f.mins[i]} onChange={(e) => setF({ ...f, mins: f.mins.map((v, j) => (j === i ? e.target.value : v)) })} /></label>)}</div>
      </fieldset>
      {problem && <p className="warn-text small">{problem}</p>}
      {fail && <div className="notice error">저장 실패: {fail}</div>}
      <p className="muted small">저장하면 ① 가상 ERP 생산계획에 차종 {code || '?'}가 들어와도 받을 수 있고 ② 다음 "계산하기"부터 새 기준으로 계산해요. Unreal 차체 모양은 Unreal 쪽에서 정해요.</p>
    </Dialog>
  )
}
