const OPTION_LABEL = { ADAS: 'ADAS', SUNROOF: '선루프', SEAT: '시트' }
export const optionText = (options) => (options?.length ? options.map((o) => OPTION_LABEL[o] ?? o).join(' · ') : '—')
export const minText = (sec) => `${sec < 0 ? '−' : ''}${Math.round(Math.abs(sec) / 60)}분`
export const shortDate = (iso) => `${Number(iso.slice(5, 7))}/${Number(iso.slice(8, 10))}`
// 납기. 시각이 없으면 그날 22:00이다
export const dueText = (line, today) => `${line.dueDate === today ? '오늘' : shortDate(line.dueDate)} ${line.dueAt ? line.dueAt.slice(11, 16) : '22:00'}`
export const hm = (min) => `${String(Math.floor(min / 60)).padStart(2, '0')}:${String(min % 60).padStart(2, '0')}`
export const toMin = (hhmm) => Number(hhmm.slice(0, 2)) * 60 + Number(hhmm.slice(3, 5))
export const shortCell = (id) => id.replace('-0', '') // CM-01 → CM1
// 배포한 사람과 시각
export const byWho = (d) => (d.method === 'AUTO' ? `${d.deployedAt.slice(11, 16)} 자동 배포` : `${d.deployedBy} ${d.deployedAt.slice(11, 16)}`)
export const LINE_STATUS = { PLANNED: '계획됨', IN_PRODUCTION: '생산 중', STOPPED: '중지', DONE: '완료' }
export const GOAL_SHORT = { FIFO: 'FIFO', MAKESPAN: '생산', SLACK: '납기', SETUP: '전환', BALANCE: '균형' }
export const CELL_COLOR = { TR: '#2563eb', CM: '#f59e0b', FX: '#16a34a', FN: '#9333ea', IN: '#dc2626' }
// 셀 안쪽 색 = 상태(목업 범례 4개). 앞에 차가 기다리면 "앞에 대기"로 본다.
export const CELL_STATE = {
  WORKING: { label: '작업 중', color: '#ffffff' }, QUEUED: { label: '앞에 대기', color: '#fef3c7' },
  BLOCKED: { label: '블로킹(막힘)', color: '#fecaca' }, IDLE: { label: '유휴(쉼)', color: '#e2e8f0' },
}
export const cellLook = (c) => (c.state === 'BLOCKED' ? 'BLOCKED' : c.state === 'IDLE' ? 'IDLE' : c.queue > 0 ? 'QUEUED' : 'WORKING')
