import { useState } from 'react'
import { optionText, shortDate } from '../format.js'
import { useApi } from '../useApi.js'
import { Dialog, Loading } from './ui.jsx'

const PAGE = 12

// 작업 대상(주문 풀): 그날 생산계획 줄을 차 한 대씩 펼친 목록, 12대씩.
// 새 전략 계약에서는 투입 순서·시각을 Unreal이 정하므로 여기엔 계획 순서만 보인다.
export default function WorkOrdersDialog({ planDate, label, onClose }) {
  const { data, error, reload } = useApi(`/production-plans/${planDate}`)
  const [page, setPage] = useState(0)
  // 차량 번호 = 계획 번호-NN (예림과 합의)
  const vehicles = (data?.items ?? []).flatMap((l) => Array.from({ length: l.qty }, (_, k) => ({ ...l, vehicleId: `${l.lineId}-${String(k + 1).padStart(2, '0')}` })))
  const n = vehicles.length
  const pages = Math.max(1, Math.ceil(n / PAGE))
  return (
    <Dialog title={`작업 대상${label ? ` · ${label}` : ''}`} note="투입 순서·시각은 Unreal이 전략으로 정해요" onClose={onClose} wide footer={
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
          <thead><tr><th className="num">순번</th><th>차량 번호</th><th>차종</th><th>옵션</th><th>납기</th></tr></thead>
          <tbody>
            {vehicles.slice(page * PAGE, page * PAGE + PAGE).map((v, i) => (
              <tr key={v.vehicleId}>
                <td className="num">{page * PAGE + i + 1}</td><td>{v.vehicleId}</td><td>{v.model}</td><td>{optionText(v.options)}</td>
                <td>{v.dueDate ? shortDate(v.dueDate) : '-'}{v.dueAt ? ` ${v.dueAt.slice(11, 16)}` : ''}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </Dialog>
  )
}
