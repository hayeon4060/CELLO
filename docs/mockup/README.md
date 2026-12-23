# MES 화면 목업 (소스)

- 전체 목업 기준은 **v0.8**이다. 단, `Main.dc.html`의 운영 현황 셀 집계(작업·전환·막힘·대기)는 CELLO-27과 화면설계서 v0.11을 반영했다. 나머지 화면은 화면설계서 v0.9~v0.11보다 오래된 부분이 있다.
- 기존 미리보기: https://claude.ai/artifact/FxeNUTuXvmg83AWnNKR44X (화면 6개, 샘플 데이터). 외부 미리보기와 `docs/images/03/` 캡처는 소스 수정이 자동 반영되지 않으므로 문구가 다르면 이 폴더의 소스를 기준으로 한다.
- 이 폴더는 목업 원본 파일이다. Claude 디자인 캔버스 형식(`*.dc.html` + `canvas.json`)이라 브라우저에서 바로 열면 화면이 나오지 않는다. 화면 모양은 `docs/images/03/` 캡처와 `docs/03_페이지별_기능_명세서.md`에서 본다.
- 목업을 고치면 이 폴더와 설계서(docs/03), 캡처를 같은 커밋으로 올린다. 버전은 설계서 변경 이력과 같다.

| 파일 | 화면 |
|---|---|
| Login.dc.html | 0 로그인 |
| Main.dc.html | 1 대시보드 · 운영 현황 |
| Orders.dc.html | 2 생산계획 |
| Schedule.dc.html | 3 스케줄 최적화 |
| Stats.dc.html | 4 통계·리포트 |
| Master.dc.html | 5 기준정보 |
