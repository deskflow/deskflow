@echo off
rem SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
rem SPDX-License-Identifier: MIT
setlocal
set "DESKFLOW_CLIENT_DIR=%~dp0"
if not exist "%~dp0deskflow.exe" (
  echo Extract this launcher next to deskflow.exe first.
  exit /b 2
)
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command ^
  "$ErrorActionPreference = 'Stop'; $session = (Get-Process -Id $PID).SessionId;" ^
  "if (Get-Process -Name deskflow -ErrorAction SilentlyContinue | Where-Object SessionId -eq $session) { Write-Host 'Deskflow is already open. Exit it from the notification area on this PC, then try again.'; exit 3 };" ^
  "try { Start-Process -FilePath (Join-Path $env:DESKFLOW_CLIENT_DIR 'deskflow.exe') -WorkingDirectory $env:DESKFLOW_CLIENT_DIR -Verb RunAs } catch { Write-Host $_.Exception.Message; exit 1 }"
set "DESKFLOW_LAUNCH_RESULT=%errorlevel%"
if not "%DESKFLOW_LAUNCH_RESULT%"=="0" pause
exit /b %DESKFLOW_LAUNCH_RESULT%
