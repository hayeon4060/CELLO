import { useEffect, useState, useSyncExternalStore } from 'react'
import { isCameraLocked, onCameraLock, onFreeCamera, sendStreamCommand } from '../stream.js'

// Unreal 카메라 프리셋 이름(PR 34): overview · inbound · cells · outbound · top(지붕을 빼고 위에서)
// [이름, 버튼 글자, 좁은 줄에 쓰는 짧은 글자]
const CAMERA = [['overview', '공장 전체', '전체'], ['inbound', '입고', '입고'], ['cells', '셀 구역', '셀'], ['outbound', '출고', '출고'], ['top', '위에서 보기', '천장'], ['free', '자유 시점', '자유']]
const LOCK_HELP = '1200×에서는 천장 시점으로 고정돼요. 배속을 낮추면 바꿀 수 있어요'
const FREE_HELP = '영상 위에서 끌기 = 둘러보기 · 오른쪽 끌기 = 이동 · 휠 = 확대 · WASD·QE = 이동'

// 시점 버튼 줄. fast = 화면이 아는 배속이 1200 이상, short = 영상 밖 한 줄에 넣는 작은 모양
export default function CameraBar({ fast, short }) {
  const sentFast = useSyncExternalStore(onCameraLock, isCameraLocked)
  const locked = fast || sentFast
  const [chosen, setView] = useState('overview')
  // 1200배속이면 위에서 보기로 고정하고, 배속을 낮춰도 그 시점에 머문다.
  if (locked && chosen !== 'top') setView('top')
  const view = locked ? 'top' : chosen
  const [note, setNote] = useState('')
  const send = (name) => {
    if (locked) return
    setView(name)
    const sent = name === 'free' ? sendStreamCommand('camera.free') : sendStreamCommand('camera.preset', { name })
    setNote(sent ? '' : '영상이 연결되면 시점이 바뀌어요')
  }
  // 영상 위에서 끌면 Unreal이 자유 시점으로 바뀐다. 버튼 표시도 맞춘다.
  useEffect(() => onFreeCamera(() => { if (!locked) setView('free') }), [locked])
  if (short) return (
    <div className={`ctl ${locked ? 'locked' : ''}`} role="toolbar" aria-label="3D 카메라 시점" title={locked ? LOCK_HELP : note || undefined}>
      <span className="muted">시점</span>
      {CAMERA.map(([name, label, small]) => <button type="button" key={name} className={view === name ? 'on' : ''} aria-pressed={view === name} aria-label={label} title={locked ? LOCK_HELP : name === 'free' ? FREE_HELP : label} onClick={() => send(name)} disabled={locked}>{small}</button>)}
      {locked && <em>🔒 1200× 고정</em>}
    </div>
  )
  return (
    <div className="overlay camera-bar" role="toolbar" aria-label="3D 카메라 시점">
      <span className="muted small">3D 카메라 시점</span>
      {CAMERA.map(([name, label]) => <button type="button" key={name} className={`btn small ${view === name ? 'primary' : ''}`} aria-pressed={view === name} onClick={() => send(name)} disabled={locked} title={name === 'free' ? FREE_HELP : undefined}>{label}</button>)}
      {locked && <span className="muted small">🔒 {LOCK_HELP}</span>}
      {note && <span className="warn-text small" role="status">{note}</span>}
    </div>
  )
}
