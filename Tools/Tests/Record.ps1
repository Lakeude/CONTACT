# Records a few seconds of the real game picture to an AVI (GPU, windowed) to prove the video recorder. Output: Saved\Videos\<name>.avi
param([string]$Name = "live_test", [int]$Seconds = 6, [int]$Fps = 30, [string]$Map = "/Game/Maps/L_TestRange", [string]$Extra = "", [string]$Engine = "C:\Program Files\Epic Games\UE_5.8")
$project = Resolve-Path (Join-Path $PSScriptRoot "..\..\CONTACT.uproject")
$out = Join-Path (Split-Path $project) "Saved\Videos\$Name.avi"
New-Item -ItemType Directory -Force -Path (Split-Path $out) | Out-Null
Remove-Item $out -ErrorAction SilentlyContinue
$log = Join-Path $env:TEMP "contact_record.log"
$argList = @("`"$project`"", $Map, "-game", "-windowed", "-ResX=1280", "-ResY=720", "-nosound", "-unattended", "-NoSplash", "-log", "-abslog=`"$log`"",
	"-ContactRecordVideo=`"$out`"", "-ContactRecordSeconds=$Seconds", "-ContactRecordFps=$Fps", "-ContactShotQuit", "-ContactShotMove=$($Seconds + 4)")
if ($Extra) { $argList += $Extra.Split(" ") }
$p = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $argList -PassThru
$deadline = (Get-Date).AddSeconds(600)
while (-not $p.HasExited -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 2 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; Write-Host "TIMEOUT" }
Select-String -Path $log -Pattern "ContactVideo" | ForEach-Object { $_.Line }
if (Test-Path $out) { Write-Host ("VIDEO: $out ({0:N1} MB)" -f ((Get-Item $out).Length / 1MB)) } else { Write-Host "NO VIDEO" }
