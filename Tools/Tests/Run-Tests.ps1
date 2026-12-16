# Builds CONTACTEditor and runs the headless automation tests matching a filter (default: everything under "Contact").
# Usage: powershell -File Tools\Tests\Run-Tests.ps1 [-Filter Contact.Movement] [-SkipBuild]
param(
	[string]$Filter = "Contact",
	[switch]$SkipBuild,
	[string]$Engine = "C:\Program Files\Epic Games\UE_5.8"
)

$project = Resolve-Path (Join-Path $PSScriptRoot "..\..\CONTACT.uproject")
$buildLog = Join-Path $env:TEMP "contact_build.log"
$testLog = Join-Path $env:TEMP "contact_test.log"

if (-not $SkipBuild) {
	& powershell -NoProfile -File (Join-Path $PSScriptRoot 'Build.ps1') -Engine $Engine
	if ($LASTEXITCODE -ne 0) { Write-Host "BUILD FAILED"; exit $LASTEXITCODE }
	Write-Host "build ok"
}

& "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$project" -nullrhi -nosound -unattended -nopause -NoSplash "-ExecCmds=Automation RunTests $Filter; Quit" -TestExit="Automation Test Queue Empty" -log "-abslog=$testLog" *> $null

$lines = Select-String -Path $testLog -Pattern "LogAutomationController: " | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]LogAutomationController: ', '' }
$lines | Where-Object { $_ -notmatch '^(Sending|Received|Requesting|BeginEvents|EndEvents|Display: Test Started|Ignoring|Clearing|\d+ tests available)' -and $_ -notmatch 'missing call to EndPlay' }
$fail = ($lines | Where-Object { $_ -match 'Test Completed. Result=\{Fail\}' }).Count
$pass = ($lines | Where-Object { $_ -match 'Test Completed. Result=\{Success\}' }).Count
Write-Host "RESULT: $pass passed, $fail failed"
exit ($(if ($fail -gt 0) { 1 } else { 0 }))
