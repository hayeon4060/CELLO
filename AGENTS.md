# CELLO — rules for humans and AI agents

Digital twin for automotive production-plan simulation.

Unreal Engine **5.8.4** C++ project, 5-person team. Every AI tool (Claude Code, Cursor, Codex, Copilot …) must follow this file.
Repo: Git + Git LFS on Azure DevOps — `https://dev.azure.com/varion1/CELLO/_git/CELLO`.

## Layout
- `Source/CELLO/` — primary module (C++).
- `Config/` — `Default*.ini` project settings (text, merge-friendly).
- `Content/` — assets (`.uasset` / `.umap`, in Git LFS). **Binary: never edit, generate, or rewrite these with tools.**
- Not in git: `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/`, `*.sln` (see `.gitignore`).

## Build — run after every C++ change and fix all errors before committing
Engine path differs per machine (default `D:\Epic Games\UE_5.8`; ask the user if it isn't there).

```powershell
& "D:\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" CELLOEditor Win64 Development -Project="$PWD\CELLO.uproject" -WaitMutex
```
- Close the editor first, or Live Coding blocks the build.
- Regenerate VS solution: `& "D:\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" -projectfiles -project="$PWD\CELLO.uproject" -game -engine`

## C++ rules
- Unreal coding standard: tabs, `F`/`U`/`A`/`S`/`E`/`I`/`T` prefixes, `b` prefix for bools, PascalCase.
- One class per `.h`/`.cpp` pair, placed side by side under `Source/CELLO/<System>/` (e.g. `Source/CELLO/Player/CELLOCharacter.h`).
- Expose to Blueprint (`UPROPERTY`/`UFUNCTION`) only when designers need it; prefer `BlueprintReadOnly` / `EditDefaultsOnly`.
- Raw `UObject*` members must be `UPROPERTY()` (or `TObjectPtr<>`), so GC tracks them.
- New module dependencies go in `Source/CELLO/CELLO.Build.cs`.
- Keep changes scoped to the task; don't reformat unrelated code.

## Commit messages (enforced by `.githooks/commit-msg`)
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
- **Never add AI attribution** — no `Co-Authored-By: Claude …`, no "Generated with …" lines, in commits or PRs. The hook rejects them.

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
