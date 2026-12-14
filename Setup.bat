@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Tools\Setup\Setup.ps1" %*
exit /b %ERRORLEVEL%
