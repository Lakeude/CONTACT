# Voice chat over a real network path: one dedicated server and two headless clients (real UE processes, real sockets).
# Client 1 sends a synthetic tone in place of a microphone (there is no microphone in a headless run); client 2 listens.
# What it proves: the packet path (encode -> server RPC -> routing -> client RPC -> jitter buffer -> decode). It does NOT prove a microphone works.
# Usage: powershell -File Tools\Tests\Run-VoiceSmoke.ps1 [-Hz 440] [-Radio]
param([int]$Hz = 440, [switch]$Radio, [int]$Port = 7787, [string]$Engine = "C:\Program Files\Epic Games\UE_5.8")
$project = Resolve-Path (Join-Path $PSScriptRoot "..\..\CONTACT.uproject")
$exe = "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$logDir = Join-Path $env:TEMP "contact_voice"
if (-not (Test-Path $logDir)) { New-Item -ItemType Directory -Path $logDir | Out-Null }
foreach ($f in "server.log", "speaker.log", "listener.log") { Remove-Item (Join-Path $logDir $f) -ErrorAction SilentlyContinue }
$common = @("`"$project`"", "-nullrhi", "-nosound", "-unattended", "-NoSplash", "-nopause", "-log")
$procs = @()
$procs += Start-Process $exe -PassThru -WindowStyle Hidden -ArgumentList ($common + @("/Game/Maps/L_TestRange", "-server", "-port=$Port", "-abslog=`"$logDir\server.log`""))
$deadline = (Get-Date).AddSeconds(90)
while ((Get-Date) -lt $deadline) { Start-Sleep -Seconds 1; if ((Test-Path "$logDir\server.log") -and (Select-String -Path "$logDir\server.log" -Pattern "Game Engine Initialized" -Quiet)) { break } }
Start-Sleep -Seconds 3
$tone = @("-ContactVoiceTone=$Hz", "-ContactVoiceDelay=14")
if ($Radio) { $tone += "-ContactVoiceRadio" }
$procs += Start-Process $exe -PassThru -WindowStyle Hidden -ArgumentList ($common + @("127.0.0.1:$Port", "-game", "-abslog=`"$logDir\speaker.log`"") + $tone)
Start-Sleep -Seconds 3
$procs += Start-Process $exe -PassThru -WindowStyle Hidden -ArgumentList ($common + @("127.0.0.1:$Port", "-game", "-abslog=`"$logDir\listener.log`""))
Start-Sleep -Seconds 40
"---- speaker ----"
Select-String -Path "$logDir\speaker.log" -Pattern "CONTACT voice" | Select-Object -First 4 | ForEach-Object { $_.Line }
"---- listener ----"
$rx = Select-String -Path "$logDir\listener.log" -Pattern "CONTACT voice rx"
$rx | Select-Object -First 3 | ForEach-Object { $_.Line }
"..."
$rx | Select-Object -Last 2 | ForEach-Object { $_.Line }
$last = ($rx | Select-Object -Last 1).Line
$ok = $false
if ($last -match "(\d+) packets total.*rms (\d+), ~(\d+) Hz") { $ok = ([int]$Matches[1] -gt 50) -and ([int]$Matches[2] -gt 500) }
"RESULT: listener received voice = $ok  (tone $Hz Hz, radio=$($Radio.IsPresent))"
foreach ($p in $procs) { if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue } }
