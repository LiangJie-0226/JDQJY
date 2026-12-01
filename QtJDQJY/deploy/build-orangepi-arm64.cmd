@echo off
rem ============================================================
rem  RelayTesterHost / OrangePi 5 Plus arm64
rem  One-click package launcher. Does NOT change any system policy.
rem  Delegates to build-orangepi-arm64.ps1 with a process-level
rem  -ExecutionPolicy Bypass, so the Windows default Restricted
rem  execution policy is fine.
rem
rem  Usage:
rem    build-orangepi-arm64.cmd                     full build
rem    build-orangepi-arm64.cmd /check             check env only, no build
rem    build-orangepi-arm64.cmd -QtVersion 6.8.2   pass args to the .ps1
rem ============================================================
setlocal
cd /d "%~dp0"

echo ============================================================
echo  RelayTesterHost - OrangePi 5 Plus arm64 package builder
echo  Qt 6.10.2 (matches source baseline) / Ubuntu 24.04 noble
echo  Target: aarch64 / XFCE X11 - requires noble, jammy NOT supported
echo ============================================================
echo.

if not exist "%~dp0build-orangepi-arm64.ps1" (
    echo [ERROR] build-orangepi-arm64.ps1 not found next to this launcher.
    goto :fail
)

docker info >nul 2>nul
if errorlevel 1 (
    echo [ERROR] Docker is not available.
    echo         Start Docker Desktop, then run this launcher again.
    goto :fail
)
echo [OK] Docker daemon reachable.

if /i "%~1"=="/check" (
    echo [CHECK] Environment OK. No build was started.
    echo         Script : %~dp0build-orangepi-arm64.ps1
    echo         Output : ..\build\orangepi-arm64\
    echo         Press any key to close.
    pause >nul
    exit /b 0
)

echo [1/2] Running build-orangepi-arm64.ps1 ...
echo.

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0build-orangepi-arm64.ps1" %*
if errorlevel 1 goto :fail

echo.
echo [OK] Done. Artifacts in ..\build\orangepi-arm64\
echo      Press any key to close.
pause >nul
exit /b 0

:fail
echo.
echo [FAILED] Check messages above and ..\build\orangepi-arm64\build-*.log
echo          Press any key to close.
pause >nul
exit /b 1
