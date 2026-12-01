@echo off
setlocal
if not exist bin\finance_core.exe (
    call build.bat
    if errorlevel 1 exit /b 1
)

echo Starting AI Personal Finance Advisor (C Core + GUI)...
node gui\server.js --open
