# Measures the frame rate for real (GPU, windowed). The game stands still, turns once round over -Seconds after a 12 s warm-up and logs one
# "CONTACT: BENCH" line (average, 1 % and 0.1 % lows, worst frame, GPU, resolution, quality settings), then quits.
# Usage: powershell -File Tools\Tests\Bench.ps1 [-Map /Game/Maps/L_Kestrel] [-ResX 1920 -ResY 1080] [-Seconds 20] [-Extra "-ContactFxDemo"]
# The figures are only valid on the machine they were measured on: the line names the GPU.
param(
	[string]$Map = "/Game/Maps/L_Kestrel",
	[int]$ResX = 1920,
	[int]$ResY = 1080,
	[int]$Seconds = 20,
	[string]$Extra = "",
	[int]$TimeoutSeconds = 600,
	[string]$Engine = "C:\Program Files\Epic Games\UE_5.8"
)
$project = Resolve-Path (Join-Path $PSScriptRoot "..\..\CONTACT.uproject")
$log = Join-Path $env:TEMP "contact_bench.log"
$argList = @("`"$project`"", $Map, "-game", "-windowed", "-ResX=$ResX", "-ResY=$ResY", "-nosound", "-unattended", "-NoSplash", "-log", "-abslog=`"$log`"", "-ContactBench=$Seconds")
if ($Extra) { $argList += $Extra.Split(" ") }
$p = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $argList -PassThru
$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
while (-not $p.HasExited -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 2 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; Write-Host "TIMEOUT" }
$line = Select-String -Path $log -Pattern "CONTACT: BENCH" | Select-Object -Last 1
if ($line) { Write-Host $line.Line } else { Write-Host "NO RESULT"; Select-String -Path $log -Pattern "Error|Fatal" | Select-Object -First 10 | ForEach-Object { $_.Line } }
