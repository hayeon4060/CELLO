@echo off
rem Builds the CELLO editor target, or regenerates VS project files with "BuildEditor.bat projectfiles".
rem The engine is located from the launcher's registry entry, so it works on any drive.
rem Override with the UE_ROOT environment variable (e.g. for a source-built engine).
setlocal
cd /d "%~dp0"
set "UE_VERSION=5.8"

if not defined UE_ROOT (
	for /f "tokens=2,*" %%a in ('reg query "HKLM\SOFTWARE\EpicGames\Unreal Engine\%UE_VERSION%" /v InstalledDirectory 2^>nul ^| find "InstalledDirectory"') do set "UE_ROOT=%%b"
)
if not defined UE_ROOT (
	echo Unreal Engine %UE_VERSION% not found. Install it from the Epic Games Launcher, or set UE_ROOT to the engine folder.
	exit /b 1
)
set "UBT=%UE_ROOT%\Engine\Build\BatchFiles\Build.bat"
if not exist "%UBT%" (
	echo Build.bat not found under UE_ROOT=%UE_ROOT%
	exit /b 1
)

if /i "%~1"=="projectfiles" (
	call "%UBT%" -projectfiles -project="%~dp0CELLO.uproject" -game -engine
) else (
	call "%UBT%" CELLOEditor Win64 Development -Project="%~dp0CELLO.uproject" -WaitMutex %*
)
exit /b %ERRORLEVEL%
