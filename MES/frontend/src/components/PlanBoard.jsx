import { useEffect, useState } from 'react'
import { PLAN_DATE } from '../api/client.js'
import { LINE_STATUS, dueText, optionText, toMin } from '../format.js'
import { useApi } from '../useApi.js'
import { useTopic } from '../useLive.js'
import { Card, Loading, Pager } from './ui.jsx'

const CELL_NAME = { TR: '트림', CM: '샤시', FX: '유연', FN: '파이널', IN: '검차' }
const VEHICLE_STATE = { DONE: '생산 완료', IN_PROGRESS: '생산 중', STOPPED: '중지', WAITING: '투입 전' }
// 예상 완료가 어디서 온 값인지(서버 forecast.source)
const FORECAST_FROM = { PREVIEW: '같은 안을 Unreal로 미리 돌린 결과', CALCULATION: '아직 안 돌려 본 계산값', STOPPED: '운영이 중지돼서 예상이 없어요' }
const LATE_MIN = 10 // 이만큼 늦어야 "지금 볼 계획"에 올린다. 서버의 지연 알림과 같은 기준
const PAGE = 10
const REFRESH_MS = 5000

// 차가 한 대씩 끝나는 것은 서버가 따로 알리지 않아서, 보고 있는 동안 다시 부른다
function useRefresh(reload) {
  useEffect(() => {
    const id = setInterval(reload, REFRESH_MS)
    return () => clearInterval(id)
  }, [reload])
}

// 대시보드의 생산 현황 탭: 배포한 오늘 계획이 건별로 어디까지 됐는지 보여 준다
export default function PlanBoard({ selected, onSelect }) {
  const plans = useApi(`/production-plans/${PLAN_DATE}`)
  const alerts = useApi('/dashboard/alerts?limit=20')
  const [filter, setFilter] = useState({ q: '', model: '', status: '' })
  const [page, setPage] = useState(0)
  useRefresh(plans.reload)
  useTopic(`/topic/production-plans/${PLAN_DATE}`, plans.reload)
  useTopic('/topic/operations/current', plans.reload)

  const setF = (patch) => { setFilter({ ...filter, ...patch }); setPage(0) }
  const items = plans.data?.items ?? []
  const models = [...new Set(items.map((l) => l.model))].sort()
  const filters = (
    <div className="filter-row">
      <label>검색<input type="search" placeholder="계획 번호" value={filter.q} onChange={(e) => setF({ q: e.target.value })} /></label>
      <label>차종<select value={filter.model} onChange={(e) => setF({ model: e.target.value })}><option value="">전체 ({models.length}종)</option>{models.map((m) => <option key={m} value={m}>차종 {m}</option>)}</select></label>
      <label>상태<select value={filter.status} onChange={(e) => setF({ status: e.target.value })}><option value="">전체</option>{Object.entries(LINE_STATUS).map(([k, v]) => <option key={k} value={k}>{v}</option>)}</select></label>
    </div>
  )

  const noPlan = plans.error?.status === 404
  if (!plans.data && !noPlan) return <Loading error={plans.error} onRetry={plans.reload} />
  // 배포된 안이 없으면 forecast가 null이다. 배포 전 계획은 스케줄 최적화에서 본다
  if (noPlan || !plans.data.forecast) return (
    <Card className="before">
      <h2>{noPlan ? '아직 오늘 계획을 받지 못했어요' : '아직 배포 전이에요'}</h2>
      <p className="muted">{noPlan ? '스케줄 최적화에서 ERP 계획을 다시 받을 수 있어요' : '스케줄 최적화에서 안을 골라 배포하면 여기에 진행이 나와요'}</p>
      <a className="btn primary" href="#schedule">스케줄 최적화로</a>
    </Card>
  )

  const { forecast } = plans.data
  const rows = items.filter((l) => l.lineId.includes(filter.q.trim()) && (!filter.model || l.model === filter.model) && (!filter.status || l.status === filter.status))
  const pages = Math.max(1, Math.ceil(rows.length / PAGE))
  const behind = items.filter((l) => l.status === 'IN_PRODUCTION' && l.forecastCompleteAt && toMin(l.forecastCompleteAt) - toMin(l.planCompleteAt) >= LATE_MIN)
  const byModel = models.map((m) => [m, items.filter((l) => l.model === m).reduce((s, l) => s + l.qty, 0)])
  const maxQty = Math.max(1, ...byModel.map(([, q]) => q))

  return (
    <>
      <Lead forecast={forecast} done={items.every((l) => l.status === 'DONE')} />
      <div className="split">
        <Card className="grow">
          {filters}
          <div className="table-wrap">
            <table className="table roomy">
              <thead><tr><th>계획 번호</th><th>차종</th><th>옵션</th><th className="num">수량</th><th title="시각이 없으면 그날 22:00이에요">납기</th><th>생산 완료</th><th title="그 줄의 마지막 차가 끝나는 시각">예상 완료</th><th>상태</th></tr></thead>
              <tbody>
                {rows.slice(page * PAGE, page * PAGE + PAGE).map((l) => {
                  const diff = l.forecastCompleteAt ? toMin(l.forecastCompleteAt) - toMin(l.planCompleteAt) : 0
                  const done = l.status === 'DONE'
                  return (
                    <tr key={l.lineId} className={selected === l.lineId ? 'selected' : ''} onClick={() => onSelect(l.lineId)} tabIndex={0} onKeyDown={(e) => e.key === 'Enter' && onSelect(l.lineId)}>
                      <td className="strong">{l.lineId}</td>
                      <td>차종 {l.model}</td>
                      <td>{optionText(l.options)}</td>
                      <td className="num">{l.prevQty != null && l.prevQty !== l.qty ? <span className="warn-text" title="ERP가 수량을 바꿔 보냈어요">{l.prevQty}→</span> : null}{l.qty}</td>
                      <td className={l.dueDate === PLAN_DATE ? '' : 'muted'}>{dueText(l, PLAN_DATE)}</td>
                      <td><span className="bar long"><span style={{ width: `${(l.progress.completed / l.progress.total) * 100}%` }} /></span> <span className="muted small">{l.progress.completed}/{l.progress.total}</span></td>
                      <td className={done || !l.forecastCompleteAt ? 'muted' : ''}>{l.forecastCompleteAt ?? (l.planCompleteAt ? `계획 ${l.planCompleteAt}` : '-')}{l.forecastCompleteAt && done ? ' 완료' : diff > 0 && <b className="late-text"> +{diff}분</b>}</td>
                      <td><span className={`pill ${l.status}`}>{LINE_STATUS[l.status]}</span></td>
                    </tr>
                  )
                })}
                {!rows.length && <tr><td colSpan={8} className="muted center">조건에 맞는 계획이 없어요</td></tr>}
              </tbody>
            </table>
          </div>
          <div className="card-foot">
            <span className="muted small">{rows.length ? `${page * PAGE + 1}–${Math.min(rows.length, (page + 1) * PAGE)}` : 0} / {rows.length}건 · {rows.reduce((n, l) => n + l.qty, 0)}대 · 줄을 누르면 차량별 진행을 볼 수 있어요</span>
            <Pager page={page} pages={pages} onPage={setPage} />
          </div>
        </Card>

        <aside className="side">
          {selected ? <LineDetail key={selected} lineId={selected} onClose={() => onSelect(null)} /> : (
            <Card>
              {behind.length > 0 && <h2 className="card-title">지금 볼 계획 <small className="muted">{behind.length}건</small></h2>}
              {behind.map((l) => {
                const d = toMin(l.forecastCompleteAt) - toMin(l.planCompleteAt)
                const where = alerts.data?.find((a) => a.lineId === l.lineId)
                return (
                  <button type="button" key={l.lineId} className="risk-card" onClick={() => onSelect(l.lineId)}>
                    <span className="late-text small strong">계획보다 늦음</span>
                    <strong>{l.lineId} · 차종 {l.model} {l.qty}대</strong>
                    <span className="small">{where ? `${where.text.split(' · ').slice(-1)[0]} 중 · ` : ''}예상 완료 {l.forecastCompleteAt} (계획 {l.planCompleteAt}, <b className="late-text">+{d}분</b>)</span>
                    <span className={`small ${toMin(l.forecastCompleteAt) <= 22 * 60 ? 'muted' : 'bad-text'}`}>{toMin(l.forecastCompleteAt) <= 22 * 60 ? `그래도 22:00 안에 끝나요 (여유 ${22 * 60 - toMin(l.forecastCompleteAt)}분)` : '22:00을 넘겨요'}</span>
                  </button>
                )
              })}
              <h2 className="card-title models" title="하루에 60대쯤 만들 수 있어요">차종별 수량</h2>
              <ul className="qty-bars">
                {byModel.map(([m, q]) => <li key={m}><span>차종 {m}</span><span className="bar wide"><span style={{ width: `${(q / maxQty) * 100}%` }} /></span><b>{q}대</b></li>)}
              </ul>
            </Card>
          )}
        </aside>
      </div>
    </>
  )
}

// 이 화면에서 제일 먼저 볼 두 가지: 몇 시에 끝나는지, 22:00을 몇 대 넘기는지.
// 운영을 중지했으면 예상이 없어서 계획 값을 보여 준다
function Lead({ forecast, done }) {
  const known = forecast.lastCompleteAt // 운영을 중지했으면 계획 시각만 있고 예상은 없다
  const basis = !known ? '계획' : done ? '실제' : '예상'
  const end = known ?? forecast.planLastCompleteAt
  const over = known ? forecast.overLimitCount : forecast.planOverLimitCount
  const late = known ? toMin(known) - toMin(forecast.planLastCompleteAt) : 0
  return (
    <div className="lead">
      <div className={`stat ${late > 0 ? 'warn' : ''}`}>
        <span className="stat-label">마지막 완료 ({basis})</span>
        <strong className="stat-value">{end} {late > 0 && <small>+{late}분</small>}</strong>
        <span className="stat-sub">{known ? `계획 ${forecast.planLastCompleteAt}${FORECAST_FROM[forecast.source] ? ` · ${FORECAST_FROM[forecast.source]}` : ''}` : FORECAST_FROM.STOPPED}</span>
        {!known && <a className="btn primary" href="#schedule">다시 배포하기</a>}
      </div>
      <div className={`stat ${over ? 'bad' : ''}`}>
        <span className="stat-label">22:00 넘김 ({basis})</span>
        <strong className="stat-value">{over}대</strong>
        <span className="stat-sub">{over ? (known ? `계획 ${forecast.planOverLimitCount}대` : '계획대로 만들었을 때예요') : `22:00까지 여유 ${22 * 60 - toMin(end)}분`}</span>
      </div>
    </div>
  )
}

function LineDetail({ lineId, onClose }) {
  const { data, error, reload } = useApi(`/production-plans/${PLAN_DATE}/lines/${lineId}`)
  useRefresh(reload)
  const std = useApi('/master/std-times')
  const adds = (std.data?.optionAdd ?? []).filter((a) => data?.options.includes(a.option) && (a.model == null || a.model === data.model))
  if (!data) return <Card><Loading error={error} onRetry={reload} /></Card>
  const diff = data.forecastCompleteAt ? toMin(data.forecastCompleteAt) - toMin(data.planCompleteAt) : 0
  return (
    <Card title={lineId} right={<button type="button" className="icon-btn" onClick={onClose} aria-label="상세 닫기">✕</button>}>
      <p className="detail-first">{data.forecastCompleteAt ? <>예상 완료 <b>{data.forecastCompleteAt}</b> {diff > 0 && <b className="late-text">+{diff}분</b>} <span className="muted">계획 {data.planCompleteAt}</span></> : <>계획 완료 <b>{data.planCompleteAt ?? '-'}</b></>}</p>
      <ul className="kv">
        <li><span>차종</span><b>차종 {data.model}{data.options.length ? ` · ${optionText(data.options)}` : ''}</b></li>
        <li><span>생산 완료</span><b>{data.progress.completed} / {data.qty}대</b></li>
        <li><span>상태</span><b>{LINE_STATUS[data.status]}</b></li>
        <li><span>납기</span><b>{dueText(data, PLAN_DATE)}</b></li>
        {adds.length > 0 && <li><span>옵션 추가 시간</span><b>{adds.map((a) => `${CELL_NAME[a.cellType]} +${a.sec / 60}분`).join(' · ')}</b></li>}
      </ul>
      <h3 className="sub-title">차량 {data.vehicles.length}대</h3>
      <ul className="vehicle-list">
        {[...data.vehicles].sort((a, b) => a.vehicleId.localeCompare(b.vehicleId)).map((v) => <li key={v.vehicleId}><span>{v.vehicleId}</span><span className={`dot ${v.state}`}>{VEHICLE_STATE[v.state]}</span></li>)}
      </ul>
    </Card>
  )
}
