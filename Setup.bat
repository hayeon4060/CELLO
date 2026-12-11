@echo off
rem One-time setup after cloning CELLO. Safe to run again.
cd /d "%~dp0"

echo [1/3] Git LFS
git lfs install || goto :error
git lfs pull || goto :error

echo [2/3] Commit message hook + template
git config core.hooksPath .githooks || goto :error
git config commit.template .gitmessage || goto :error

echo [3/3] Line-length / path settings
git config core.longpaths true

echo.
echo Done. Next: right-click CELLO.uproject ^> "Generate Visual Studio project files", then open CELLO.uproject.
pause
exit /b 0

:error
echo Setup failed. See the message above.
pause
exit /b 1
