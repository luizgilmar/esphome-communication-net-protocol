param([string]$PythonPath = "$env:LOCALAPPDATA\esphome-2026.9.1\venv\Scripts\python.exe")
$ErrorActionPreference = 'Stop'
$sessionRepo = Split-Path $PSScriptRoot -Parent
$sessionVersion = & $PythonPath -c 'import importlib.metadata; print(importlib.metadata.version("esphome"))'
if ($LASTEXITCODE -ne 0 -or "$sessionVersion".Trim() -ne '2026.9.1') { throw 'Requer ESPHome 2026.9.1.' }
$sessionRoot = Join-Path $env:LOCALAPPDATA 'esphome-session-capacity-2026.9.1'
New-Item -ItemType Directory -Path $sessionRoot -Force | Out-Null
$sessionLog = Join-Path $sessionRoot ('compile-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.log')
$sessionNames = @('ESPHOME_BUILD_PATH','ESPHOME_DATA_DIR','ESPHOME_ESP_IDF_PREFIX')
$sessionSaved = @{}
foreach ($sessionName in $sessionNames) { $sessionSaved[$sessionName] = [Environment]::GetEnvironmentVariable($sessionName,'Process') }
try {
  $env:ESPHOME_BUILD_PATH = Join-Path $sessionRoot 'build'
  $env:ESPHOME_DATA_DIR = Join-Path $sessionRoot 'data'
  $env:ESPHOME_ESP_IDF_PREFIX = Join-Path $env:LOCALAPPDATA 'esphome\Cache\idf'
  & $PythonPath -m esphome compile (Join-Path $sessionRepo 'examples\session_capacity_runtime.yaml') 2>&1 | Tee-Object -FilePath $sessionLog
  if ($LASTEXITCODE -ne 0) { throw "Compilacao falhou; log: $sessionLog" }
  Write-Host "Somente compilacao. Nenhum upload. Teste sem WiFi ou saidas; execucao posterior somente em placa de bancada. Log: $sessionLog"
} finally {
  foreach ($sessionName in $sessionNames) { [Environment]::SetEnvironmentVariable($sessionName,$sessionSaved[$sessionName],'Process') }
}
