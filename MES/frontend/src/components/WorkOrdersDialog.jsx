import { useState } from 'react'
import { optionText } from '../format.js'
import { useApi } from '../useApi.js'
import { Dialog, Loading } from './ui.jsx'

const PAGE = 12

export default function WorkOrdersDialog({ scheduleId, label, onClose }) {
  const { data, error, reload } = useApi(`/schedules/${scheduleId}`)
  const [page, setPage] = useState(0)
  const pages = data ? Math.ceil(data.vehicles.length / PAGE) : 1
  const over = data?.vehicles.filter((v) => v.overLimit).length ?? 0
  return (
    <Dialog title={`작업지시 · ${label}`} onClose={onClose} wide footer={
      <>
        <button type="button" className="btn" disabled={page === 0} onClick={() => setPage(page - 1)}>이전</button>
        <span>{page + 1} / {pages}</span>
        <button type="button" className="btn" disabled={page >= pages - 1} onClick={() => setPage(page + 1)}>다음</button>
      </>
    }>
      {!data ? <Loading error={error} onRetry={reload} /> : (
        <>
          {over > 0 && <div className="notice error">22:00 넘김 {over}대 · 잔업이 필요해요</div>}
          <table className="table">
            <thead><tr><th className="num">순번</th><th>차량 번호</th><th>차종</th><th>옵션</th><th>투입</th><th>예상 완료</th></tr></thead>
            <tbody>
              {data.vehicles.slice(page * PAGE, page * PAGE + PAGE).map((v) => (
                <tr key={v.vehicleId} className={v.overLimit ? 'failed' : ''}>
                  <td className="num">{v.releaseSeq}</td><td className="mono">{v.vehicleId}</td><td>차종 {v.model}</td><td>{optionText(v.options)}</td><td>{v.releaseAt}</td>
                  <td className={v.overLimit ? 'bad-text' : ''}>{v.plannedCompleteAt}{v.overLimit && ' · 22:00 넘김'}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </>
      )}
    </Dialog>
  )
}
