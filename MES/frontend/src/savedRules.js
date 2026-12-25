// 목표를 처음 추가할 때 넣는 값. 추가하지 않은 목표는 계산에 보내지 않는다(docs/CELLO_MES_GOALS_CONTRACT.md)
export const DEFAULT_LIMITS = { latestCompleteAt: '21:30', minSlackMin: 60, maxSetupCount: 25, maxCellUtilSpreadPct: 10 }
// 목적 옆에 놓는 목표 하나. 목표는 모든 안에 함께 적용한다. step = −/+ 한 번에 바뀌는 양. sign/unit = 목업 표기(≤ 21:30, ≥ 60분)
export const GOALS = [
  { key: 'MAKESPAN', label: '생산성 최대', limit: 'latestCompleteAt', text: '완료 마지노선', sign: '≤', step: 10, unit: '' },
  { key: 'SLACK', label: '납기 여유 최대', limit: 'minSlackMin', text: '최소 여유', sign: '≥', step: 10, unit: '분' },
  { key: 'SETUP', label: '공정 전환 최소', limit: 'maxSetupCount', text: '전환 횟수', sign: '≤', step: 1, unit: '회' },
  { key: 'BALANCE', label: '자원 부하 균형', limit: 'maxCellUtilSpreadPct', text: '가동률 편차', sign: '≤', step: 1, unit: '%p' },
]

// "조건 기억하기": 스케줄에서 고른 목적·한도·규칙 버전을 다음에 열 때도 쓴다. 공장 전체에 하나만 DB에 저장한다(/api/schedule-rules).
/** 저장된 값에서 지금 화면이 아는 것만 고른다. 쓸 수 없으면 null */
export function readRules(data) {
  const objectives = GOALS.map((g) => g.key).filter((k) => data?.objectives?.includes(k))
  if (!objectives.length) return null
  const limits = Object.fromEntries(Object.entries(DEFAULT_LIMITS).filter(([k, v]) => typeof data.limits?.[k] === typeof v).map(([k]) => [k, data.limits[k]]))
  return { objectives, limits, ruleVersion: data.ruleVersion ?? null }
}
