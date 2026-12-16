# Brings ONE downloaded weapon .glb into the game and tells you the one config line that makes a slot use it.
#   powershell -File Tools\Assets\Import-Weapon.ps1 -Glb C:\Downloads\ak.glb -Slug my-rifle -Slot rifle
# Steps: 1) validate the model (Check-WeaponModel.ps1: size, triangles, textures, the named parts/sockets the code looks for)
#        2) copy it to ExternalAssets\glb, decompress + bake nodes (ExternalAssets\tools\convert.mjs, needs node), write the parts sidecar
#        3) import it into /Game/Imported through the editor commandlet (skip with -SkipImport; the editor must be closed)
#        4) print the [ContactWeaponModels] line for Config\DefaultGame.ini (it is NOT written for you: you choose when a model goes live)
# Read Docs\GUN_ASSETS.md first: it lists suitable free models, their licences, and the part names each slot needs.
param(
	[Parameter(Mandatory)] [string]$Glb,
	[Parameter(Mandatory)] [ValidatePattern('^[a-z0-9-]+$')] [string]$Slug,
	[Parameter(Mandatory)] [ValidateSet("rifle", "pistol", "shotgun", "rpg")] [string]$Slot,
	[switch]$SkipImport
)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$src = (Resolve-Path $Glb).Path

Write-Host "== 1/4 checking $src for slot '$Slot'"
& (Join-Path $PSScriptRoot "Check-WeaponModel.ps1") -Glb $src -Slot $Slot

Write-Host "== 2/4 converting"
$glbDir = Join-Path $root "ExternalAssets\glb"; $ueDir = Join-Path $root "ExternalAssets\ue"
New-Item -ItemType Directory -Force $glbDir, $ueDir | Out-Null
Copy-Item $src (Join-Path $glbDir "$Slug.glb") -Force
node (Join-Path $root "ExternalAssets\tools\convert.mjs") (Join-Path $glbDir "$Slug.glb") (Join-Path $ueDir "$Slug.glb")
if ($LASTEXITCODE -ne 0) { throw "convert.mjs failed" }
New-Item -ItemType Directory -Force (Join-Path $root "Content\Models") | Out-Null
Copy-Item (Join-Path $ueDir "$Slug.parts.json") (Join-Path $root "Content\Models") -Force

if (-not $SkipImport) {
	Write-Host "== 3/4 importing into the project (editor commandlet)"
	$env:CONTACT_IMPORT_LIST = $Slug
	$ed = "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
	& $ed (Join-Path $root "CONTACT.uproject") -nullrhi -unattended -nopause -NoSplash "-ExecutePythonScript=$(Join-Path $root 'Tools\Editor\ImportModels.py')" | Select-String "CONTACT-IMPORT"
} else { Write-Host "== 3/4 import skipped" }

$key = @{ rifle = "Rifle"; pistol = "Pistol"; shotgun = "Shotgun"; rpg = "Rpg" }[$Slot]
Write-Host "== 4/4 done. To use it, add to Config\DefaultGame.ini:"
Write-Host "[ContactWeaponModels]"
Write-Host "$key=$Slug"
Write-Host "(Remove the line to go back to the shipped model. Then check the grip, sights and magazine in-game: a model with different part names falls back to a plain pose.)"
