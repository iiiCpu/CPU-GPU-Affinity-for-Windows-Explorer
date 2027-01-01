@echo off
setlocal
set "DA_PS=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if exist "%SystemRoot%\Sysnative\WindowsPowerShell\v1.0\powershell.exe" set "DA_PS=%SystemRoot%\Sysnative\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%DA_PS%" exit /b 1
"%DA_PS%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0standalone-toggle.ps1"
exit /b %errorlevel%
