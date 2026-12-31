# Fails if required Contact FX / damage materials are missing (run after BuildDamage.py + BuildFx.py).
$ErrorActionPreference = "Stop"
$root = Resolve-Path (Join-Path $PSScriptRoot "..\..\Content\Materials")
$need = @(
  "M_ContactDecalHole.uasset",
  "M_ContactDecalScorch.uasset",
  "M_ContactDecalBlood.uasset",
  "M_ContactParticle.uasset",
  "M_ContactParticleAdd.uasset"
)
$missing = @()
foreach ($n in $need) {
  if (-not (Test-Path (Join-Path $root $n))) { $missing += $n }
}
if ($missing.Count -gt 0) {
  Write-Host "CONTACT materials MISSING:"
  $missing | ForEach-Object { Write-Host "  $_" }
  Write-Host "Run Tools/Editor/BuildDamage.py and Tools/Editor/BuildFx.py in the editor."
  exit 1
}
Write-Host "CONTACT materials OK ($($need.Count) assets)."
exit 0
