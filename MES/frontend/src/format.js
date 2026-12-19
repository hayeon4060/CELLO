export const OPTION_LABEL = { ADAS: 'ADAS', SUNROOF: '선루프', SEAT: '시트' }
export const optionText = (options) => (options?.length ? options.map((o) => OPTION_LABEL[o] ?? o).join(' · ') : '—')
export const minText = (sec) => `${sec < 0 ? '−' : ''}${Math.round(Math.abs(sec) / 60)}분`
export const shortDate = (iso) => `${Number(iso.slice(5, 7))}/${Number(iso.slice(8, 10))}`
export const toMin = (hhmm) => Number(hhmm.slice(0, 2)) * 60 + Number(hhmm.slice(3, 5))
export const LINE_STATUS = { PLANNED: '계획됨', IN_PRODUCTION: '생산 중', DONE: '완료' }
export const OBJ = {
  FIFO: { short: 'FIFO', color: '#64748b' },
  MAKESPAN: { short: '생산', color: '#2563eb' },
  SLACK: { short: '납기', color: '#0d9488' },
  SETUP: { short: '전환', color: '#d97706' },
  BALANCE: { short: '균형', color: '#9333ea' },
}
export const CELL_COLOR = { TR: '#2563eb', CM: '#f59e0b', FX: '#16a34a', FN: '#9333ea', IN: '#dc2626' }
// 막대 그래프용 연한 색(셀 종류별)
export const CELL_TINT = { TR: '#93c5fd', CM: '#fcd34d', FX: '#86efac', FN: '#d8b4fe', IN: '#fca5a5' }
// 셀 안쪽 색 = 상태(목업 범례 4개). 앞에 차가 기다리면 "앞에 대기"로 본다.
export const CELL_STATE = {
  WORKING: { label: '작업 중', color: '#ffffff' }, QUEUED: { label: '앞에 대기', color: '#fef3c7' },
  BLOCKED: { label: '블로킹(막힘)', color: '#fecaca' }, IDLE: { label: '유휴(쉼)', color: '#e2e8f0' },
}
export const cellLook = (c) => (c.state === 'BLOCKED' ? 'BLOCKED' : c.state === 'IDLE' ? 'IDLE' : c.queue > 0 ? 'QUEUED' : 'WORKING')
