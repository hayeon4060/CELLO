import { isWaiting, limitOf } from '../switchLoading.js'

const STEPS = ['sending', 'waiting', 'frame']
const WAITING = { A: 'Unreal 켜는 중', B: '새 안 받는 중', C: '운영 시작 중' }
const SLOW = { A: '평소보다 늦음 · PC 부하 확인', B: 'Unreal 실행 확인 필요', C: 'Unreal 실행 확인 필요' }

// Unreal 영상 위를 덮는 전환 로딩. 상태는 switchLoading.js
export default function SwitchLoading({ loading: s, onRetry, onReconnect, onClose }) {
  if (!s) return null
  if (!isWaiting(s)) {
    const lost = s.phase === 'novideo'
    return (
      <div className="switch-cover">
        <div className="switch-card" role="alert">
          <b className={lost ? 'warn-text' : 'bad-text'}>{lost ? '실행 중 · 영상 연결 안 됨' : s.text}</b>
          {s.late && <span className="small muted">{SLOW[s.path]}</span>}
          <div className="row-gap">
            {lost && <button type="button" className="btn primary" onClick={onReconnect}>영상 다시 연결</button>}
            {!lost && s.retry && onRetry && <button type="button" className="btn primary" onClick={onRetry}>다시 시도</button>}
            <button type="button" className="btn" onClick={onClose}>닫기</button>
          </div>
        </div>
      </div>
    )
  }
  const slow = s.phase !== 'sending' && s.waited >= limitOf(s).slow
  return (
    <div className="switch-cover">
      <div className="switch-card" role="status">
        <span className="spin switch-spin" aria-hidden="true" />
        <b>{{ sending: 'Unreal에 보내는 중', waiting: WAITING[s.path], frame: '화면 불러오는 중' }[s.phase]}</b>
        <div className="switch-steps" aria-hidden="true">{STEPS.map((p, i) => <i key={p} className={i <= STEPS.indexOf(s.phase) ? 'on' : ''} />)}</div>
        {slow && <span className="small warn-text">{s.phase === 'frame' ? '영상 지연 중' : SLOW[s.path]}</span>}
        {s.warn && <span className="small warn-text">{s.warn}</span>}
      </div>
    </div>
  )
}
