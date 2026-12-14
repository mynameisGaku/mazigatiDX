@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0FetchJolt.ps1" %*
exit /b %ERRORLEVEL%
