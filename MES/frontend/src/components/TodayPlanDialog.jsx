import { useState } from 'react'
import { api, PLAN_DATE } from '../api/client.js'
import { dueText, optionText, shortDate } from '../format.js'
import { Dialog, Loading } from './ui.jsx'

// 스케줄이 계산하는 재료: ERP가 보낸 오늘 계획. 받은 시각과 다시 받기도 여기에 있다
export default function TodayPlanDialog({ plan, onClose }) {
  const { data, error, reload } = plan
  const [busy, setBusy] = useState(false)
  const [message, setMessage] = useState(null)
  async function receive() {
    setBusy(true)
    setMessage(null)
    try {
      const r = await api('/production-plans/import', { method: 'POST', body: { planDate: PLAN_DATE } })
      setMessage({ text: `ERP에서 ${r.lines}건 · ${r.vehicles}대를 받았어요${r.errors.length ? ` (오류 ${r.errors.length}건)` : ''}. 내용이 바뀌었으면 "계산하기"를 다시 눌러 주세요.` })
      reload()
    } catch (e) {
      setMessage({ bad: true, text: `다시 받기 실패: ${e.message}` })
    } finally {
      setBusy(false)
    }
  }
  return (
    <Dialog title={`오늘 계획 · ${shortDate(PLAN_DATE)}`} note={data && `${data.total.lines}건 · ${data.total.vehicles}대`} onClose={onClose} wide footer={
      <>
        <span className="muted small" title="매일 00:00에 자동으로 받아요">{data && `ERP에서 ${shortDate(data.receivedAt)} ${data.receivedAt.slice(11, 16)}에 받았어요`}</span>
        <button type="button" className="btn small" onClick={receive} disabled={busy}>{busy ? '받는 중…' : '다시 받기'}</button>
        <span className="spacer" />
        <button type="button" className="btn" onClick={onClose}>닫기</button>
      </>
    }>
      {message && <div className={`notice ${message.bad ? 'error' : ''}`} role="status">{message.text}</div>}
      {data ? (
        <div className="plans table-wrap">
          <table className="table roomy">
            <thead><tr><th>계획 번호</th><th>차종</th><th>옵션</th><th className="num">수량</th><th>납기</th></tr></thead>
            <tbody>
              {data.items.map((l) => (
                <tr key={l.lineId}>
                  <td className="strong">{l.lineId}</td>
                  <td>차종 {l.model}</td>
                  <td>{optionText(l.options)}</td>
                  <td className="num">{l.prevQty != null && l.prevQty !== l.qty ? <span className="warn-text" title="ERP가 수량을 바꿔 보냈어요">{l.prevQty}→</span> : null}{l.qty}</td>
                  <td className={l.dueDate === PLAN_DATE ? '' : 'muted'}>{dueText(l, PLAN_DATE)}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      ) : error?.status === 404 ? <div className="notice">아직 오늘 계획이 없어요. "다시 받기"를 누르면 ERP에서 받아요.</div> : <Loading error={error} onRetry={reload} />}
    </Dialog>
  )
}
