import { CELL_COLOR, CELL_STATE, cellLook } from '../format.js'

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

// shortcut: Unreal Pixel Streaming 자리. 유성님 접속 정보(CELLO-161)가 오면 Epic 프론트 라이브러리로 바꾼다(CELLO-33).
// cells = { TR1: { state, queue, vehicleId } } 를 주면 셀 안쪽 색으로 상태를 보여 준다. onCellClick이 있으면 셀을 누를 수 있다.
export default function StreamView({ children, cells, onCellClick, empty }) {
  let n = 0
  const cellOf = (code) => {
    if (empty) return { state: 'IDLE', queue: 0, vehicleId: null }
    if (cells) return cells[code]
    const v = SAMPLE[n++]
    return { state: v ? 'WORKING' : 'IDLE', queue: code === 'CM1' || code === 'IN2' ? 1 : 0, vehicleId: v }
  }
  return (
    <div className="stream">
      <div className="floor-wrap" aria-hidden={!onCellClick}>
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
      </div>
      <span className="stream-badge">Unreal 영상 자리 · Pixel Streaming 연결 전</span>
      {children}
    </div>
  )
}
