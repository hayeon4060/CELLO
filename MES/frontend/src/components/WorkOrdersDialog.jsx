import { useState } from 'react'
import { optionText } from '../format.js'
import { useApi } from '../useApi.js'
import { Dialog, Loading } from './ui.jsx'

const PAGE = 12

// 작업지시 보기: 투입 순서 전체, 12대씩
export default function WorkOrdersDialog({ scheduleId, label, onClose }) {
  const { data, error, reload } = useApi(`/schedules/${scheduleId}`)
  const [page, setPage] = useState(0)
  const n = data?.vehicles.length ?? 0
  const pages = Math.max(1, Math.ceil(n / PAGE))
  return (
    <Dialog title={`작업지시 · ${label}`} note="셀 배정: 대기 → 셋업 → 거리" onClose={onClose} wide footer={
      <>
        <button type="button" className="btn small" disabled={page === 0} onClick={() => setPage(page - 1)} aria-label="이전 12대">‹</button>
        <span className="small">{n ? `${page * PAGE + 1}–${Math.min(n, (page + 1) * PAGE)}` : 0} / {n}대</span>
        <button type="button" className="btn small" disabled={page >= pages - 1} onClick={() => setPage(page + 1)} aria-label="다음 12대">›</button>
        <span className="spacer" />
        <button type="button" className="btn" onClick={onClose}>닫기</button>
      </>
    }>
      {!data ? <Loading error={error} onRetry={reload} /> : (
        <table className="table roomy">
          <thead><tr><th className="num">순번</th><th>차량 번호</th><th>차종</th><th>옵션</th><th>투입 시각</th><th className="num">예상 완료</th></tr></thead>
          <tbody>
            {data.vehicles.slice(page * PAGE, page * PAGE + PAGE).map((v) => (
              <tr key={v.vehicleId}>
                <td className="num">{v.releaseSeq}</td><td>{v.vehicleId}</td><td>{v.model}</td><td>{optionText(v.options)}</td><td>D1 {v.releaseAt}</td>
                <td className={`num ${v.overLimit ? 'bad-text' : ''}`}>{v.plannedCompleteAt}{v.overLimit && ' (넘김)'}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </Dialog>
  )
}
