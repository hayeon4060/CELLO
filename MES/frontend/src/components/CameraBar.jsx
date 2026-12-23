import { useEffect, useState, useSyncExternalStore } from 'react'
import { isCameraLocked, lastView, onCameraLock, onFreeCamera, sendStreamCommand } from '../stream.js'

// Unreal 카메라 프리셋 이름(PR 34): overview · inbound · outbound · top(지붕을 빼고 위에서)
// [이름, 버튼 글자, 좁은 줄에 쓰는 짧은 글자]
const CAMERA = [['overview', '공장 전체', '전체'], ['inbound', '입고', '입고'], ['outbound', '출고', '출고'], ['top', '위에서 보기', '천장'], ['free', '자유 시점', '자유']]
const LOCK_HELP = '1200× 이상: 천장 고정'
const FREE_HELP = '끌기 회전 · 오른쪽 끌기 이동 · 휠 확대 · WASD·QE 이동'
const TOP_HELP = '끌기 이동 · 휠 확대 · WASD 이동 · 다시 누르면 처음 자리'
const helpOf = (name) => ({ free: FREE_HELP, top: TOP_HELP })[name]

// Unreal 화면 안 아래의 조작 줄: 시점 · (화면이 더 넣는 것, 예: 배속) · 전체 화면. fast = 화면이 아는 배속이 1200 이상
export default function CameraBar({ fast, full, onFull, children }) {
  const sentFast = useSyncExternalStore(onCameraLock, isCameraLocked)
  const locked = fast || sentFast
  const [chosen, setView] = useState(lastView)
  // 1200배속 이상이면 위에서 보기로 고정하고, 배속을 낮춰도 그 시점에 머문다.
  if (locked && chosen !== 'top') setView('top')
  const view = locked ? 'top' : chosen
  const [note, setNote] = useState('')
  const send = (name) => {
    if (locked) return
    setView(name)
    const sent = name === 'free' ? sendStreamCommand('camera.free') : sendStreamCommand('camera.preset', { name })
    setNote(sent ? '' : '영상 연결 필요')
  }
  // 영상 위에서 끌면 Unreal이 자유 시점으로 바뀐다. 버튼 표시도 맞춘다.
  useEffect(() => onFreeCamera(() => { if (!locked) setView('free') }), [locked])
  return (
    <div className="stream-bar">
    <div className={`ctl ${locked ? 'locked' : ''}`} role="toolbar" aria-label="3D 카메라 시점" title={locked ? LOCK_HELP : note || undefined}>
      <span className="muted">시점</span>
      {CAMERA.map(([name, label, small]) => <button type="button" key={name} className={view === name ? 'on' : ''} aria-pressed={view === name} aria-label={label} title={locked ? LOCK_HELP : helpOf(name) ?? label} onClick={() => send(name)} disabled={locked}>{small}</button>)}
      {locked && <em>🔒</em>}
    </div>
    {children}
    <div className="ctl"><button type="button" onClick={onFull} title={full ? 'Esc로 나가기' : undefined}>{full ? '✕ 닫기' : '⛶ 전체 화면'}</button></div>
    </div>
  )
}
