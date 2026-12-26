# MES 화면 목업 (소스)

- 기준은 화면설계서(docs/03) **v0.14**다. 실제 웹 화면을 샘플 모드(생산일 12/15, 60대)로 띄워 그대로 옮긴 것이라 글자와 배치가 웹과 같다. Unreal 영상 자리에는 공장 도면이 나온다.
- 미리보기: https://claude.ai/artifact/FxeNUTuXvmg83AWnNKR44X (화면 16개, 샘플 데이터). 메뉴와 탭, 주요 버튼을 누르면 해당 화면으로 넘어간다.
- 이 폴더는 목업 원본 파일이다. Claude 디자인 캔버스 형식(`*.dc.html` + `canvas.json`)이라 브라우저에서 바로 열면 화면이 나오지 않는다. 화면 모양은 `docs/images/03/` 그림에서 본다.
- 웹 화면이 바뀌면 이 폴더와 설계서(docs/03), 그림을 같은 커밋으로 올리고 미리보기도 다시 올린다.

| 파일 | 화면 |
|---|---|
| Login.dc.html | 0 로그인 |
| Main.dc.html | 1 대시보드 · 공장 화면 |
| MainBoard.dc.html | 1-1 대시보드 · 생산 현황 |
| MainReady.dc.html | 1-2 대시보드 · 운영 시작 대기 |
| Schedule.dc.html | 2 스케줄 최적화 · Unreal |
| ScheduleFirst.dc.html | 2-1 스케줄 최적화 · 조건 |
| SchedulePlan.dc.html | 2-2 스케줄 최적화 · 오늘 계획 |
| ScheduleRequired.dc.html | 2-3 스케줄 최적화 · 꼭 지킬 주문 |
| ScheduleFolded.dc.html | 2-4 스케줄 최적화 · 접은 화면 |
| ScheduleCompare.dc.html | 2-5 스케줄 최적화 · 결과 비교 |
| ScheduleDeploy.dc.html | 2-6 스케줄 최적화 · 배포 승인 |
| Stats.dc.html | 3 통계·리포트 · 어디서 달라졌나 |
| StatsKpi.dc.html | 3-1 통계·리포트 · 예상과 실제 KPI |
| StatsSummary.dc.html | 3-2 통계·리포트 · 가동률·정확도 |
| Master.dc.html | 4 기준정보 |
| MasterEdit.dc.html | 4-1 기준정보 · 편집 중 |
