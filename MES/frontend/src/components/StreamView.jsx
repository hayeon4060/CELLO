import { useEffect, useRef, useState } from 'react'
import { CELL_COLOR, CELL_STATE, cellLook } from '../format.js'
import { setStreamPlayer } from '../stream.js'

// 시그널링 서버의 플레이어 주소(예: ws://시연PC:80). 없으면 영상 없이 공장 그림만 보여 준다.
const PS_URL = import.meta.env.VITE_PS_URL

// 공장 그림: 유성님 5열 맵을 흉내 낸 자리. 위 7칸, 아래 7칸(빈 증설 자리 2개) + 수리 구역.
const TOP = [['TR1', 17], ['TR2', 27.5], ['CM1', 38], ['FX1', 48.5], ['FX2', 59], ['FN1', 69.5], ['IN1', 80]]
const BOTTOM = [['TR3', 16], ['EMPTY', 27], ['CM2', 38], ['FX3', 49], ['EMPTY', 60], ['FN2', 71], ['IN2', 82]]
const AGVS = [20, 31, 42, 54, 63, 76, 88]
// 셀 정보가 없을 때(스케줄 미리보기) 보여 줄 견본
const SAMPLE = ['SO-24121503-03', 'SO-24121504-02', 'SO-24121505-01', 'SO-24121506-03', null, 'SO-24121508-01', null, 'SO-24121510-02', 'SO-24121501-01', 'SO-24121502-03', 'SO-24121503-02', 'SO-24121504-01']

function Cell({ code, x, y, cell, onClick }) {
  if (code === 'EMPTY') return <div className="f-empty" style={{ left: `${x}%`, top: `${y}%` }}>EMPTY</div>
  const look = cell ? cellLook(cell) : 'WORKING'
  const style = { left: `${x}%`, top: `${y}%`, borderColor: CELL_COLOR[code.slice(0, 2)], background: CELL_STATE[look].color }
  const body = <><b>{code}</b><small>{cell?.vehicleId ?? '비어 있음'}</small></>
  return onClick
    ? <button type="button" className="f-cell" style={style} onClick={() => onClick(code)} aria-label={`${code} 셀 상세`}>{body}</button>
    : <div className="f-cell" style={style}>{body}</div>
}

// Unreal 영상(Pixel Streaming 2, UE 5.8). VITE_PS_URL이 있으면 Epic 공식 라이브러리로 붙고, 영상이 뜨기 전·끊긴 동안은 공장 그림을 보여 준다.
// cells = { TR1: { state, queue, vehicleId } } 를 주면 그림의 셀 안쪽 색으로 상태를 보여 준다. onCellClick이 있으면 셀을 누를 수 있다.
export default function StreamView({ children, cells, onCellClick, empty }) {
  const videoRef = useRef(null)
  const [video, setVideo] = useState(PS_URL ? 'connecting' : 'off')
  useEffect(() => {
    if (!PS_URL) return undefined
    let ps = null
    let alive = true
    // 라이브러리가 커서 영상 주소가 있을 때만 불러온다
    import('@epicgames-ps/lib-pixelstreamingfrontend-ue5.8').then(({ Config, PixelStreaming }) => {
      if (!alive) return
      const config = new Config({ useUrlParams: false, initialSettings: { ss: PS_URL, AutoConnect: true, AutoPlayVideo: true, StartVideoMuted: true, HoveringMouse: true, MatchViewportRes: true } })
      ps = new PixelStreaming(config, { videoElementParent: videoRef.current })
      ps.addEventListener('videoInitialized', () => { setVideo('on'); setStreamPlayer(ps) })
      ps.addEventListener('webRtcDisconnected', () => { setVideo('lost'); setStreamPlayer(null) })
      ps.addEventListener('webRtcFailed', () => setVideo('lost'))
    }, () => alive && setVideo('lost'))
    return () => {
      alive = false
      setStreamPlayer(null)
      ps?.disconnect()
    }
  }, [])

  let n = 0
  const cellOf = (code) => {
    if (empty) return { state: 'IDLE', queue: 0, vehicleId: null }
    if (cells) return cells[code]
    const v = SAMPLE[n++]
    return { state: v ? 'WORKING' : 'IDLE', queue: code === 'CM1' || code === 'IN2' ? 1 : 0, vehicleId: v }
  }
  return (
    <div className="stream">
      {PS_URL && <div ref={videoRef} className={`ps-video ${video === 'on' ? 'on' : ''}`} aria-label="Unreal 가상 공장 영상" />}
      {video !== 'on' && <div className="floor-wrap" aria-hidden={!onCellClick}>
        <div className="floor">
          {TOP.map(([c, x]) => <Cell key={c} code={c} x={x} y={5} cell={cellOf(c)} onClick={onCellClick} />)}
          <div className="f-lane" />
          {!empty && AGVS.map((x) => <span key={x} className="f-agv" style={{ left: `${x}%` }} />)}
          <div className="f-zone in">INBOUND</div>
          <div className="f-zone out">OUTBOUND</div>
          <div className="f-return" />
          {BOTTOM.map(([c, x], i) => <Cell key={`${c}${i}`} code={c} x={x} y={53} cell={c === 'EMPTY' ? null : cellOf(c)} onClick={onCellClick} />)}
          <div className="f-zone repair">REPAIR</div>
          <div className="f-zone charging">AGV CHARGING</div>
          <div className="f-zone kitting">PARTS KITTING</div>
        </div>
      </div>}
      {video !== 'on' && <span className="stream-badge">{{ off: 'Unreal 영상 자리 · Pixel Streaming 주소 없음', connecting: 'Unreal 영상 연결 중…', lost: 'Unreal 영상 연결 안 됨 · 시연 PC와 시그널링 서버를 확인하세요' }[video]}</span>}
      {children}
    </div>
  )
}
