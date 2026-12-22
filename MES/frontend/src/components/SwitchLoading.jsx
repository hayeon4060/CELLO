import { isWaiting, limitOf } from '../switchLoading.js'

const STEPS = ['sending', 'waiting', 'frame']
const WAITING = { A: 'Unreal을 켜고 있어요', B: 'Unreal이 새 안을 받고 있어요', C: 'Unreal이 운영을 시작하고 있어요' }
const SLOW = { A: '평소보다 늦어요. PC에서 다른 무거운 작업이 도는지 봐 주세요', B: '따로 켠 Unreal이 켜져 있는지 봐 주세요', C: '따로 켠 Unreal이 켜져 있는지 봐 주세요' }

// Unreal 영상 위를 덮는 전환 로딩. 상태는 switchLoading.js
export default function SwitchLoading({ loading: s, onRetry, onReconnect, onClose }) {
  if (!s) return null
  if (!isWaiting(s)) {
    const lost = s.phase === 'novideo'
    return (
      <div className="switch-cover">
        <div className="switch-card" role="alert">
          <b className={lost ? 'warn-text' : 'bad-text'}>{lost ? '실행 중이지만 영상이 연결되지 않았어요' : s.text}</b>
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
        <b>{{ sending: 'Unreal에 안을 보내고 있어요', waiting: WAITING[s.path], frame: '화면을 불러오고 있어요' }[s.phase]}</b>
        <div className="switch-steps" aria-hidden="true">{STEPS.map((p, i) => <i key={p} className={i <= STEPS.indexOf(s.phase) ? 'on' : ''} />)}</div>
        {slow && <span className="small warn-text">{s.phase === 'frame' ? '영상이 조금 늦어요. 곧 보여요' : SLOW[s.path]}</span>}
        {s.warn && <span className="small warn-text">{s.warn}</span>}
      </div>
    </div>
  )
}
