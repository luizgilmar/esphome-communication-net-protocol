param([switch]$Login, [switch]$CheckOnly)
$ErrorActionPreference = 'Stop'
$publishRepo = Split-Path $PSScriptRoot -Parent
$publishRoot = Split-Path $publishRepo -Parent
$publishBranch = 'release/session-renewal-20261130'
$publishTargets = @(
  @{ folder='esphome-communication-net-protocol'; url='https://github.com/luizgilmar/esphome-communication-net-protocol.git'; file='packages/quartogian_nspanel_session_installation.yaml' },
  @{ folder='esphome-sonoff-nspanel'; url='https://github.com/luizgilmar/esphome-sonoff-nspanel.git'; file='examples/painel-gian-porta-session-candidate.yaml' },
  @{ folder='esphome-sonoff-txultimate'; url='https://github.com/luizgilmar/esphome-tx-ultimate.git'; file='examples/quartogian_hub_session_candidate.yaml' }
)
foreach ($publishTarget in $publishTargets) {
  $publishPath = Join-Path $publishRoot $publishTarget.folder
  $publishRef = "refs/heads/$publishBranch"
  $publishCommit = & git -c core.bare=false -C $publishPath rev-parse --verify "${publishRef}^{commit}"
  if ($LASTEXITCODE -ne 0) { throw "Branch candidata ausente em $($publishTarget.folder)." }
  $publishCommit = "$publishCommit".Trim()
  if ($publishCommit -notmatch '^[0-9a-f]{40}$') { throw 'Referencia candidata invalida.' }
  & git -c core.bare=false -C $publishPath cat-file -e "${publishCommit}:$($publishTarget.file)"
  if ($LASTEXITCODE -ne 0) { throw 'Arquivo candidato ausente no commit; nenhuma publicacao iniciada.' }
  $publishTarget.path = $publishPath
  $publishTarget.commit = $publishCommit
  Write-Host "$($publishTarget.folder): $publishCommit -> $publishBranch"
}
if ($CheckOnly) { Write-Host 'Somente conferencia local; nenhuma conexao ou publicacao.'; return }
# Dedicated GCM namespace: ESPHome's read-only Git credentials keep their default namespace.
# https://github.com/git-ecosystem/git-credential-manager/blob/main/docs/environment.md#gcm_namespace
$publishNamespaceBefore = $env:GCM_NAMESPACE
$publishModesBefore = $env:GCM_GITHUB_AUTHMODES
try {
  $env:GCM_NAMESPACE = 'esphome-publication'
  $env:GCM_GITHUB_AUTHMODES = 'browser'
  if ($Login) {
    & git credential-manager github login --username luizgilmar --browser
    if ($LASTEXITCODE -ne 0) { throw 'Login de publicacao nao concluido; nenhum push executado.' }
  }
  foreach ($publishTarget in $publishTargets) {
    $publishSpec = "$($publishTarget.commit):refs/heads/$publishBranch"
    & git -c core.bare=false -c credential.helper= -c credential.helper=manager -C $publishTarget.path push --dry-run $publishTarget.url $publishSpec
    if ($LASTEXITCODE -ne 0) { throw "Conferencia remota falhou em $($publishTarget.folder); nenhum push real iniciado." }
  }
  foreach ($publishTarget in $publishTargets) {
    $publishSpec = "$($publishTarget.commit):refs/heads/$publishBranch"
    & git -c core.bare=false -c credential.helper= -c credential.helper=manager -C $publishTarget.path push $publishTarget.url $publishSpec
    if ($LASTEXITCODE -ne 0) { throw "Publicacao falhou em $($publishTarget.folder); anteriores podem ter sido publicadas. Nao houve force push." }
  }
  Write-Host 'Branches candidatas publicadas. Nenhum firmware ou TFT enviado.'
} finally {
  $env:GCM_NAMESPACE = $publishNamespaceBefore
  $env:GCM_GITHUB_AUTHMODES = $publishModesBefore
}
