import { CELL_COLOR } from '../format.js'

const TOP = [['TR1', 13], ['TR2', 23], ['CM1', 33], ['FX1', 43], ['FX2', 53], ['FN1', 63], ['IN1', 73]]
const BOTTOM = [['TR3', 13], ['CM2', 33], ['FX3', 43], ['FN2', 63], ['IN2', 73]]

// shortcut: Unreal Pixel Streaming 자리. 유성님 접속 정보(CELLO-161)가 오면 Epic 프론트 라이브러리로 바꾼다(CELLO-33).
export default function StreamView({ children, seed = 0 }) {
  const cells = [...TOP.map(([c, x]) => [c, x, 14]), ...BOTTOM.map(([c, x]) => [c, x, 62])]
  return (
    <div className="stream">
      <div className="stream-map" aria-hidden="true">
        <span className="lane in">INBOUND</span>
        <span className="lane out">OUTBOUND</span>
        {cells.map(([code, x, y], i) => (
          <div key={code} className="cell-box" style={{ left: `${x}%`, top: `${y}%`, borderColor: CELL_COLOR[code.slice(0, 2)], background: (i + seed) % 5 === 0 ? '#fef3c7' : '#fff' }}>{code}</div>
        ))}
      </div>
      <span className="stream-badge">Unreal 영상 자리 (Pixel Streaming 연결 전)</span>
      {children}
    </div>
  )
}
