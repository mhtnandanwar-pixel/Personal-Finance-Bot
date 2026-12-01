@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build_wasm.ps1"
exit /b %errorlevel%
