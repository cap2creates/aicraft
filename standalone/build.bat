@echo off
setlocal

cd /d "%~dp0"
powershell -ExecutionPolicy Bypass -File "%~dp0build.ps1" %*
set "exit_code=%ERRORLEVEL%"

if not "%exit_code%"=="0" (
    echo.
    echo Build failed with exit code %exit_code%.
    pause
    exit /b %exit_code%
)

echo.
echo Build completed successfully.
pause
exit /b 0
