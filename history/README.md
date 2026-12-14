# history — 커밋 작업 기록

커밋할 때마다 `Scripts/githooks/post-commit` 훅이 이 폴더에 기록 파일 1개를 만든다.
1커밋 = 1파일이라 여러 사람이 동시에 작업해도 머지 충돌이 나지 않는다.

```
history/2026-12/2026-12-12_143015_a1b2c3d_feat-sim.md
```

각 파일에는 작업 시각, 작성자, 브랜치, 커밋 해시, **개발 분야**, 작업 내용(커밋 본문),
변경된 파일 목록(+/- 줄 수)이 들어간다.

## 개발 분야 분류

커밋은 기록되는 순간 `04. 개발`의 네 분야 중 하나로 분류되고, 어디에도 속하지 않으면 `기타`가 된다.

| area | 분류되는 기준 (scope / 경로) |
|---|---|
| `1. 맵 제작` | scope `map` `level` `world` `layout` `env` `light` `nav` / `Content/Maps` `Content/Levels` `*.umap` `Source/CELLO/Map*` |
| `2. 자동차 · 자재 · 셀 제작` | scope `asset` `mesh` `vehicle` `cell` `material` `anim` / `Content/Vehicles` `Content/Cells` `Content/Meshes` `Content/Materials` 등 `Content/` 전반 |
| `3. 최적화 로직 · 언리얼 UI` | scope `sim` `kpi` `logistics` `agv` `opt` `ui` `umg` `core` `data` / 그 외 `Source/CELLO/` |
| `4. 웹 개발 · 언리얼 연동` | scope `web` `api` `bridge` `net` `server` `dashboard` / `Web/` `Source/CELLO/Web*` `Source/CELLO/Api*` |
| `기타` | 위에 안 걸리는 전부 — 문서, 리포지토리 설정, 빌드 스크립트 |

우선순위는 **커밋 본문 지정 > scope > 변경 파일 경로 > 기타**다. 자동 분류가 틀렸을 때는 커밋 본문에
한 줄 적어 지정한다.

```
feat(sim): 셀 배치에 맞춰 경로 재계산

분야: 맵 제작
```

## 설치 (클론 후 1회)

```
powershell -ExecutionPolicy Bypass -File Scripts\install-git-hooks.ps1
```

## Confluence / Jira 동기화

훅은 로컬 문서만 만든다. Confluence 페이지 작성과 Jira 등록은 Atlassian MCP가 필요하므로
Claude Code에서 아래를 실행한다.

```
/history-sync
```

- 아직 올리지 않은 기록(`confluence_synced: false` / `jira_synced: false`)만 찾아서 처리한다.
- **언제 올라가나**: 올릴 게 생기면 바로. 커밋 직후 `Scripts/history/sync-due.sh`가 알리고,
  Claude Code가 묻지 않고 올린다. 임계치는 없다 — 기록은 날짜별 페이지 **하나**에 이어 붙어서
  문서 수가 늘지 않기 때문이다.
- **올라가지 않는 것**: `docs` 커밋. 기록될 때 `confluence_synced: skipped`로 적혀 대상에서 빠진다.
  개발 로그에 문서 수정이 섞이면 읽기 어려워져서다. 로컬 기록은 똑같이 남는다.
  문서 커밋도 Confluence에 올리고 싶으면 그 기록 파일의 `confluence_synced`를 `false`로 바꾸면 된다.
- Confluence: `07. 개발기록` 하위의 날짜별 페이지에 **분야별로 묶어** 섹션을 추가한다.
  (`04. 개발`의 분야별 페이지는 사람이 쓰는 곳이라 건드리지 않는다.)
- Jira: **이미 있는 이슈에만 붙는다. 새 이슈는 만들지 않고, 만들지 물어보지도 않는다.**
  - 커밋 메시지에 이슈 키(`CELLO-12`)가 있으면 그 이슈에 붙는다.
  - 없으면 개발 분야에 해당하는 에픽에 붙는다.

    | 개발 분야 | 붙는 이슈 |
    |---|---|
    | 1. 맵 제작 | CELLO-2 |
    | 2. 자동차 · 자재 · 셀 제작 | CELLO-3 |
    | 3. 최적화 로직 · 언리얼 UI | CELLO-4 |
    | 4. 웹 개발 · 언리얼 연동 | CELLO-5 |
    | 기타 | 없음 → Jira 생략 |

  - 같은 날 같은 이슈의 커밋은 **댓글 1개에 모인다**(`dailyDigest`). 커밋마다 댓글이 달리지 않는다.

대상 공간/프로젝트는 `history/sync-config.json`에서 설정한다. Atlassian MCP가 연결되어 있지 않으면
`/history-sync`는 아무것도 올리지 않고 그 사실만 알려준다.
