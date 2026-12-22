import { useState } from 'react'
import { api, PLAN_DATE } from '../api/client.js'
import TopbarSlot from '../components/TopbarSlot.jsx'
import { Card, Loading, Pager, Stat } from '../components/ui.jsx'
import { LINE_STATUS, optionText, shortDate, toMin } from '../format.js'
import { useApi } from '../useApi.js'
import { useTopic } from '../useLive.js'

const CELL_NAME = { TR: '트림', CM: '샤시', FX: '유연', FN: '파이널', IN: '검차' }
const VEHICLE_STATE = { DONE: '생산 완료', IN_PROGRESS: '생산 중', WAITING: '투입 전' }
const MODELS = ['A', 'B', 'C', 'D', 'E', 'F', 'G', 'H']
const addDays = (iso, n) => new Date(Date.parse(`${iso}T00:00:00Z`) + n * 86400000).toISOString().slice(0, 10)
// 생산일: 오늘(D1)과 지난 6일
const DATES = Array.from({ length: 7 }, (_, i) => addDays(PLAN_DATE, -i))
const PAGE = 10

export default function PlansPage() {
  const [date, setDate] = useState(PLAN_DATE)
  const plans = useApi(`/production-plans/${date}`)
  const prev = useApi(`/production-plans/${addDays(PLAN_DATE, -1)}`)
  const alerts = useApi('/dashboard/alerts?limit=20')
  const [filter, setFilter] = useState({ q: '', model: '', status: '' })
  const [page, setPage] = useState(0)
  const [selected, setSelected] = useState(null)
  const [importing, setImporting] = useState(false)
  const [message, setMessage] = useState('')
  // ERP가 다시 보내면(§12) 목록을 새로 부른다
  useTopic(`/topic/production-plans/${date}`, () => plans.reload())

  async function reimport() {
    setImporting(true)
    try {
      const r = await api('/production-plans/import', { method: 'POST', body: { planDate: PLAN_DATE } })
      setMessage(`ERP에서 ${r.lines}건 · ${r.vehicles}대를 받았어요${r.errors.length ? ` (오류 ${r.errors.length}건)` : ''}. 내용이 바뀌었으면 스케줄에서 "계산하기"를 다시 눌러 주세요.`)
      plans.reload()
    } catch (e) {
      setMessage(`다시 받기 실패: ${e.message}`)
    } finally {
      setImporting(false)
    }
  }

  const today = date === PLAN_DATE
  const top = (
    <TopbarSlot>
      {plans.data && <span>ERP 마지막 수신 <b>{shortDate(plans.data.receivedAt)} {plans.data.receivedAt.slice(11, 16)}</b> · 정상</span>}
      {today && <button type="button" className="btn small" onClick={reimport} disabled={importing}>{importing ? '받는 중…' : '다시 받기'}</button>}
    </TopbarSlot>
  )
  const setF = (patch) => { setFilter({ ...filter, ...patch }); setPage(0) }
  const filters = (
    <div className="filter-row">
      <label>검색<input type="search" placeholder="계획 번호" value={filter.q} onChange={(e) => setF({ q: e.target.value })} /></label>
      <label>차종<select value={filter.model} onChange={(e) => setF({ model: e.target.value })}><option value="">전체 (8종)</option>{MODELS.map((m) => <option key={m} value={m}>차종 {m}</option>)}</select></label>
      <label>상태<select value={filter.status} onChange={(e) => setF({ status: e.target.value })}><option value="">전체</option>{Object.entries(LINE_STATUS).map(([k, v]) => <option key={k} value={k}>{v}</option>)}</select></label>
      <label>생산일<select value={date} onChange={(e) => { setSelected(null); setPage(0); setDate(e.target.value) }}>{DATES.map((d) => <option key={d} value={d}>{shortDate(d)}{d === PLAN_DATE ? ' (D1) · 오늘' : ''}</option>)}</select></label>
    </div>
  )

  if (!plans.data) {
    if (plans.error?.status !== 404) return <Loading error={plans.error} onRetry={plans.reload} />
    return (
      <div className="page plans">
        {top}
        <Card>{filters}<div className="notice">{plans.error.message}. 지난 날 계획은 위 생산일에서 골라 볼 수 있어요.</div></Card>
      </div>
    )
  }

  const { items, total, forecast, receivedAt } = plans.data
  // 배포된 안이 없으면 forecast가 null이고 줄에도 예상 완료가 없다(계산·배포 전)
  const late = forecast ? toMin(forecast.lastCompleteAt) - toMin(forecast.planLastCompleteAt) : 0
  const rows = items.filter((l) => l.lineId.includes(filter.q.trim()) && (!filter.model || l.model === filter.model) && (!filter.status || l.status === filter.status))
  const pages = Math.max(1, Math.ceil(rows.length / PAGE))
  const count = (s) => items.filter((l) => l.status === s).length
  const behind = items.filter((l) => l.status === 'IN_PRODUCTION' && l.forecastCompleteAt && toMin(l.forecastCompleteAt) > toMin(l.planCompleteAt))
  const byModel = MODELS.map((m) => [m, items.filter((l) => l.model === m).reduce((s, l) => s + l.qty, 0)])
  const maxQty = Math.max(1, ...byModel.map(([, q]) => q))
  const spare = forecast ? 22 * 60 - toMin(forecast.lastCompleteAt) : null

  return (
    <div className="page plans">
      {top}
      {message && <div className="notice" role="status">{message}</div>}
      <div className="stat-row">
        <Stat label={`${today ? '오늘 생산계획' : '생산계획'} · ${shortDate(date)}${today ? ' (D1)' : ''}`} value={`${total.lines}건 · ${total.vehicles}대`} sub="완료 목표 22:00 (근무 끝)" />
        <Stat label="생산 완료" value={`${total.completed} / ${total.vehicles}대`} sub={`완료 ${count('DONE')}건 · 생산 중 ${count('IN_PRODUCTION')}건 · 투입 전 ${count('PLANNED')}건`} />
        {forecast ? <>
          <Stat label="예상 마지막 완료" value={<>{forecast.lastCompleteAt} {late > 0 && <small>(+{late}분)</small>}</>} tone={late > 0 ? 'warn' : ''} sub={`배포안 계획 ${forecast.planLastCompleteAt}`} />
          <Stat label="22:00 넘김 예상" value={`${forecast.overLimitCount}대`} tone={forecast.overLimitCount ? 'bad' : 'good'} sub={forecast.overLimitCount ? '스케줄 안 비교 표에서 연장 시간 확인' : `22:00까지 여유 ${spare}분`} />
        </> : <>
          <Stat label="예상 마지막 완료" value="-" sub="배포된 안이 없어요" />
          <Stat label="22:00 넘김 예상" value="-" sub="스케줄 최적화에서 계산·배포하면 나와요" />
        </>}
      </div>

      <div className="split">
        <Card className="grow">
          {filters}
          <div className="table-wrap">
            <table className="table roomy">
              <thead><tr><th>계획 번호</th><th>차종</th><th>옵션</th><th className="num">수량</th><th>납기</th><th>생산 완료</th><th>예상 완료</th><th>상태</th></tr></thead>
              <tbody>
                {rows.slice(page * PAGE, page * PAGE + PAGE).map((l) => {
                  const diff = l.forecastCompleteAt ? toMin(l.forecastCompleteAt) - toMin(l.planCompleteAt) : 0
                  const done = l.status === 'DONE'
                  return (
                    <tr key={l.lineId} className={selected === l.lineId ? 'selected' : ''} onClick={() => setSelected(l.lineId)} tabIndex={0} onKeyDown={(e) => e.key === 'Enter' && setSelected(l.lineId)}>
                      <td className="strong">{l.lineId}</td>
                      <td>차종 {l.model}</td>
                      <td>{optionText(l.options)}</td>
                      <td className="num">{l.prevQty != null && l.prevQty !== l.qty ? <span className="warn-text" title="ERP가 수량을 바꿔 보냈어요">{l.prevQty}→</span> : null}{l.qty}</td>
                      <td className={l.dueDate === date ? 'strong' : 'muted'}>{shortDate(l.dueDate)}{l.dueAt ? ` ${l.dueAt.slice(11, 16)}` : ''}</td>
                      <td><span className="bar long"><span style={{ width: `${(l.progress.completed / l.progress.total) * 100}%` }} /></span> <span className="muted small">{l.progress.completed}/{l.progress.total}</span></td>
                      <td className={done ? 'muted' : ''}>{l.forecastCompleteAt ?? '-'}{l.forecastCompleteAt && done ? ' 완료' : diff > 0 && <b className="late-text"> +{diff}분</b>}</td>
                      <td><span className={`pill ${l.status}`}>{LINE_STATUS[l.status]}</span></td>
                    </tr>
                  )
                })}
                {!rows.length && <tr><td colSpan={8} className="muted center">조건에 맞는 계획이 없어요</td></tr>}
              </tbody>
            </table>
          </div>
          <div className="card-foot">
            <span className="muted small">{rows.length ? `${page * PAGE + 1}–${Math.min(rows.length, (page + 1) * PAGE)}` : 0} / {rows.length}건 · ERP 하루 생산계획의 한 줄이 한 건 · 예상 완료 = 그 줄의 마지막 차가 끝나는 시각 · 줄을 누르면 차량별 진행</span>
            <Pager page={page} pages={pages} onPage={setPage} />
          </div>
        </Card>

        <aside className="side">
          {selected ? <LineDetail date={date} lineId={selected} onClose={() => setSelected(null)} /> : (
            <Card>
              <h2 className="card-title">지금 볼 계획 <small className="muted">{behind.length}건</small></h2>
              {behind.map((l) => {
                const d = toMin(l.forecastCompleteAt) - toMin(l.planCompleteAt)
                const where = alerts.data?.find((a) => a.lineId === l.lineId)
                return (
                  <button type="button" key={l.lineId} className="risk-card" onClick={() => setSelected(l.lineId)}>
                    <span className="late-text small strong">계획보다 늦음</span>
                    <strong>{l.lineId} · 차종 {l.model} {l.qty}대</strong>
                    <span className="small">{where ? `${where.text.split(' · ').slice(-1)[0]} 중 · ` : ''}예상 완료 {l.forecastCompleteAt} (계획 {l.planCompleteAt}, <b className="late-text">+{d}분</b>)</span>
                    <span className={`small ${toMin(l.forecastCompleteAt) <= 22 * 60 ? 'good-text' : 'bad-text'}`}>{toMin(l.forecastCompleteAt) <= 22 * 60 ? `그래도 22:00 안에 끝나요 (여유 ${spare}분)` : '22:00을 넘겨요'}</span>
                  </button>
                )
              })}
              {!behind.length && <p className="muted small">계획보다 늦어지는 계획이 없어요.</p>}
              <details open className="side-more">
                <summary>차종별 수량 · ERP 수신 기록</summary>
                <h3 className="sub-title">차종별 수량 <small className="muted">{byModel.filter(([, q]) => q).length}종 · {total.vehicles}대</small></h3>
                <ul className="qty-bars">
                  {byModel.map(([m, q]) => <li key={m}><span>차종 {m}</span><span className="bar wide"><span style={{ width: `${(q / maxQty) * 100}%` }} /></span><b>{q}대</b></li>)}
                </ul>
                <div className="info-box small">
                  <b>오늘 {total.vehicles}대 · 하루 처리량(약 60대) {total.vehicles >= 55 ? '거의 꽉 참' : '여유 있음'}</b>
                  <p>줄마다 납기일이 있어요(시각이 없으면 그날 22:00). 모든 차의 목표는 근무 끝 22:00이고, 다 못 끝내면 스케줄 안 비교 표에 넘는 차와 연장 시간을 보여 줘요.</p>
                </div>
                <h3 className="sub-title">ERP 자동 수신 (매일 00:00)</h3>
                <ul className="kv small">
                  <li><span>{receivedAt.slice(5, 10)} {receivedAt.slice(11, 16)}</span><span>{shortDate(date)} 생산분 {total.lines}건 · {total.vehicles}대</span><b className="good-text">정상</b></li>
                  {today && prev.data && <li><span>{prev.data.receivedAt.slice(5, 10)} {prev.data.receivedAt.slice(11, 16)}</span><span>{shortDate(prev.data.planDate)} 생산분 {prev.data.total.lines}건 · {prev.data.total.vehicles}대</span><b className="good-text">정상</b></li>}
                </ul>
                <p className="muted small">지난 날의 계획은 위 생산일에서 골라 볼 수 있어요.</p>
              </details>
            </Card>
          )}
        </aside>
      </div>
    </div>
  )
}

function LineDetail({ date, lineId, onClose }) {
  const { data, error, reload } = useApi(`/production-plans/${date}/lines/${lineId}`)
  const std = useApi('/master/std-times')
  const adds = (std.data?.optionAdd ?? []).filter((a) => data?.options.includes(a.option) && (a.model == null || a.model === data.model))
  if (!data) return <Card><Loading error={error} onRetry={reload} /></Card>
  const diff = data.forecastCompleteAt ? toMin(data.forecastCompleteAt) - toMin(data.planCompleteAt) : 0
  return (
    <Card title={lineId} right={<button type="button" className="icon-btn" onClick={onClose} aria-label="상세 닫기">✕</button>}>
      <p className="detail-first">예상 완료 <b>{data.forecastCompleteAt ?? '-'}</b> / 계획 {data.planCompleteAt ?? '-'} {diff > 0 && <b className="late-text">+{diff}분</b>}</p>
      <ul className="kv">
        <li><span>차종 · 옵션</span><b>차종 {data.model} · {optionText(data.options)}</b></li>
        <li><span>수량 · 생산 완료</span><b>{data.qty}대 · {data.progress.completed}대</b></li>
        <li><span>생산일 · 상태</span><b>{shortDate(data.planDate)} · {LINE_STATUS[data.status]}</b></li>
        <li><span>납기</span><b>{shortDate(data.dueDate)} {data.dueAt ? data.dueAt.slice(11, 16) : '22:00'}</b></li>
        <li><span>옵션 추가 시간</span><b>{adds.length ? adds.map((a) => `${CELL_NAME[a.cellType]} +${a.sec / 60}분`).join(' · ') : '없음'}</b></li>
      </ul>
      <h3 className="sub-title">차량 {data.vehicles.length}대</h3>
      <ul className="vehicle-list">
        {data.vehicles.map((v) => <li key={v.vehicleId}><span>{v.vehicleId}</span><span className={`dot ${v.state}`}>{VEHICLE_STATE[v.state]}</span></li>)}
      </ul>
    </Card>
  )
}
