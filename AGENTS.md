# CELLO — rules for humans and AI agents

Digital twin for automotive production-plan simulation.

Unreal Engine **5.8.4** C++ project, 5-person team. Every AI tool (Claude Code, Cursor, Codex, Copilot …) must follow this file.
Repo: Git + Git LFS on Azure DevOps — `https://dev.azure.com/varion1/CELLO/_git/CELLO`.

## 클론 후 1회 설정 — 빠뜨리지 말 것
저장소를 처음 받았거나 "초기 설정"을 요청받으면 **반드시** 실행한다. 이게 빠지면 커밋해도 작업 기록이
남지 않고, Git LFS 훅도 돌지 않는다.

```
powershell -ExecutionPolicy Bypass -File Scripts\install-git-hooks.ps1
```

확인: `git config --get core.hooksPath` 가 `Scripts/githooks` 를 출력하면 된다.
이미 설정돼 있으면 다시 실행해도 무해하다.

## Layout
- `Source/CELLO/` — primary module (C++).
- `Config/` — `Default*.ini` project settings (text, merge-friendly).
- `Scripts/` — 저장소 공용 Git 훅(`githooks/`)과 보조 스크립트.
- `history/` — 커밋별 작업 기록(훅이 자동 생성, 1커밋 = 1파일).
- `Content/` — assets (`.uasset` / `.umap`, in Git LFS). **바이너리 파일을 직접 쓰거나 복사·생성·수정하지 않는다.**
  에디터(unreal-mcp)를 통한 생성은 아래 "AI가 레벨·에셋을 만들 때"의 범위 안에서만 허용한다.
  폴더 구조와 네이밍은 `Content/README.md`.
- Not in git: `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/`, `*.sln` (see `.gitignore`).

## Build — run after every C++ change and fix all errors before committing
The engine folder differs per machine: read it from registry `HKLM\SOFTWARE\EpicGames\Unreal Engine\5.8` → `InstalledDirectory`. Never write a machine-specific path into the repo.

```
<engine>\Engine\Build\BatchFiles\Build.bat CELLOEditor Win64 Development -Project="<repo>\CELLO.uproject" -WaitMutex
```
- Close the editor first, or Live Coding blocks the build.

## C++ rules
- Unreal coding standard: tabs, `F`/`U`/`A`/`S`/`E`/`I`/`T` prefixes, `b` prefix for bools, PascalCase.
- One class per `.h`/`.cpp` pair, placed side by side under `Source/CELLO/<System>/` (e.g. `Source/CELLO/Player/CELLOCharacter.h`).
- Expose to Blueprint (`UPROPERTY`/`UFUNCTION`) only when designers need it; prefer `BlueprintReadOnly` / `EditDefaultsOnly`.
- Raw `UObject*` members must be `UPROPERTY()` (or `TObjectPtr<>`), so GC tracks them.
- New module dependencies go in `Source/CELLO/CELLO.Build.cs`.
- Keep changes scoped to the task; don't reformat unrelated code.

## Commit messages
Format: **`<type>(<scope>): <subject>`** — scope optional, subject Korean or English, max 72 chars, no trailing period.

| type | use for |
|---|---|
| `feat` | new feature / new C++ class or system |
| `fix` | bug fix |
| `refactor` | code change with no behavior change |
| `perf` | performance improvement |
| `test` | tests / automation specs |
| `docs` | docs, comments, AGENTS.md / README |
| `build` | `*.Build.cs`, `*.Target.cs`, `.uproject`, plugins, engine upgrade |
| `config` | `Config/*.ini` changes |
| `asset` | `Content/` changes (`.uasset` / `.umap`) |
| `chore` | repo housekeeping (.gitignore, scripts, tooling) |
| `revert` | reverting an earlier commit |

- Scope = affected system name in lowercase, e.g. `sim`, `ui`, `data`, `core`.
- Breaking change: add `!` → `feat(data)!: 입력 포맷을 CSV에서 JSON으로 변경`.
- Body (optional, blank line after subject): explain **why**, not what.
- Link Azure Boards work items in the footer: `AB#123`.
- One logical change per commit; C++ and unrelated asset changes go in separate commits.
- **Never add AI attribution** — no `Co-Authored-By: Claude …`, no "Generated with …" lines, in commits or PRs.

Examples:
```
feat(sim): 이벤트 기반 시뮬레이션 클럭 추가
feat(kpi): 셀별 가동률과 병목 셀 산출
fix(logistics): AGV가 검사 셀 앞에서 대기열을 무시하는 문제 수정
build: UMG, Json 모듈 의존성 추가
asset(viz): 의장 셀 레이아웃 메시 교체
```

## Branches & PRs
- Never commit directly to `main`. Branch from latest `main`: `<type>/<short-name>` (e.g. `feat/sim-clock`, `fix/agv-queue`).
- PR title uses the same `<type>(<scope>): <subject>` format (it becomes the squash-merge commit).
- PR description: what changed, how it was tested (build passed? scenario run in PIE / headless? KPI results), work item `AB#123`.
- Before opening a PR: rebase on / merge latest `main`, build passes.

## 작업 기록 (history/) — 자동
클론 후 1회: `powershell -ExecutionPolicy Bypass -File Scripts\install-git-hooks.ps1`
(`core.hooksPath`를 `Scripts/githooks`로 설정한다. Git LFS 훅도 이 폴더에서 같이 실행된다.)

- 커밋하면 `post-commit` 훅이 `history/<YYYY-MM>/<날짜>_<시각>_<해시>_<type-scope>.md`를 만들고
  `docs(history): <해시> 작업 기록 추가` 커밋으로 함께 남긴다. 기록에는 작업 시각, 작성자, 브랜치,
  커밋 해시, 개발 분야, 작업 내용(커밋 본문), 변경 파일 목록(+/- 줄 수)이 들어간다.
- 기록될 때 `04. 개발`의 네 분야(`맵 제작` / `자동차·자재·셀 제작` / `최적화 로직·언리얼 UI` /
  `웹 개발·언리얼 연동`) 중 하나로 **먼저 분류**되고, 어디에도 속하지 않으면 `기타`가 된다.
  판정 순서는 커밋 본문 `분야: <이름>` 지정 > 커밋 scope > 변경 파일 경로 > 기타.
  기준 표는 `history/README.md`.
- 1커밋 = 1파일이라 여러 사람이 동시에 작업해도 머지 충돌이 없다. 기록 파일은 손으로 고치지 않는다.
- Confluence 정리와 Jira 반영은 Claude Code에서 `/history-sync`로 수행한다 (Atlassian MCP 필요).
  **올릴 게 있으면 묻지 말고 올린다.** 커밋 직후 훅(`Scripts/history/sync-due.sh`)이 알려주는데,
  그 알림을 받으면 사용자에게 확인을 구하지 말고 바로 `/history-sync`를 실행한다.
  임계치는 두지 않는다 — 기록은 날짜별 페이지 **하나**에 이어 붙으므로 문서 수가 늘지 않고,
  쌓아두면 올리는 걸 잊는다.
  - **`docs` 커밋은 Confluence에 올리지 않는다.** 기록 파일에 `confluence_synced: skipped`로
    적혀 대상에서 빠진다. 개발 로그에 문서 수정이 섞이면 읽기 어려워지기 때문이다.
    (로컬 `history/` 기록은 문서 커밋도 똑같이 남는다. Jira 이슈 키가 적혀 있으면 Jira에는 반영된다.)
  - 그 외 모든 커밋(`feat` `fix` `refactor` `perf` `asset` `config` `chore` `build` `test`)은 올라간다.
- Jira는 **이미 있는 이슈에만 붙는다** — 새 이슈를 만들지 않는다. 커밋 메시지에 이슈 키(`CELLO-12`)가
  있으면 그 이슈에, 없으면 개발 분야에 해당하는 에픽(맵 제작 `CELLO-2` / 자동차·자재·셀 `CELLO-3` /
  최적화 로직·UI `CELLO-4` / 웹 개발·연동 `CELLO-5`)에 붙는다. `기타`는 생략.
  같은 날 같은 이슈의 커밋은 댓글 1개로 모인다. 매핑은 `history/sync-config.json`의 `areaIssues`.
- 끄기: `git config cello.history.autocommit false`(문서만 생성) / `git config cello.history.enabled false`.

## Binary assets
- `.uasset` / `.umap` can't be merged. Announce in team chat before editing a map or shared asset; `git pull` before starting.
- Keep single pushes under 5 GB (Azure DevOps limit).

## 레벨 작업 — 1인 1파일
공장은 레벨 하나로 합쳐지지만, 한 `.umap`을 여럿이 건드리면 복구가 안 된다.
그래서 퍼시스턴트 레벨 `Content/Maps/L_Factory` 아래에 **스트리밍 서브레벨**을 두고 1인 1파일로 나눈다.

- `Content/Maps/Sub/L_Sub_*.umap` — 담당자만 연다. Levels 패널에서 자기 레벨을 Current Level로
  만들고 **Save Current Level**로 저장한다. `Ctrl+Shift+S`(전체 저장)는 남의 레벨까지 저장할 수 있다.
- `Content/Maps/L_Factory.umap`(퍼시스턴트) 수정, 서브레벨 추가·제거, 담당 변경은 팀 채팅에 먼저 공지.
- `Content/Maps/Dev/<이름>/` — 개인 실험 레벨. 리뷰 없이 커밋 가능, 남의 폴더는 건드리지 않는다.
- 레벨 작업은 시작 전 `git pull`, 끝나면 바로 커밋·푸시. 오래 쥐고 있을수록 충돌 위험이 커진다.
- 커밋 타입은 `asset`, scope는 `map` — 예: `asset(map): 셀 27개 1차 배치`. C++ 변경과 섞지 않는다.

## AI가 레벨·에셋을 만들 때
팀원이 AI(Claude Code, Cursor, Codex …)에게 "레벨 만들어줘"라고 요청하는 것을 전제로 한다.
**바이너리를 파일로 직접 만드는 것은 금지, 에디터를 통한 생성은 아래 범위 안에서 허용**이다.

### 해도 되는 것
- `unreal-mcp`로 **에디터를 조작해서** 만들고 저장한다. 에디터가 꺼져 있으면 작업하지 말고 사용자에게 알린다.
- 따로 말이 없으면 만드는 위치는 이 둘이다.
  - `Content/Maps/Dev/<요청한 사람>/` — 개인 작업 레벨
  - 그 사람이 담당한 `Content/Maps/Sub/L_Sub_*` — 담당은 `Content/Maps/Sub/README.md` 표 기준
- 분야 폴더(`Environment/` `Cells/` `Vehicles/` `Logistics/` `Materials/` `Textures/` `Blueprints/` `UI/`)에
  **새 에셋을 만드는 것**은 된다.
- 기본값은 **본인 것만** 건드리는 것이다. 다른 사람의 Dev 폴더·담당 서브레벨, 이미 있는 에셋을
  고치는 일은 **사용자가 그렇게 하겠다고 명시했을 때** 한다. 그때는 먼저
  "누구 담당 파일이고, 그 사람이 지금 열고 있으면 작업이 날아갈 수 있다"고 알리고 확인받은 뒤 진행한다.
  사용자가 지시하지 않았는데 알아서 남의 파일을 고치지 않는다.

### 하면 안 되는 것
- `.uasset` / `.umap`을 **에디터 밖에서** 쓰기·복사·이동·생성·수정. 파일이 깨지고 LFS 포인터가 꼬인다.
- `Content/Maps/L_Factory`(퍼시스턴트 레벨) 수정, 서브레벨 추가·제거, 스트리밍 설정 변경.
  → 사용자에게 "팀 채팅 공지 후 직접 하라"고 안내한다.
- 전체 저장(Save All). **자기 레벨만 Save Current Level**로 저장한다.

### 지킬 절차
- 작업 전 `git pull`이 됐는지 확인한다(안 됐으면 먼저 하라고 알린다).
- 저장 후 바로 커밋을 제안한다: `asset(map): <무엇을 했는지>`. C++ 변경과 섞지 않는다.
- 끝나면 **무엇을 어디에 만들었는지 경로로 보고**한다.
- 한 번에 여러 파일을 만들거나 지울 때는 먼저 목록을 보여주고 확인받는다.
