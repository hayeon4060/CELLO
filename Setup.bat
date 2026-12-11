@echo off
rem One-time setup after cloning CELLO. Safe to run again.
cd /d "%~dp0"

echo [1/4] Git hooks (commit message rules + Git LFS hooks in .githooks)
git config core.hooksPath .githooks || goto :error
git config commit.template .gitmessage || goto :error

echo [2/4] Git LFS
git lfs install || goto :error
git lfs pull || goto :error

echo [3/4] Long path support
git config core.longpaths true

echo [4/4] Azure DevOps login (Git Credential Manager)
git config --get credential.helper >nul || git config --global credential.helper manager

echo.
echo Done.
echo  - GitHub Desktop: File ^> Options ^> Advanced ^> check "Use Git Credential Manager" (otherwise it asks for a password).
echo  - Right-click CELLO.uproject ^> "Generate Visual Studio project files", then open CELLO.uproject.
pause
exit /b 0

:error
echo Setup failed. See the message above.
pause
exit /b 1
