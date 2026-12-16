# Renders the game for real (GPU, windowed) and saves one screenshot. Needs the editor build to be up to date (run Run-Tests.ps1 first or build).
# Usage: powershell -File Tools\Tests\Capture.ps1 -Out Saved\Shots\a.png [-Delay 12] [-Move 0] [-Stance 0] [-Extra "-ContactChase"]
param(
	[Parameter(Mandatory)] [string]$Out,
	[int]$Delay = 12,
	[int]$Move = 0,
	[int]$Stance = 0,
	[string]$Map = "/Game/Maps/L_TestRange",
	[string]$Extra = "",
	[int]$TimeoutSeconds = 900,
	[string]$Engine = "C:\Program Files\Epic Games\UE_5.8"
)
$project = Resolve-Path (Join-Path $PSScriptRoot "..\..\CONTACT.uproject")
$outFull = [IO.Path]::GetFullPath((Join-Path (Split-Path $project) $Out))
New-Item -ItemType Directory -Force -Path (Split-Path $outFull) | Out-Null
Remove-Item $outFull -ErrorAction SilentlyContinue
$log = Join-Path $env:TEMP "contact_capture.log"
$argList = @("`"$project`"", $Map, "-game", "-windowed", "-ResX=1280", "-ResY=720", "-nosound", "-unattended", "-NoSplash", "-log", "-abslog=`"$log`"",
	"-ContactShot=`"$outFull`"", "-ContactShotDelay=$Delay", "-ContactShotQuit")
if ($Move -gt 0) { $argList += "-ContactShotMove=$Move" }
if ($Stance -gt 0) { $argList += "-ContactShotStance=$Stance" }
if ($Extra) { $argList += $Extra.Split(" ") }
$p = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $argList -PassThru
$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
while (-not $p.HasExited -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 2 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; Write-Host "TIMEOUT" }
if (Test-Path $outFull) { Write-Host "SHOT: $outFull ($([int]((Get-Item $outFull).Length/1KB)) KB)" } else { Write-Host "NO SHOT"; Select-String -Path $log -Pattern "Error|Fatal" | Select-Object -First 10 | ForEach-Object { $_.Line } }
