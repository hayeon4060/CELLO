# CELLO - 저장소 공용 Git 훅을 활성화한다. 저장소를 처음 클론한 뒤 한 번만 실행하면 된다.
#   powershell -ExecutionPolicy Bypass -File Scripts\install-git-hooks.ps1
$ErrorActionPreference = 'Stop'
# 콘솔이 UTF-8이 아니면 아래 한글 안내가 깨져서 나온다.
try { [Console]::OutputEncoding = [System.Text.Encoding]::UTF8 } catch {}

$repo = (git rev-parse --show-toplevel)
if (-not $repo) { throw 'Git 저장소 안에서 실행해야 합니다.' }
Set-Location $repo

git config core.hooksPath Scripts/githooks
if ($LASTEXITCODE -ne 0) { throw 'core.hooksPath 설정에 실패했습니다.' }

Write-Host "core.hooksPath = $(git config --get core.hooksPath)"
Write-Host '커밋하면 history\<YYYY-MM>\ 아래에 작업 기록이 생성되고 docs(history) 커밋으로 함께 남습니다.'
Write-Host ''
Write-Host '끄고 싶을 때:'
Write-Host '  git config cello.history.autocommit false   # 문서만 만들고 자동 커밋은 안 함'
Write-Host '  git config cello.history.enabled false      # 기록 자체를 끔'
