# CELLO

Unreal Engine **5.8.4** C++ project. 5-person team. Version control: Git + Git LFS on Azure DevOps (`https://dev.azure.com/varion1/CELLO/_git/CELLO`).

## Layout
- `Source/CELLO/` — primary game module (C++). New gameplay code goes here.
- `Config/` — `Default*.ini` project settings (text, merge-friendly).
- `Content/` — assets (`.uasset` / `.umap`, stored in Git LFS). **Binary — never edit, generate, or rewrite these with tools.**
- Not in git: `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/`, `*.sln` (see `.gitignore`).

## Build (run this after every C++ change to verify)
Engine path may differ per machine; default here is `D:\Epic Games\UE_5.8`.

```powershell
& "D:\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" CELLOEditor Win64 Development -Project="$PWD\CELLO.uproject" -WaitMutex
```
- Close the editor first, or Live Coding will block the build.
- Regenerate VS solution: `& "D:\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" -projectfiles -project="$PWD\CELLO.uproject" -game -engine`

## Coding rules
- Follow the Unreal coding standard: tabs, `F`/`U`/`A`/`E`/`I`/`T` prefixes, `b` prefix for bools, PascalCase.
- Expose to Blueprint with `UPROPERTY`/`UFUNCTION` only when designers need it.
- Add new module dependencies in `Source/CELLO/CELLO.Build.cs`.
- Never commit build output or generated files.

## Git rules
- Branch from `main` (`feature/<name>`, `fix/<name>`), merge via Pull Request. Do not push directly to `main`.
- **Commit messages and PR descriptions must never contain Claude/AI attribution** (no `Co-Authored-By: Claude`, no "Generated with Claude Code").
- Binary assets can't be merged: announce in team chat before editing a `.umap` / shared `.uasset`. Pull before starting work.
- Keep single pushes under 5 GB (Azure DevOps limit); split large asset commits.
