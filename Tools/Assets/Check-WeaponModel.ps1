# Reads a weapon .glb and reports what the game needs to know before it can hold it: size, triangle count, textures/materials, and whether the named
# parts and sockets the weapon code looks for are there. Run it on a download BEFORE importing it.
#   powershell -File Tools\Assets\Check-WeaponModel.ps1 -Glb ExternalAssets\glb\assault-rifle.glb [-Slot rifle|pistol|shotgun|rpg]
# Needs nothing but PowerShell: a .glb is a 12-byte header, a JSON chunk and a binary chunk.
param(
	[Parameter(Mandatory)] [string]$Glb,
	[ValidateSet("rifle", "pistol", "shotgun", "rpg", "none")] [string]$Slot = "none"
)
$bytes = [IO.File]::ReadAllBytes((Resolve-Path $Glb))
if ([BitConverter]::ToUInt32($bytes, 0) -ne 0x46546C67) { throw "not a .glb (bad magic)" }
$jsonLen = [BitConverter]::ToUInt32($bytes, 12)
$json = [Text.Encoding]::UTF8.GetString($bytes, 20, $jsonLen) | ConvertFrom-Json

# triangle count and overall size (metres, glTF is +Y up; the model's longest side is its length)
$tris = 0; $min = @(1e9, 1e9, 1e9); $max = @(-1e9, -1e9, -1e9)
foreach ($mesh in $json.meshes) {
	foreach ($p in $mesh.primitives) {
		if ($null -ne $p.indices) { $tris += [int]($json.accessors[$p.indices].count / 3) }
		elseif ($null -ne $p.attributes.POSITION) { $tris += [int]($json.accessors[$p.attributes.POSITION].count / 3) }
		$acc = $json.accessors[$p.attributes.POSITION]
		if ($acc.componentType -ne 5126) { continue }   # quantised positions: min/max are not in metres
		if ($acc.min -and $acc.max) { for ($i = 0; $i -lt 3; ++$i) { $min[$i] = [Math]::Min($min[$i], $acc.min[$i]); $max[$i] = [Math]::Max($max[$i], $acc.max[$i]) } }
	}
}
$size = @(0, 1, 2) | ForEach-Object { [Math]::Round(($max[$_] - $min[$_]) * 100, 1) }
$names = @($json.nodes | ForEach-Object { $_.name } | Where-Object { $_ })
$textures = if ($json.textures) { $json.textures.Count } else { 0 }
$materials = if ($json.materials) { $json.materials.Count } else { 0 }
$pbr = @($json.materials | Where-Object { $_.pbrMetallicRoughness.baseColorTexture -and $_.pbrMetallicRoughness.metallicRoughnessTexture -and $_.normalTexture }).Count

Write-Host ("{0}" -f (Split-Path $Glb -Leaf))
Write-Host ("  triangles (LOD0)   : {0:N0}" -f $tris)
if ($min[0] -gt 1e8) { Write-Host "  size               : unknown here (the file stores positions quantised); read the length in Unreal after the import - rifle 70-110 cm, pistol 14-30, shotgun 85-130" } else { Write-Host ("  size X/Y/Z (cm)    : {0} x {1} x {2}   (the longest side should be the weapon's length)" -f $size[0], $size[1], $size[2]) }
Write-Host ("  materials/textures : {0} materials, {1} textures, {2} with base colour + metal/rough + normal maps" -f $materials, $textures, $pbr)
Write-Host ("  named nodes ({0})   : {1}" -f $names.Count, (($names | Select-Object -First 40) -join ", "))

$need = switch ($Slot) {
	"rifle"   { @("bolt", "magazine", "muzzle", "sight", "grip_offhand", "shell_eject") }
	"pistol"  { @("slide", "magazine", "muzzle", "shell_eject") }
	"shotgun" { @("pump", "muzzle", "shell_eject") }
	"rpg"     { @("muzzle", "sight", "grip_offhand") }
	default   { @() }
}
if ($need.Count -gt 0) {
	Write-Host "  slot '$Slot' needs these parts or sockets (a name containing the word counts; Socket_Muzzle = muzzle, Socket_Optic = sight, Socket_Handguard = grip_offhand, Socket_Eject = shell_eject):"
	$alias = @{ muzzle = "Socket_Muzzle"; sight = "Socket_Optic"; grip_offhand = "Socket_Handguard"; shell_eject = "Socket_Eject" }
	foreach ($n in $need) {
		$hit = $names | Where-Object { $_ -like "*$n*" -or ($alias.ContainsKey($n) -and $_ -like "*$($alias[$n])*") } | Select-Object -First 1
		Write-Host ("    {0,-14} {1}" -f $n, $(if ($hit) { "found ($hit)" } else { "MISSING: add an empty node with this name, or the weapon code falls back to its defaults" }))
	}
}
