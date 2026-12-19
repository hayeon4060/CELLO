import { useState } from 'react'
import { api } from '../api/client.js'
import { Card, Loading, Stat } from '../components/ui.jsx'
import { LINE_STATUS, optionText, shortDate, toMin } from '../format.js'
import { useApi } from '../useApi.js'

const PLAN_DATE = '2026-12-15'
const VEHICLE_STATE = { DONE: '생산 완료', IN_PROGRESS: '생산 중', WAITING: '투입 전' }

export default function PlansPage() {
  const plans = useApi(`/production-plans/${PLAN_DATE}`)
  const [filter, setFilter] = useState({ model: '', status: '' })
  const [selected, setSelected] = useState(null)
  const [importing, setImporting] = useState(false)
  const [message, setMessage] = useState('')

  async function reimport() {
    setImporting(true)
    try {
      const r = await api('/production-plans/import', { method: 'POST', body: { planDate: PLAN_DATE } })
      setMessage(`ERP에서 ${r.lines}건 · ${r.vehicles}대를 받았어요${r.errors.length ? ` (오류 ${r.errors.length}건)` : ''}. 내용이 바뀌었으면 스케줄 화면에서 "계산하기"를 다시 눌러 주세요.`)
      plans.reload()
    } catch (e) {
      setMessage(`다시 받기 실패: ${e.message}`)
    } finally {
      setImporting(false)
    }
  }

  if (!plans.data) return <Loading error={plans.error} onRetry={plans.reload} />
  const { items, total, forecast, receivedAt } = plans.data
  const late = toMin(forecast.lastCompleteAt) - toMin(forecast.planLastCompleteAt)
  const rows = items.filter((l) => (!filter.model || l.model === filter.model) && (!filter.status || l.status === filter.status))
  const count = (s) => items.filter((l) => l.status === s).length
  const behind = items.filter((l) => toMin(l.forecastCompleteAt) > toMin(l.planCompleteAt))

  return (
    <div className="page plans">
      <div className="page-toolbar">
        <span className="muted">ERP 마지막 수신 {shortDate(receivedAt)} {receivedAt.slice(11, 16)} · 정상</span>
        <button type="button" className="btn small" onClick={reimport} disabled={importing}>{importing ? '받는 중…' : '다시 받기'}</button>
      </div>
      {message && <div className="notice">{message}</div>}

      <div className="stat-row">
        <Stat label="오늘 생산계획" value={`${total.lines}건 · ${total.vehicles}대`} sub={`${shortDate(PLAN_DATE)} (D1) · 완료 목표 22:00`} />
        <Stat label="생산 완료" value={`${total.completed} / ${total.vehicles}대`} sub={`완료 ${count('DONE')} · 생산 중 ${count('IN_PRODUCTION')} · 투입 전 ${count('PLANNED')}건`} />
        <Stat label="예상 마지막 완료" value={forecast.lastCompleteAt} tone={late > 0 ? 'warn' : ''} sub={late > 0 ? `+${late}분 · 배포안 계획 ${forecast.planLastCompleteAt}` : `배포안 계획 ${forecast.planLastCompleteAt}`} />
        <Stat label="22:00 넘김 예상" value={`${forecast.overLimitCount}대`} tone={forecast.overLimitCount ? 'bad' : 'good'} sub={forecast.overLimitCount ? '22:00 대비 완료 차이 확인' : `여유 ${22 * 60 - toMin(forecast.lastCompleteAt)}분`} />
      </div>

      <div className="split">
        <Card title="계획 목록" className="grow" right={
          <div className="filters">
            <select aria-label="차종" value={filter.model} onChange={(e) => setFilter({ ...filter, model: e.target.value })}>
              <option value="">차종 전체</option>
              {[...new Set(items.map((l) => l.model))].sort().map((m) => <option key={m} value={m}>차종 {m}</option>)}
            </select>
            <select aria-label="상태" value={filter.status} onChange={(e) => setFilter({ ...filter, status: e.target.value })}>
              <option value="">상태 전체</option>
              {Object.entries(LINE_STATUS).map(([k, v]) => <option key={k} value={k}>{v}</option>)}
            </select>
          </div>
        }>
          {/* shortcut: 10건이라 쪽 넘김 없음. 줄이 화면을 넘으면 Pager 붙이기 */}
          <div className="table-wrap">
            <table className="table">
              <thead><tr><th>계획 번호</th><th>차종</th><th>옵션</th><th className="num">수량</th><th>납기</th><th>생산 완료</th><th>예상 완료</th><th>상태</th></tr></thead>
              <tbody>
                {rows.map((l) => {
                  const diff = toMin(l.forecastCompleteAt) - toMin(l.planCompleteAt)
                  const today = l.dueDate === PLAN_DATE
                  return (
                    <tr key={l.lineId} className={selected === l.lineId ? 'selected' : ''} onClick={() => setSelected(l.lineId)} tabIndex={0} onKeyDown={(e) => e.key === 'Enter' && setSelected(l.lineId)}>
                      <td className="mono">{l.lineId}</td>
                      <td>차종 {l.model}</td>
                      <td>{optionText(l.options)}</td>
                      <td className="num">{l.qty}</td>
                      <td className={today ? 'strong' : 'muted'}>{shortDate(l.dueDate)}{l.dueAt ? ` ${l.dueAt.slice(11, 16)}` : ''}</td>
                      <td><span className="bar"><span style={{ width: `${(l.progress.completed / l.progress.total) * 100}%` }} /></span> {l.progress.completed}/{l.progress.total}</td>
                      <td>{l.forecastCompleteAt}{diff > 0 && <span className="warn-text"> +{diff}분</span>}</td>
                      <td><span className={`pill ${l.status}`}>{LINE_STATUS[l.status]}</span></td>
                    </tr>
                  )
                })}
                {!rows.length && <tr><td colSpan={8} className="muted center">조건에 맞는 계획이 없어요</td></tr>}
              </tbody>
            </table>
          </div>
        </Card>

        <aside className="side">
          {selected ? <LineDetail lineId={selected} onClose={() => setSelected(null)} /> : (
            <Card title="지금 볼 계획">
              {behind.length ? behind.slice(0, 3).map((l) => (
                <button type="button" key={l.lineId} className="risk-card" onClick={() => setSelected(l.lineId)}>
                  <strong>{l.lineId} · 차종 {l.model} · {l.qty}대</strong>
                  <span>예상 {l.forecastCompleteAt} · 계획 {l.planCompleteAt} · <b className="warn-text">+{toMin(l.forecastCompleteAt) - toMin(l.planCompleteAt)}분</b></span>
                  <span className="muted">{toMin(l.forecastCompleteAt) <= 22 * 60 ? '22:00 안에는 끝나요' : '22:00 넘김'}</span>
                </button>
              )) : <p className="muted">계획보다 늦어지는 계획이 없어요.</p>}
              <h3 className="sub-title">차종별 수량</h3>
              <ul className="kv">
                {Object.entries(items.reduce((m, l) => ({ ...m, [l.model]: (m[l.model] ?? 0) + l.qty }), {})).sort().map(([m, q]) => <li key={m}><span>차종 {m}</span><b>{q}대</b></li>)}
              </ul>
              <p className="muted small">하루 처리량 약 60대. 넘어도 막지 않고 안 비교 표에 22:00 넘김을 보여 줘요.</p>
            </Card>
          )}
        </aside>
      </div>
    </div>
  )
}

function LineDetail({ lineId, onClose }) {
  const { data, error, reload } = useApi(`/production-plans/${PLAN_DATE}/lines/${lineId}`)
  return (
    <Card title={lineId} right={<button type="button" className="icon-btn" onClick={onClose} aria-label="상세 닫기">✕</button>}>
      {!data ? <Loading error={error} onRetry={reload} /> : (
        <>
          <ul className="kv">
            <li><span>예상 완료 / 계획</span><b>{data.forecastCompleteAt} / {data.planCompleteAt}</b></li>
            <li><span>차종 · 옵션</span><b>차종 {data.model} · {optionText(data.options)}</b></li>
            <li><span>수량 · 생산 완료</span><b>{data.qty}대 · {data.progress.completed}대</b></li>
            <li><span>납기</span><b>{shortDate(data.dueDate)} {data.dueAt ? data.dueAt.slice(11, 16) : '22:00'}</b></li>
            <li><span>상태</span><b>{LINE_STATUS[data.status]}</b></li>
          </ul>
          <h3 className="sub-title">차량 {data.vehicles.length}대</h3>
          <ul className="vehicle-list">
            {data.vehicles.map((v) => <li key={v.vehicleId}><span className="mono">{v.vehicleId}</span><span className={`dot ${v.state}`}>{VEHICLE_STATE[v.state]}</span></li>)}
          </ul>
        </>
      )}
    </Card>
  )
}
