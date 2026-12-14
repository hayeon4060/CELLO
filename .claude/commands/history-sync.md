---
description: history/ 의 미동기화 커밋 기록을 Confluence 개발기록 페이지와 Jira에 올린다
allowed-tools: Bash, Read, Edit, Glob, Grep, mcp__atlassian__getAccessibleAtlassianResources, mcp__atlassian__atlassianUserInfo, mcp__atlassian__searchConfluence, mcp__atlassian__getConfluenceContent, mcp__atlassian__createConfluenceContent, mcp__atlassian__updateConfluenceContent, mcp__atlassian__createJiraIssue, mcp__atlassian__getJiraIssue, mcp__atlassian__searchJiraIssuesUsingJql, mcp__atlassian__addOrEditJiraIssueComment
---

`history/` 에 쌓인 커밋 기록 중 아직 올리지 않은 것을 Confluence와 Jira에 반영한다.

인자(선택): `$ARGUMENTS` — 비어 있으면 미동기화 전체. `--confluence-only` / `--jira-only` /
특정 파일 경로 / 커밋 short hash 를 지정할 수 있다.

## 순서

1. 설정 읽기: `cat history/sync-config.json`.
   - Atlassian MCP 도구를 쓸 수 없으면 **여기서 중단**하고, 로컬 기록은 이미 있으니 MCP 연결 후
     다시 실행하면 된다고 알린다. 파일은 수정하지 않는다.
   - `cloudId`가 비어 있으면 `getAccessibleAtlassianResources`로 한 번 조회해서 쓰고, 사용한 값을
     `history/sync-config.json`에 채워 넣는다.
   - `spaceKey`(Confluence) 또는 `projectKey`(Jira)가 비어 있으면 그 대상은 건너뛰고 사용자에게
     설정이 필요하다고 알린다. 추측해서 아무 공간/프로젝트에 쓰지 않는다.

2. 대상 찾기:
   `grep -rl "confluence_synced: false\|jira_synced: false" history --include=*.md --exclude=README.md`
   `confluence_synced: skipped`(문서 커밋)는 Confluence 대상이 아니다. Jira만 남아 있으면 Jira만 처리한다.
   파일을 날짜(파일명) 오름차순으로 처리한다. 대상이 없으면 "올릴 기록 없음"으로 끝낸다.
   한 번에 20건을 넘으면 오래된 것부터 20건만 처리하고 남은 수를 알린다.

3. Confluence (`confluence.enabled` 且 `confluence_synced: false`):
   - 올리는 곳은 `parentPageId`가 가리키는 **개발기록 페이지**(`07. 개발기록`)의 하위다.
     `04. 개발`과 그 분야별 페이지는 사람이 쓰는 곳이므로 **절대 건드리지 않는다.**
   - 날짜별 페이지 제목은 `dailyPageTitleFormat`의 `{date}`를 기록의 날짜로 치환해서 만든다.
     `searchConfluence`로 같은 제목 페이지를 찾아
     - 있으면 `getConfluenceContent`(detail=full, html)로 본문을 받아 **기존 내용을 보존한 채**
       해당 분야 섹션에 끼워 넣고 `updateConfluenceContent`(snapshotToken 사용) 한다.
     - 없으면 `parentPageId` 하위에 `createConfluenceContent`로 만든다.
   - **분야별로 묶는다.** 페이지 구성:
     - `<h2>` = 기록의 `area` 값. `areas.order` 순서대로 배치하고, 해당 분야 기록이 없으면
       그 `<h2>`는 만들지 않는다. 새 분야가 나오면 순서에 맞는 자리에 `<h2>`를 끼워 넣는다.
     - 분야 섹션 안에서 커밋 1건 = `<h3><커밋 subject></h3>` + 표(작업 시각 / 작성자 / 브랜치 /
       커밋 해시 / 분류 / Jira 키) + 작업 내용 + 변경 파일 표. 내용은 기록 파일에서 그대로 옮긴다.
     - 같은 날 같은 분야의 커밋은 시각 오름차순.
   - 기록의 `area` 값을 그대로 쓴다. 다시 분류하거나 바꾸지 않는다
     (분류는 커밋 시점에 Git 훅이 이미 정했다).
   - 같은 커밋 해시 섹션이 이미 페이지에 있으면 중복 추가하지 않고 synced로만 표시한다.
   - 본문 첫 줄에 "자동 생성 문서이니 직접 수정하지 말 것" 안내 패널을 둔다(새로 만들 때만).

4. Jira (`jira.enabled` 且 `jira_synced: false`) — **이미 있는 이슈에만 붙인다. 새 이슈는 만들지 않는다.**
   `mode`가 `existing-only`가 아니면 그 값을 모르는 것이므로 Jira를 건너뛰고 사용자에게 알린다.
   - **붙일 이슈 정하기**
     1. 기록의 `jira_keys`에 키가 있으면 그 이슈들. (사람이 커밋 메시지에 적은 것이 항상 우선)
     2. 없으면 기록의 `area` 값으로 `areaIssues`에서 찾는다. 값이 빈 문자열이면(예: `기타`)
        Jira를 건너뛰고 `jira_synced`를 `skipped`로 적는다.
     3. 둘 다 없으면 건너뛴다. **이슈를 새로 만들거나, 만들지 물어보지 않는다.**
   - **붙이는 방법** (`commentWhenKeyFound`)
     - `dailyDigest: true`(기본): 같은 날 + 같은 이슈의 커밋은 **댓글 1개에 모은다.**
       `listJiraIssueComments`로 그 이슈에서 `CELLO 개발 로그 <날짜>`로 시작하는 댓글을 찾아
       - 있으면 그 댓글에 줄을 추가해 `addOrEditJiraIssueComment`로 수정한다.
       - 없으면 새로 만든다.
       댓글 형식:
       ```
       CELLO 개발 로그 2026-12-14 · 개발 로그 2026-12-14 (Confluence 링크)
       - 17:09 a1b2c3d feat(sim): 이벤트 기반 시뮬레이션 클럭 추가 — hongci9999 (3 files, +120/-4)
       - 18:22 e4f5g6h fix(sim): 클럭 드리프트 보정 — hongci9999 (1 file, +8/-2)
       ```
     - `dailyDigest: false`: 커밋 1건 = 댓글 1개.
   - 같은 커밋 해시가 이미 그 댓글에 있으면 다시 넣지 않는다(재실행 안전).
   - 존재하지 않는 이슈 키는 건너뛰고 보고한다. 비슷한 이슈를 찾아 대신 붙이지 않는다.

5. 기록 파일 갱신: 성공한 항목만 프런트매터를 고친다.
   `confluence_synced: true` / `confluence_url: <페이지 URL>` /
   `jira_synced: true` / `jira_issue: <붙인 이슈 키>`,
   그리고 "## 동기화 상태" 목록도 같은 내용으로 바꾼다. 실패한 항목은 `false`로 남겨 다음 실행에서
   다시 시도되게 하고, 실패 이유를 사용자에게 보고한다.

6. 갱신된 기록 파일을 커밋한다: `docs(history): 동기화 상태 갱신 (<n>건)`.
   main 브랜치면 커밋하지 말고 사용자에게 알린다.

## 규칙

- Confluence/Jira에 쓰는 내용은 `history/` 기록 파일에서만 가져온다. 없는 내용을 추측해 채우지 않는다.
- 커밋 메시지·PR에 AI 서명을 넣지 않는다(AGENTS.md).
- 한 커밋은 Confluence 1섹션 + Jira 1댓글까지. 재실행해도 중복 생성되지 않아야 한다.
- 마지막에 처리 결과를 표로 보고한다: 커밋 / Confluence / Jira / 비고.
