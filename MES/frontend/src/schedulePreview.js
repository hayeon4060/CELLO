// 배포는 운영 계획 확정일 뿐 미리보기 실행이 아니다. 실제 미리보기를 만들거나 돌리는 동안에만 영상을 붙인다.
// loading = 전환 로딩 상태. 실패·영상 없음 안내와 다시 시도 버튼도 영상 위에 뜨므로, 닫을 때까지(null) 영상 칸을 남긴다.
// silent = Unreal 연결이 끊김. 도는 것으로 남은 옛 실행이 있어도 움직이는 것처럼 보이지 않게 한다.
export const shouldShowSchedulePreview = ({ running, launching, loading, silent }) => Boolean((running && !silent) || launching || loading)

/** 안을 눌렀을 때 할 일: run = Unreal로 돌린다, select = 고르기만 한다, null = 그대로 둔다(보내는 중이거나 이미 그 안이 돈다) */
export function clickPlan({ strategyId, status, onVideo, running, starting, needCalc, silent, operating }) {
  if (starting) return null
  if (!onVideo || needCalc || silent || operating || status === 'INVALID') return 'select'
  return running?.deployment.strategyId === strategyId ? null : 'run'
}

/** 목적 하나를 대표할 실행: 가장 최근에 끝까지 돈 것 → 가장 최근 것. 다시 돌려도 새 실행이 끝날 때까지 지난 결과가 남는다 */
export function pickRun(runs, strategyId) {
  const mine = (runs ?? []).filter((r) => r.deployment.strategyId === strategyId)
  return mine.find((r) => r.status === 'COMPLETED') ?? mine[0]
}

/** 리셋 뒤에 만든 실행만. 실행 번호는 날짜와 순번이라 글자 순서가 곧 만든 순서다 */
export const afterReset = (runs, resetId) => runs.filter((r) => r.runId > resetId)
