import { useState } from 'react'
import { PLAN_DATE } from '../api/client.js'
import { dueText, minText } from '../format.js'
import { Dialog, Loading } from './ui.jsx'

// 납기를 모두 지키는 안이 없을 때 꼭 지킬 주문을 고른다. 고른 주문이 먼저 들어가게 모든 안을 다시 계산한다
export default function RequiredDialog({ plan, row, required, busy, error, onApply, onClose }) {
  const [picked, setPicked] = useState(required)
  const toggle = (id) => setPicked(picked.includes(id) ? picked.filter((x) => x !== id) : [...picked, id])
  const late = Object.fromEntries(row.late.map((l) => [l.lineId, l]))
  const impossible = (row.required?.items ?? []).filter((i) => i.status === 'PROVEN_IMPOSSIBLE').map((i) => i.orderId)
  return (
    <Dialog title="꼭 지킬 주문 고르기" note={`${picked.length}건 고름`} wide onClose={() => !busy && onClose()} footer={
      <>
        <button type="button" className="btn" onClick={() => setPicked([])} disabled={busy || !picked.length}>모두 풀기</button>
        <span className="spacer" />
        <button type="button" className="btn" onClick={onClose} disabled={busy}>취소</button>
        <button type="button" className="btn primary" onClick={() => onApply(picked)} disabled={busy || String([...picked].sort()) === String([...required].sort())}>{busy ? '계산 중…' : '다시 계산'}</button>
      </>
    }>
      <p className="muted small">고른 주문을 먼저 투입해요. 다른 주문은 더 늦어질 수 있어요.</p>
      {error && <div className="notice error">계산 실패: {error.message}</div>}
      {!plan.data ? <Loading error={plan.error} onRetry={plan.reload} /> : (
        <div className="table-wrap">
          <table className="table roomy">
            <thead><tr><th aria-label="고르기" /><th>계획 번호</th><th>차종</th><th className="num">수량</th><th>납기</th><th>지금 결과 · {row.label}</th></tr></thead>
            <tbody>
              {plan.data.items.map((l) => (
                <tr key={l.lineId}>
                  <td><input type="checkbox" id={`req-${l.lineId}`} checked={picked.includes(l.lineId)} disabled={busy} onChange={() => toggle(l.lineId)} /></td>
                  <td className="strong"><label htmlFor={`req-${l.lineId}`}>{l.lineId}</label></td>
                  <td>차종 {l.model}</td>
                  <td className="num">{l.qty}</td>
                  <td>{dueText(l, PLAN_DATE)}</td>
                  <td className={late[l.lineId] ? 'bad-text' : 'muted'}>{late[l.lineId] ? `${late[l.lineId].vehicles}대 · 최대 ${minText(late[l.lineId].maxLateSec)} 늦음${impossible.includes(l.lineId) ? ' · 작업 시간만으로도 넘겨요' : ''}` : '납기 안에 끝나요'}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}
    </Dialog>
  )
}
