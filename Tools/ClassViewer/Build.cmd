@echo off
rem SPDX-License-Identifier: MIT
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Build.ps1" %*
exit /b %errorlevel%
