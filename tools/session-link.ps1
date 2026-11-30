param(
  [Parameter(Mandatory=$true)][ValidateSet('publisher','consumer')][string]$Role,
  [ValidateSet('check','upload','logs')][string]$Action = 'check',
  [string]$Port = '',
  [string]$Device = '',
  [string]$PythonPath = "$env:LOCALAPPDATA\esphome-2026.9.1\venv\Scripts\python.exe"
)
$ErrorActionPreference = 'Stop'
$sessionRepo = Split-Path $PSScriptRoot -Parent
$sessionBench = Join-Path (Split-Path $sessionRepo -Parent) 'bancada-cc2'
$sessionConfig = Join-Path $sessionBench "session-link-$Role.yaml"
$sessionExpected = if ($Role -eq 'publisher') { '10:06:1C:F5:BE:C4' } else { 'A8:42:E3:C6:A2:5C' }
if ($Port -and $Device) { throw 'Use -Port ou -Device, sem combinar.' }
if ($Port -and $Port -notmatch '^COM[0-9]+$') { throw 'Porta invalida; use COMn.' }
if (-not $Device) { $Device = if ($Role -eq 'publisher') { '192.168.0.21' } else { '192.168.0.67' } }
$sessionTarget = if ($Port) { $Port } else { $Device }
$sessionVersion = & $PythonPath -c 'import importlib.metadata; print(importlib.metadata.version("esphome"))'
if ($LASTEXITCODE -ne 0 -or "$sessionVersion".Trim() -ne '2026.9.1') { throw 'Requer ESPHome 2026.9.1.' }
$sessionRoot = Join-Path $env:LOCALAPPDATA "esphome-session-link-$Role-2026.9.1"
$sessionNames = @('ESPHOME_BUILD_PATH','ESPHOME_DATA_DIR','ESPHOME_ESP_IDF_PREFIX')
$sessionSaved = @{}
foreach ($sessionName in $sessionNames) { $sessionSaved[$sessionName] = [Environment]::GetEnvironmentVariable($sessionName,'Process') }
try {
  $env:ESPHOME_BUILD_PATH = Join-Path $sessionRoot 'build'
  $env:ESPHOME_DATA_DIR = Join-Path $sessionRoot 'data'
  $env:ESPHOME_ESP_IDF_PREFIX = Join-Path $env:LOCALAPPDATA 'esphome\Cache\idf'
  if ($Action -ne 'logs') {
    $sessionKind = if ($Port) { 'factory' } else { 'ota' }
    $sessionImage = Join-Path $sessionRoot "build\snapshot-link-$Role\build\firmware.$sessionKind.bin"
    $sessionManifest = Get-Content -Raw -LiteralPath (Join-Path $sessionRepo 'docs\session-link-builds-20261130.json') | ConvertFrom-Json
    $sessionExpectedHash = $sessionManifest.$Role.$sessionKind
    if (-not $sessionExpectedHash -or (Get-FileHash -LiteralPath $sessionImage -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sessionExpectedHash) {
      throw 'Binario diferente do compilado/conferido; nenhum upload executado.'
    }
    if ($Port) {
      $sessionIdentity = & $PythonPath -m esptool --port $Port read-mac 2>&1
      if ($LASTEXITCODE -ne 0) { throw 'Nao foi possivel identificar a placa; nenhum upload executado.' }
      $sessionMatches = [regex]::Matches(($sessionIdentity -join "`n"),'(?i)MAC:\s*([0-9a-f]{2}(?::[0-9a-f]{2}){5})')
      if ($sessionMatches.Count -eq 0 -or $sessionMatches[$sessionMatches.Count - 1].Groups[1].Value -ne $sessionExpected) {
        throw "MAC diferente de $sessionExpected; nenhum upload executado."
      }
    } else {
      & $PythonPath (Join-Path $sessionBench 'tools\verificar-placa-api.py') $Device $sessionExpected
      if ($LASTEXITCODE -ne 0) { throw 'Identidade nao confirmada; nenhum upload executado.' }
    }
    Write-Host "Identidade e hash confirmados: $Role em $sessionTarget"
    if ($Action -eq 'check') { Write-Host 'Somente conferencia; nenhum upload executado.'; return }
    if ($Port) { & $PythonPath -m esptool --port $Port write-flash 0x0 $sessionImage }
    else { & $PythonPath -m esphome upload $sessionConfig --device $Device --file $sessionImage }
  } else {
    $sessionLog = Join-Path $sessionRoot ("session-$Role-" + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.log')
    Write-Host "Log: $sessionLog"
    & $PythonPath -m esphome logs $sessionConfig --device $sessionTarget 2>&1 | Tee-Object -FilePath $sessionLog
  }
  if ($LASTEXITCODE -ne 0) { throw "Etapa $Action falhou para $Role." }
} finally {
  foreach ($sessionName in $sessionNames) { [Environment]::SetEnvironmentVariable($sessionName,$sessionSaved[$sessionName],'Process') }
}
