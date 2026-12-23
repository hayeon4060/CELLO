import { useCallback, useEffect, useRef, useState, useSyncExternalStore } from 'react'
import { CELL_COLOR, CELL_STATE, cellLook } from '../format.js'
import { isCameraLocked, isTopView, moveStreamCamera, onCameraLock, onTopView, readStreamMessage, sendFps, setStreamPlayer } from '../stream.js'

// 시그널링 서버의 플레이어 주소(예: ws://시연PC:80). 없으면 영상 없이 공장 그림만 보여 준다.
const PS_URL = import.meta.env.VITE_PS_URL

// 공장 그림: 유성님 5열 맵을 흉내 낸 자리. 위 7칸, 아래 7칸(빈 증설 자리 2개) + 수리 구역.
const TOP = [['TR1', 17], ['TR2', 27.5], ['CM1', 38], ['FX1', 48.5], ['FX2', 59], ['FN1', 69.5], ['IN1', 80]]
const BOTTOM = [['TR3', 16], ['EMPTY', 27], ['CM2', 38], ['FX3', 49], ['EMPTY', 60], ['FN2', 71], ['IN2', 82]]
const X = { IN: 7, OUT: 95, ...Object.fromEntries([...TOP, ...BOTTOM]) }
// 움직이는 AGV의 가로 자리: 떠난 곳과 갈 곳 사이를 간 만큼
const agvLeft = ({ from, to, progress }) => { const at = (id) => X[id?.replace('-0', '')] ?? 50; return at(from) + (at(to) - at(from)) * progress }
const IDLE = { state: 'IDLE', queue: 0, vehicleId: null }

function Cell({ code, x, y, cell, onClick }) {
  if (code === 'EMPTY') return <div className="f-empty" style={{ left: `${x}%`, top: `${y}%` }}>EMPTY</div>
  const look = cell ? cellLook(cell) : 'WORKING'
  const style = { left: `${x}%`, top: `${y}%`, borderColor: CELL_COLOR[code.slice(0, 2)], background: CELL_STATE[look].color }
  const body = <><b>{code}</b><small>{cell?.vehicleId ?? '비어 있음'}</small></>
  return onClick
    ? <button type="button" className="f-cell" style={style} onClick={() => onClick(code)} aria-label={`${code} 셀 상세`}>{body}</button>
    : <div className="f-cell" style={style}>{body}</div>
}

// 영상 위에서 자유 시점을 움직인다: 왼쪽 끌기 = 둘러보기, 오른쪽·가운데 끌기(또는 Shift+끌기) = 이동, 휠 = 확대·축소,
// 마우스를 영상에 올린 채 WASD = 앞뒤좌우, Q·E = 아래·위. 움직임은 모아서 30 ms마다 한 번 보낸다.
// 위에서 보기를 보는 중이면 어느 단추로 끌든 옆으로 움직이고, 휠과 Q·E는 확대·축소다.
// 돌려주는 값: 눌린 키(pressed)와, 조작 패널이 키를 누르고 떼는 함수(press)
function useFreeCamera(ref, on) {
  const keysRef = useRef(new Set())
  const [pressed, setPressed] = useState('')
  const press = useCallback((key, down) => {
    if (down) keysRef.current.add(key)
    else keysRef.current.delete(key)
    setPressed([...keysRef.current].join(''))
  }, [])
  useEffect(() => {
    const el = ref.current
    if (!on || !el) return undefined
    const sum = { forward: 0, right: 0, up: 0, yaw: 0, pitch: 0 }
    const pan = { x: 0, y: 0, zoom: 0 } // 위에서 보기일 때 쓰는 값
    const keys = keysRef.current
    // 패널 위에 있을 때도 키보드가 되게 영상과 그 위 상자를 함께 본다
    const area = el.parentElement
    let drag = null
    let hover = false
    const flush = () => {
      const step = 0.03
      const axis = (plus, minus) => (keys.has(plus) ? step : 0) - (keys.has(minus) ? step : 0)
      sum.forward += axis('W', 'S')
      sum.right += axis('D', 'A')
      sum.up += axis('E', 'Q')
      pan.x += axis('D', 'A') / 2
      pan.y += axis('W', 'S') / 2
      pan.zoom += axis('Q', 'E')
      if (![...Object.values(sum), ...Object.values(pan)].some((v) => v !== 0)) return
      moveStreamCamera({ ...sum }, { ...pan })
      for (const o of [sum, pan]) Object.keys(o).forEach((k) => { o[k] = 0 })
    }
    const timer = setInterval(flush, 30)
    const down = (e) => {
      drag = { x: e.clientX, y: e.clientY, pan: e.button !== 0 || e.shiftKey }
      el.setPointerCapture(e.pointerId)
      e.preventDefault()
    }
    const move = (e) => {
      if (!drag) return
      const dx = e.clientX - drag.x
      const dy = e.clientY - drag.y
      drag.x = e.clientX
      drag.y = e.clientY
      // 영상은 칸보다 크거나 작게 그려질 수 있어 영상 크기로 나눈다. 잡은 곳이 손을 그대로 따라온다
      const view = el.querySelector('video') ?? el
      pan.x -= dx / view.clientWidth
      pan.y += dy / view.clientHeight
      if (drag.pan) {
        // 잡고 끄는 느낌: 오른쪽으로 끌면 장면이 오른쪽으로 온다
        sum.right -= (dx / el.clientWidth) * 1.4
        sum.up += (dy / el.clientHeight) * 0.8
      } else {
        sum.yaw += dx * 0.18
        sum.pitch -= dy * 0.18
      }
    }
    const up = () => { drag = null }
    const wheel = (e) => {
      e.preventDefault()
      const zoom = e.deltaY < 0 ? 0.12 : -0.12
      sum.forward += zoom
      pan.zoom += zoom
    }
    const menu = (e) => e.preventDefault()
    const enter = () => { hover = true }
    const release = () => { keys.clear(); setPressed('') }
    const leave = () => { hover = false; release() }
    const typing = (e) => ['INPUT', 'TEXTAREA', 'SELECT'].includes(e.target?.tagName)
    // e.key는 한글 입력 중이면 'ㅈ'이 되어서 글쇠 자리(e.code)로 본다
    const letter = (e) => /^Key([WASDQE])$/.exec(e.code)?.[1]
    const keyDown = (e) => { if (hover && !typing(e) && !e.ctrlKey && !e.metaKey && letter(e)) press(letter(e), true) }
    const keyUp = (e) => { if (letter(e)) press(letter(e), false) }
    el.addEventListener('pointerdown', down)
    el.addEventListener('pointermove', move)
    el.addEventListener('pointerup', up)
    el.addEventListener('pointercancel', up)
    el.addEventListener('wheel', wheel, { passive: false })
    el.addEventListener('contextmenu', menu)
    area.addEventListener('pointerenter', enter)
    area.addEventListener('pointerleave', leave)
    window.addEventListener('keydown', keyDown)
    window.addEventListener('keyup', keyUp)
    window.addEventListener('blur', release)
    return () => {
      clearInterval(timer)
      release()
      el.removeEventListener('pointerdown', down)
      el.removeEventListener('pointermove', move)
      el.removeEventListener('pointerup', up)
      el.removeEventListener('pointercancel', up)
      el.removeEventListener('wheel', wheel)
      el.removeEventListener('contextmenu', menu)
      area.removeEventListener('pointerenter', enter)
      area.removeEventListener('pointerleave', leave)
      window.removeEventListener('keydown', keyDown)
      window.removeEventListener('keyup', keyUp)
      window.removeEventListener('blur', release)
    }
  }, [ref, on, press])
  return [pressed, press]
}

// 영상 위 조작 패널. 키보드로 누르면 같은 키가 눌려 보이고, 마우스·터치로 누르고 있어도 움직인다.
const PAD = [['Q', '아래'], ['W', '앞'], ['E', '위'], ['A', '왼쪽'], ['S', '뒤'], ['D', '오른쪽']]
const TOP_PAD = [['Q', '확대'], ['W', '위'], ['E', '축소'], ['A', '왼쪽'], ['S', '아래'], ['D', '오른쪽']]
function CameraPad({ pressed, press }) {
  const locked = useSyncExternalStore(onCameraLock, isCameraLocked)
  const top = useSyncExternalStore(onTopView, isTopView)
  return (
    <div className={`overlay cam-pad ${locked ? 'locked' : ''}`} role="group" aria-label="시점 조작">
      <div className="cam-keys">
        {(top ? TOP_PAD : PAD).map(([key, label]) => (
          <button type="button" key={key} className={`keycap ${!locked && pressed.includes(key) ? 'on' : ''}`} disabled={locked} aria-label={`시점 이동: ${label} (${key})`}
            onPointerDown={(e) => { e.currentTarget.setPointerCapture(e.pointerId); press(key, true) }}
            onLostPointerCapture={() => press(key, false)}
            onKeyDown={(e) => { if (e.key === 'Enter' || e.key === ' ') press(key, true) }}
            onKeyUp={(e) => { if (e.key === 'Enter' || e.key === ' ') press(key, false) }}
            onBlur={() => press(key, false)}
            onContextMenu={(e) => e.preventDefault()}><b>{key}</b><small>{label}</small></button>
        ))}
      </div>
      <span className="cam-hint">{locked ? '🔒 1200×부터 천장 고정' : top ? '끌기 이동 · 휠 확대' : '끌기 회전 · 휠 확대'}</span>
    </div>
  )
}

// Unreal 영상(Pixel Streaming 2, UE 5.8). VITE_PS_URL이 있으면 Epic 공식 라이브러리로 붙고, 영상이 뜨기 전·끊긴 동안은 공장 그림을 보여 준다.
// cells = { TR1: { state, queue, vehicleId } } 를 주면 그림의 셀 안쪽 색으로 상태를 보여 준다. onCellClick이 있으면 셀을 누를 수 있다.
// record = 저장된 기록을 그림으로 보여 주는 중. 영상에는 붙지 않는다(스케줄에서 돌리는 Unreal이 섞이지 않게).
// onFrame을 주면 그 뒤에 새로 그려진 첫 영상 장면에서 한 번 부른다(영상 주소가 없으면 바로).
export default function StreamView({ children, cells, agvs, record, onCellClick, onFrame }) {
  const videoRef = useRef(null)
  const [player, setVideo] = useState(PS_URL ? 'connecting' : 'off')
  const video = record ? 'record' : player
  useEffect(() => {
    if (!PS_URL || record) return undefined
    let ps = null
    let alive = true
    // 라이브러리가 커서 영상 주소가 있을 때만 불러온다
    import('@epicgames-ps/lib-pixelstreamingfrontend-ue5.8').then(({ Config, PixelStreaming }) => {
      if (!alive) return
      // MatchViewportRes를 켜면 보는 창이 둘 이상일 때 서로 해상도를 바꿔 대다 Unreal이 그래픽 메모리 부족으로 꺼진다
      const config = new Config({ useUrlParams: false, initialSettings: { ss: PS_URL, AutoConnect: true, AutoPlayVideo: true, StartVideoMuted: true, HoveringMouse: true, MatchViewportRes: false,
        MaxReconnectAttempts: 999, // 기본값 3은 12초쯤 찾다 포기하는데, Unreal은 켜지고 30초 넘게 걸려 영상을 내보낸다
        // 마우스·키보드를 Unreal에 그대로 넘기지 않는다. 시점 조작은 useFreeCamera가 명령(camera.move)으로 보낸다.
        KeyboardInput: false, MouseInput: false, TouchInput: false, GamepadInput: false } })
      ps = new PixelStreaming(config, { videoElementParent: videoRef.current })
      ps.addEventListener('videoInitialized', () => { setVideo('on'); setStreamPlayer(ps) })
      ps.addResponseEventListener('cello', readStreamMessage)
      // 붙을 때 라이브러리가 Unreal의 처음 프레임 값을 되돌려 보내므로, 그 뒤에 우리 값을 다시 보낸다
      ps.addEventListener('initialSettings', () => setTimeout(sendFps))
      ps.addEventListener('webRtcDisconnected', () => { setVideo('lost'); setStreamPlayer(null) })
      ps.addEventListener('webRtcFailed', () => setVideo('lost'))
    }, () => alive && setVideo('lost'))
    return () => {
      alive = false
      setStreamPlayer(null)
      ps?.disconnect()
      setVideo('connecting')
    }
  }, [record])

  useEffect(() => {
    if (!onFrame) return undefined
    if (!PS_URL) return void onFrame()
    const el = video === 'on' && videoRef.current.querySelector('video')
    if (!el) return undefined
    const id = el.requestVideoFrameCallback(() => onFrame())
    return () => el.cancelVideoFrameCallback(id)
  }, [video, onFrame])

  const locked = useSyncExternalStore(onCameraLock, isCameraLocked)
  const [pressed, press] = useFreeCamera(videoRef, video === 'on')

  // 셀 정보가 없으면(스케줄 미리보기, 운영 전) 빈 공장을 보여 준다
  const cellOf = (code) => (cells ? cells[code] : IDLE)
  return (
    <div className="stream">
      {PS_URL && !record && <div ref={videoRef} className={`ps-video ${video === 'on' ? 'on' : ''} ${locked ? 'locked' : ''}`} aria-label="Unreal 가상 공장 영상" />}
      {video !== 'on' && <div className="floor-wrap" aria-hidden={!onCellClick}>
        <div className="floor">
          {TOP.map(([c, x]) => <Cell key={c} code={c} x={x} y={5} cell={cellOf(c)} onClick={onCellClick} />)}
          <div className="f-lane" />
          {agvs?.map((a) => <span key={a.agvId} className={`f-agv ${a.vehicleId ? '' : 'empty'}`} style={{ left: `${agvLeft(a)}%` }} title={`${a.agvId} · ${a.vehicleId ?? '빈 차로 복귀'}`} />)}
          <div className="f-zone in">INBOUND</div>
          <div className="f-zone out">OUTBOUND</div>
          <div className="f-return" />
          {BOTTOM.map(([c, x], i) => <Cell key={`${c}${i}`} code={c} x={x} y={53} cell={c === 'EMPTY' ? null : cellOf(c)} onClick={onCellClick} />)}
          <div className="f-zone repair">REPAIR</div>
          <div className="f-zone charging">AGV CHARGING</div>
          <div className="f-zone kitting">PARTS KITTING</div>
        </div>
      </div>}
      {video !== 'on' && <span className="stream-badge">{{ record, off: 'Unreal 영상 없음', connecting: 'Unreal 영상 연결 중…', lost: 'Unreal 영상 연결 안 됨' }[video]}</span>}
      {!record && <CameraPad pressed={pressed} press={press} />}
      {children}
    </div>
  )
}
