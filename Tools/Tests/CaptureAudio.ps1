# Plays the game for real WITH sound, runs forward and fires the rifle, and records the mixed master output to a WAV so audio can be measured.
# Usage: powershell -File Tools\Tests\CaptureAudio.ps1 [-Out Saved\Audio\run.wav] [-Seconds 14]
param(
	[string]$Out = "Saved\Audio\run.wav",
	[int]$Seconds = 14,
	[string]$Map = "/Game/Maps/L_TestRange",
	[string]$Extra = "",
	[string]$Engine = "C:\Program Files\Epic Games\UE_5.8"
)
$project = Resolve-Path (Join-Path $PSScriptRoot "..\..\CONTACT.uproject")
$outFull = [IO.Path]::GetFullPath((Join-Path (Split-Path $project) $Out))
New-Item -ItemType Directory -Force -Path (Split-Path $outFull) | Out-Null
Remove-Item $outFull -ErrorAction SilentlyContinue
$log = Join-Path $env:TEMP "contact_audio.log"
$shot = Join-Path $env:TEMP "contact_audio_unused.png"
$argList = @("`"$project`"", $Map, "-game", "-windowed", "-ResX=800", "-ResY=450", "-unattended", "-NoSplash", "-log", "-abslog=`"$log`"",
	"-ContactNoRecording", "-ContactShot=`"$shot`"", "-ContactShotDelay=$Seconds", "-ContactShotMove=$($Seconds - 3)", "-ContactShotFire", "-ContactShotQuit", "-ContactAudioOut=`"$outFull`"")
if ($Extra) { $argList += $Extra.Split(" ") }
$p = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $argList -PassThru
$deadline = (Get-Date).AddSeconds(300)
while (-not $p.HasExited -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 2 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; Write-Host "TIMEOUT" }
$wav = Get-ChildItem (Split-Path $outFull) -Filter "$([IO.Path]::GetFileNameWithoutExtension($outFull))*.wav" -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $wav) { $wav = Get-ChildItem (Join-Path (Split-Path $project) "Saved\BouncedWavFiles") -Filter "*.wav" -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1 }
if ($wav) { Write-Host "WAV: $($wav.FullName) ($([int]($wav.Length/1KB)) KB)" } else { Write-Host "NO WAV" }
