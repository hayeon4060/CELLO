// 배포는 운영 계획 확정일 뿐 미리보기 실행이 아니다. 실제 미리보기를 만들거나 돌리는 동안에만 영상을 붙인다.
// loading = 전환 로딩 상태. 실패·영상 없음 안내와 다시 시도 버튼도 영상 위에 뜨므로, 닫을 때까지(null) 영상 칸을 남긴다.
export const shouldShowSchedulePreview = ({ running, launching, loading }) => Boolean(running || launching || loading)

/** 목적 하나를 대표할 실행: 가장 최근에 끝까지 돈 것 → 가장 최근 것. 다시 돌려도 새 실행이 끝날 때까지 지난 결과가 남는다 */
export function pickRun(runs, strategyId) {
  const mine = (runs ?? []).filter((r) => r.deployment.strategyId === strategyId)
  return mine.find((r) => r.status === 'COMPLETED') ?? mine[0]
}

/** 리셋 뒤에 만든 실행만. 실행 번호는 날짜와 순번이라 글자 순서가 곧 만든 순서다 */
export const afterReset = (runs, resetId) => runs.filter((r) => r.runId > resetId)
