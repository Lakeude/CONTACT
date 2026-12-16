# Builds CONTACTEditor and prints compiler errors/warnings from our own source only.
param([string]$Engine = "C:\Program Files\Epic Games\UE_5.8")
$project = Resolve-Path (Join-Path $PSScriptRoot "..\..\CONTACT.uproject")
$log = Join-Path $env:TEMP "contact_build.log"
& "$Engine\Engine\Build\BatchFiles\Build.bat" CONTACTEditor Win64 Development -Project="$project" -WaitMutex -NoHotReload *> $log
$code = $LASTEXITCODE
Select-String -Path $log -Pattern "(error|warning) (C|LNK|MSB)\d+|UnrealHeaderTool.*(error|Error)|: error :" | Where-Object { $_.Line -match "Documents\\Unreal Projects\\CONTACT|LNK|UnrealHeaderTool" } | Select-Object -First 40 | ForEach-Object { $_.Line }
Write-Host "BUILD EXIT $code"
exit $code
