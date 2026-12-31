# Downloads the CC0 models listed in models.json from tevy.dev, decompresses them for Unreal, and writes a parts sidecar.
# Everything lands in ExternalAssets/ (glb = as downloaded, ue = decompressed + node-baked, ue/*.parts.json = pivots/hierarchy).
param([string[]]$Only)
$ErrorActionPreference = "Stop"
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$glb = Join-Path $root "ExternalAssets\glb"; $ue = Join-Path $root "ExternalAssets\ue"
New-Item -ItemType Directory -Force $glb, $ue | Out-Null
$manifest = Get-Content (Join-Path $PSScriptRoot "models.json") -Raw | ConvertFrom-Json
$models = $manifest.models
if ($Only) { $models = $models | Where-Object { $Only -contains $_ } }
foreach ($m in $models) {
    # The game's slug is fixed (code, maps and tests key off it); "sources" says which tevy model it is fetched from.
    $src = if ($manifest.sources -and $manifest.sources.PSObject.Properties.Name -contains $m) { $manifest.sources.$m } else { $m }
    $dst = Join-Path $glb "$m.glb"
    if (-not (Test-Path $dst)) {
        Invoke-WebRequest "https://tevy.dev/models/$src/v1/lod0.glb" -OutFile $dst -UseBasicParsing
        Write-Host "downloaded $m from $src ($([int]((Get-Item $dst).Length/1KB)) KB)"
    }
    $out = Join-Path $ue "$m.glb"
    if (-not (Test-Path $out)) {
        node (Join-Path $root "ExternalAssets\tools\convert.mjs") $dst $out
    }
}

# runtime sidecars (pivots/hierarchy) live next to the imported meshes
New-Item -ItemType Directory -Force (Join-Path $root "Content\Models") | Out-Null
Copy-Item (Join-Path $ue "*.parts.json") (Join-Path $root "Content\Models") -Force
