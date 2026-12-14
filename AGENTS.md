# CELLO — rules for humans and AI agents

Digital twin for automotive production-plan simulation.

Unreal Engine **5.8.4** C++ project, 5-person team. Every AI tool (Claude Code, Cursor, Codex, Copilot …) must follow this file.
Repo: Git + Git LFS on Azure DevOps — `https://dev.azure.com/varion1/CELLO/_git/CELLO`.

## Layout
- `UNREAL/Source/CELLO/` — primary module (C++).
- `UNREAL/Config/` — `Default*.ini` project settings (text, merge-friendly).
- `UNREAL/Content/` — assets (`.uasset` / `.umap`, in Git LFS). **바이너리 파일을 직접 쓰거나 복사·생성·수정하지 않는다.**
  에디터(unreal-mcp)를 통한 생성은 아래 "AI가 레벨·에셋을 만들 때"의 범위 안에서만 허용한다.
  폴더 구조와 네이밍은 `UNREAL/Content/README.md`.
- Not in git: `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/`, `*.sln` (see `.gitignore`).

## Build — run after every C++ change and fix all errors before committing
The engine folder differs per machine: read it from registry `HKLM\SOFTWARE\EpicGames\Unreal Engine\5.8` → `InstalledDirectory`. Never write a machine-specific path into the repo.

```
<engine>\Engine\Build\BatchFiles\Build.bat CELLOEditor Win64 Development -Project="<repo>\UNREAL\CELLO.uproject" -WaitMutex
```
- Close the editor first, or Live Coding blocks the build.

## C++ rules
- Unreal coding standard: tabs, `F`/`U`/`A`/`S`/`E`/`I`/`T` prefixes, `b` prefix for bools, PascalCase.
- One class per `.h`/`.cpp` pair, placed side by side under `UNREAL/Source/CELLO/<System>/` (e.g. `UNREAL/Source/CELLO/Player/CELLOCharacter.h`).
- Expose to Blueprint (`UPROPERTY`/`UFUNCTION`) only when designers need it; prefer `BlueprintReadOnly` / `EditDefaultsOnly`.
- Raw `UObject*` members must be `UPROPERTY()` (or `TObjectPtr<>`), so GC tracks them.
- New module dependencies go in `UNREAL/Source/CELLO/CELLO.Build.cs`.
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
| `config` | `UNREAL/Config/*.ini` changes |
| `asset` | `UNREAL/Content/` changes (`.uasset` / `.umap`) |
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

## Binary assets
- `.uasset` / `.umap` can't be merged. Announce in team chat before editing a map or shared asset; `git pull` before starting.
- Keep single pushes under 5 GB (Azure DevOps limit).

## 레벨 작업 — 1인 1파일
공장은 레벨 하나로 합쳐지지만, 한 `.umap`을 여럿이 건드리면 복구가 안 된다.
그래서 퍼시스턴트 레벨 `UNREAL/Content/Maps/L_Factory` 아래에 **스트리밍 서브레벨**을 두고 1인 1파일로 나눈다.

- `UNREAL/Content/Maps/Sub/L_Sub_*.umap` — 담당자만 연다. Levels 패널에서 자기 레벨을 Current Level로
  만들고 **Save Current Level**로 저장한다. `Ctrl+Shift+S`(전체 저장)는 남의 레벨까지 저장할 수 있다.
- `UNREAL/Content/Maps/L_Factory.umap`(퍼시스턴트) 수정, 서브레벨 추가·제거, 담당 변경은 팀 채팅에 먼저 공지.
- `UNREAL/Content/Maps/Dev/<이름>/` — 개인 실험 레벨. 리뷰 없이 커밋 가능, 남의 폴더는 건드리지 않는다.
- 레벨 작업은 시작 전 `git pull`, 끝나면 바로 커밋·푸시. 오래 쥐고 있을수록 충돌 위험이 커진다.
- 커밋 타입은 `asset`, scope는 `map` — 예: `asset(map): 셀 27개 1차 배치`. C++ 변경과 섞지 않는다.

## AI가 레벨·에셋을 만들 때
팀원이 AI(Claude Code, Cursor, Codex …)에게 "레벨 만들어줘"라고 요청하는 것을 전제로 한다.
**바이너리를 파일로 직접 만드는 것은 금지, 에디터를 통한 생성은 아래 범위 안에서 허용**이다.

### 해도 되는 것
- `unreal-mcp`로 **에디터를 조작해서** 만들고 저장한다. 에디터가 꺼져 있으면 작업하지 말고 사용자에게 알린다.
- 따로 말이 없으면 만드는 위치는 이 둘이다.
  - `UNREAL/Content/Maps/Dev/<요청한 사람>/` — 개인 작업 레벨
  - 그 사람이 담당한 `UNREAL/Content/Maps/Sub/L_Sub_*` — 담당은 `UNREAL/Content/Maps/Sub/README.md` 표 기준
- 분야 폴더(`Environment/` `Cells/` `Vehicles/` `Logistics/` `Materials/` `Textures/` `Blueprints/` `UI/`)에
  **새 에셋을 만드는 것**은 된다.
- 기본값은 **본인 것만** 건드리는 것이다. 다른 사람의 Dev 폴더·담당 서브레벨, 이미 있는 에셋을
  고치는 일은 **사용자가 그렇게 하겠다고 명시했을 때** 한다. 그때는 먼저
  "누구 담당 파일이고, 그 사람이 지금 열고 있으면 작업이 날아갈 수 있다"고 알리고 확인받은 뒤 진행한다.
  사용자가 지시하지 않았는데 알아서 남의 파일을 고치지 않는다.

### 하면 안 되는 것
- `.uasset` / `.umap`을 **에디터 밖에서** 쓰기·복사·이동·생성·수정. 파일이 깨지고 LFS 포인터가 꼬인다.
- `UNREAL/Content/Maps/L_Factory`(퍼시스턴트 레벨) 수정, 서브레벨 추가·제거, 스트리밍 설정 변경.
  → 사용자에게 "팀 채팅 공지 후 직접 하라"고 안내한다.
- 전체 저장(Save All). **자기 레벨만 Save Current Level**로 저장한다.

### 지킬 절차
- 작업 전 `git pull`이 됐는지 확인한다(안 됐으면 먼저 하라고 알린다).
- 저장 후 바로 커밋을 제안한다: `asset(map): <무엇을 했는지>`. C++ 변경과 섞지 않는다.
- 끝나면 **무엇을 어디에 만들었는지 경로로 보고**한다.
- 한 번에 여러 파일을 만들거나 지울 때는 먼저 목록을 보여주고 확인받는다.
