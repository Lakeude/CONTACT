# Reports what a converted model's parts sidecar contains: overall size in cm (model frame X fwd / Y right / Z up), and the
# named pivots the vehicle and weapon code look for (wheels, steering hubs, doors, rotors, markers).
#   powershell -File Tools\Assets\Inspect-Model.ps1 -Slug offroad-4x4 [-Nodes]
param(
	[Parameter(Mandatory)] [string[]]$Slug,
	[switch]$Nodes
)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path

foreach ($s in $Slug) {
	$path = Join-Path $root "Content\Models\$s.parts.json"
	if (-not (Test-Path $path)) { Write-Host "$s : no sidecar"; continue }
	$parts = (Get-Content $path -Raw | ConvertFrom-Json).parts
	$mn = @(1e9, 1e9, 1e9); $mx = @(-1e9, -1e9, -1e9)
	foreach ($p in $parts) {
		if (-not $p.boundsMin) { continue }
		for ($i = 0; $i -lt 3; ++$i) {
			$mn[$i] = [Math]::Min($mn[$i], $p.boundsMin[$i]); $mx[$i] = [Math]::Max($mx[$i], $p.boundsMax[$i])
		}
	}
	# The sidecar is in metres and in the converter's frame; the game reads it as centimetres and maps (0, 2, 1) -> (X, Y, Z).
	$cm = @(0, 1, 2) | ForEach-Object { [Math]::Round(($mx[$_] - $mn[$_]) * 100, 1) }
	$len = $cm[0]; $width = $cm[2]; $height = $cm[1]
	$meshes = @($parts | Where-Object { $_.mesh }).Count
	Write-Host ("{0}" -f $s)
	Write-Host ("  Unreal X/Y/Z (cm): {0} long x {1} wide x {2} high" -f $len, $width, $height)
	Write-Host ("  height range (cm): {0} .. {1}" -f [Math]::Round($mn[1] * 100, 1), [Math]::Round($mx[1] * 100, 1))
	Write-Host ("  nodes / meshes   : {0} / {1}" -f $parts.Count, $meshes)
	$key = @($parts | Where-Object { $_.node -match '^(wheel_|steer_|road_wheel_|sprocket|idler|door_|main_rotor|tail_rotor|front_rotor|rear_rotor|ramp|turret|gun$|muzzle|sight|shell_eject|grip_offhand|magazine|slide|bolt|pump)' } | ForEach-Object { $_.node })
	Write-Host ("  key pivots ({0,2})  : {1}" -f $key.Count, ($key -join ", "))
	if ($Nodes) { Write-Host ("  all nodes        : " + (($parts | ForEach-Object { $_.node }) -join ", ")) }
}
