@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\compile.ps1"
exit /b %errorlevel%
