param(
  [switch]$AfterReboot,
  [string]$Publisher = '192.168.0.21',
  [string]$Consumer = '192.168.0.67',
  [string]$PythonPath = "$env:LOCALAPPDATA\esphome-2026.9.1\venv\Scripts\python.exe"
)
$ErrorActionPreference = 'Stop'
$sessionRepo = Split-Path $PSScriptRoot -Parent
$sessionTest = Join-Path (Split-Path $sessionRepo -Parent) 'bancada-cc2\tools\testar-direto.py'
$sessionVersion = & $PythonPath -c 'import importlib.metadata; print(importlib.metadata.version("esphome"))'
if ($LASTEXITCODE -ne 0 -or "$sessionVersion".Trim() -ne '2026.9.1') { throw 'Requer ESPHome 2026.9.1.' }
$sessionRoot = Join-Path $env:LOCALAPPDATA 'esphome-session-link-test-2026.9.1'
New-Item -ItemType Directory -Path $sessionRoot -Force | Out-Null
$sessionLog = Join-Path $sessionRoot ('session-link-test-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.log')
$sessionScope = if ($AfterReboot) { 'post-reboot' } else { 'full' }
& $PythonPath $sessionTest --publisher $Publisher --consumer $Consumer --project bancada.session_link --scope $sessionScope --log $sessionLog
if ($LASTEXITCODE -ne 0) { throw "Teste incompleto ou com falha; log: $sessionLog" }
