import { useMemo } from 'react'
import { cellName } from './api/strategy.js'
import { comparePlan, flattenActuals } from './planCompare.js'
import { useApi } from './useApi.js'

// 비교 결과를 글로 바꾸는 말. 통계(실행 하나)와 목적별 비교 화면이 같이 쓴다.
export const STAGE = { INBOUND: '투입', TRIM: '의장', MRG: '샤시 메리지', FLEX: '유연', FINAL: '파이널', INSP: '검사' }
export const cellText = (id) => `${STAGE[id.split('-')[0]] ?? ''} ${cellName(id)}`
export const clock = (t) => { const m = 360 + Math.floor(t / 60); return `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}` }
export const hours = (sec) => { const m = Math.round(sec / 60); return `${Math.floor(m / 60)}시간 ${m % 60}분` }
export const signed = (sec) => `${sec < 0 ? '−' : '+'}${(Math.abs(sec) / 60).toFixed(1)}분`
export const lateText = (l) => `${l.vehicleId} · ${(Math.abs(l.diffSec) / 60).toFixed(1)}분 ${l.diffSec > 0 ? '늦게' : '일찍'} ${l.at === 'in' ? '들어감' : '나옴'}`
export const PART = {
  work: () => '작업 시간 (지나간 차가 달라짐)',
  setup: () => '셋업 (차종 바꾸는 준비)',
  inout: (p) => `${cellText(p.cellId)} · 들어가고 나오는 시간`,
  move: (p) => `이동 · ${STAGE[p.from] ?? p.from} → ${STAGE[p.to] ?? p.to}`,
  wait: () => '셀 앞에서 더 기다림',
  release: () => '빈 AGV가 돌아와 다음 차를 실을 때까지',
  unknown: () => '이유를 못 찾은 시간',
}
export function changeText(c) {
  if (c.kind === 'release') return `투입 순서 · ${c.vehicleId} (예상 ${c.planVehicleId ?? '없음'})`
  if (c.kind === 'cell') return `${c.vehicleId} · ${c.planCellId ? `${cellName(c.planCellId)} 대신 ` : ''}${cellName(c.cellId)}로 감`
  return `${cellName(c.cellId)} 순서 · ${c.vehicleId} (예상 ${c.planVehicleId ?? '없음'})`
}

/** 실행 하나의 예상·실제 사건을 불러와 비교한다 */
export function usePlanCompare(run) {
  const plan = useApi(`/runs/${run.runId}/plan-events`)
  const actual = useApi(`/runs/${run.runId}/actuals`)
  const done = run.status === 'COMPLETED'
  const c = useMemo(() => plan.data && actual.data && comparePlan(plan.data.events ?? [], flattenActuals(actual.data), done), [plan.data, actual.data, done])
  return { c, error: plan.error ?? actual.error, reload: () => { plan.reload(); actual.reload() } }
}
