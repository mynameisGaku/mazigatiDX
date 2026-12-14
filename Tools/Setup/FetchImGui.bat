@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0FetchImGui.ps1" %*
exit /b %ERRORLEVEL%
