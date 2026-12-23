// 배포는 운영 계획 확정일 뿐 미리보기 실행이 아니다. 실제 미리보기를 만들거나 돌리는 동안에만 영상을 붙인다.
// loading = 전환 로딩 상태. 실패·영상 없음 안내와 다시 시도 버튼도 영상 위에 뜨므로, 닫을 때까지(null) 영상 칸을 남긴다.
export const shouldShowSchedulePreview = ({ running, launching, loading }) => Boolean(running || launching || loading)
