@echo off
setlocal

cd /d "%~dp0"
taskkill /IM aicraft.exe /F >nul 2>&1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1"
set "exit_code=%ERRORLEVEL%"

if not "%exit_code%"=="0" (
    echo.
    echo Build or asset preparation failed with exit code %exit_code%.
    pause
    exit /b %exit_code%
)

if not exist "%~dp0build\aicraft.exe" (
    echo.
    echo Expected executable was not found at "%~dp0build\aicraft.exe".
    pause
    exit /b 1
)

start "" "%~dp0build\aicraft.exe"
exit /b 0
