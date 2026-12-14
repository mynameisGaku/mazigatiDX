@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0FetchSDL.ps1" %*
exit /b %ERRORLEVEL%
