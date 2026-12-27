# CONTACT: download fact-checked Poly Haven photoscanned textures for MI_* surfaces.
# Reads Tools/Assets/photoreal_catalog.json (verdict=pass only).
# Writes ExternalAssets/photoreal/surfaces/<Kind>/{BC,N,ORM}.jpg
# Usage: powershell -File Tools\Assets\Fetch-PhotorealSurfaces.ps1 [-Res 2k] [-Only Concrete,Asphalt]

param(
	[ValidateSet("1k", "2k", "4k")] [string] $Res = "2k",
	[string] $Only = ""
)

$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if (-not (Test-Path (Join-Path $Root "CONTACT.uproject"))) {
	throw "CONTACT.uproject not found above Tools/Assets (resolved root=$Root)"
}
$CatalogPath = Join-Path $PSScriptRoot "photoreal_catalog.json"
$OutRoot = Join-Path $Root "ExternalAssets\photoreal\surfaces"
$Ua = "CONTACT-Game/1.0 (Unreal asset pipeline)"

$Catalog = Get-Content $CatalogPath -Raw | ConvertFrom-Json
$Kinds = $Catalog.surfaces.kinds.PSObject.Properties
$Filter = @()
if ($Only) { $Filter = $Only.Split(",") | ForEach-Object { $_.Trim() } | Where-Object { $_ } }

New-Item -ItemType Directory -Force -Path $OutRoot | Out-Null
$Headers = @{ "User-Agent" = $Ua }

function Get-MapUrl([object] $Files, [string] $MapName, [string] $Resolution) {
	$node = $Files.$MapName
	if (-not $node) { return $null }
	$resNode = $node.$Resolution
	if (-not $resNode) { return $null }
	foreach ($fmt in @("jpg", "png", "exr")) {
		if ($resNode.$fmt -and $resNode.$fmt.url) { return $resNode.$fmt.url }
	}
	return $null
}

function Download-File([string] $Url, [string] $Dest) {
	$dir = Split-Path $Dest -Parent
	New-Item -ItemType Directory -Force -Path $dir | Out-Null
	if ((Test-Path $Dest) -and ((Get-Item $Dest).Length -gt 1024)) {
		Write-Host ("  skip existing " + (Split-Path $Dest -Leaf))
		return
	}
	Invoke-WebRequest -Uri $Url -Headers $Headers -OutFile $Dest -UseBasicParsing
}

$Downloaded = 0
foreach ($prop in $Kinds) {
	$Kind = $prop.Name
	$Entry = $prop.Value
	if ($Filter.Count -gt 0 -and ($Filter -notcontains $Kind)) { continue }
	if ($Entry.verdict -ne "pass") {
		Write-Host ("SKIP " + $Kind + " (" + $Entry.verdict + ")")
		continue
	}
	$Id = $Entry.id
	Write-Host ("FETCH " + $Kind + " <- " + $Id + " (" + $Res + ")")
	$Files = Invoke-RestMethod -Uri ("https://api.polyhaven.com/files/" + $Id) -Headers $Headers
	$DiffUrl = Get-MapUrl $Files "Diffuse" $Res
	$NorUrl = Get-MapUrl $Files "nor_gl" $Res
	$ArmUrl = Get-MapUrl $Files "arm" $Res
	if (-not $DiffUrl -or -not $NorUrl -or -not $ArmUrl) {
		Write-Warning ("Missing maps for " + $Id)
		continue
	}
	$DestDir = Join-Path $OutRoot $Kind
	Download-File $DiffUrl (Join-Path $DestDir "BC.jpg")
	Download-File $NorUrl (Join-Path $DestDir "N.jpg")
	Download-File $ArmUrl (Join-Path $DestDir "ORM.jpg")
	$meta = [ordered]@{
		kind = $Kind
		polyhaven_id = $Id
		resolution = $Res
		license = "CC0-1.0"
		source = ("https://polyhaven.com/a/" + $Id)
		fact_check = [string]$Entry.why
	}
	($meta | ConvertTo-Json) | Set-Content -Path (Join-Path $DestDir "source.json") -Encoding UTF8
	$Downloaded++
}

Write-Host ""
Write-Host ("Done. " + $Downloaded + " kinds under " + $OutRoot)
Write-Host "Next: close the editor, then run Tools/Editor/ImportPhotorealTextures.py via UnrealEditor-Cmd."
