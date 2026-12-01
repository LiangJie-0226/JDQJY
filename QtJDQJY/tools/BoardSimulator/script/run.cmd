@echo off
rem Start the BoardSimulator with all 8 boards (same as script\run.ps1).
rem Arguments are passed through, for example:  run.cmd -Boards 3
set SCRIPT_DIR=%~dp0
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%SCRIPT_DIR%run.ps1" %*
if errorlevel 1 pause
