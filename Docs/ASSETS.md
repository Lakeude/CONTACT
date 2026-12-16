# Imported assets

All third-party models come from **tevy.dev**, whose models are published under **CC0 1.0** (public domain; no attribution required, but credited here). The list is `Tools/Assets/models.json` (**76 models** after the build-kit round). Nothing else was downloaded: Sketchfab needs a user token, Fab/Megascans/MetaHuman need an Epic account.

## Pipeline (reproducible)
1. `Tools/Assets/Fetch-Assets.ps1 [-Only slug,slug]` downloads each `lod0.glb` to `ExternalAssets/glb/`, converts it with `ExternalAssets/tools/convert.mjs` (Node: decodes `EXT_meshopt_compression`, transcodes `KHR_texture_basisu` KTX2 to PNG, bakes every mesh node to world space in the model frame X-forward / Y-right / Z-up, writes `<slug>.parts.json` with every node's pivot, bounds and parent) to `ExternalAssets/ue/`, and copies the sidecar to `Content/Models/`.
2. `Tools/Editor/ImportModels.py` imports into `/Game/Imported/<Pascal>/<slug>/{StaticMeshes,Materials,Textures}` with Interchange (editor commandlet: `UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=...`). `CONTACT_REIMPORT=1` forces a re-import.
3. `Tools/Editor/SetupImportedMeshes.py` applies the per-group policy (idempotent): Nanite on for trees/shrubs/rocks/structures (off for meshes that have glass), capsule collision on tree trunks, 26-DOP on rocks, complex-as-simple on structures, box on props; and moves every alpha-masked material (leaves, needles, grass) onto `/Game/Materials/M_ImportedFoliage` (masked, two-sided).
4. Runtime: `ContactAssets::Spawn` (`ContactModels.h`) rebuilds a model's hierarchy as scene components so wheels, steering hubs, bolts and doors can be rotated about their real pivots. `AContactModelProp` is a replicated static decoration actor. Vegetation uses hierarchical instanced meshes.

`-ContactModels=slug,slug` (with `-ContactModelsDist=` / `-ContactModelsYaw=`) lays models out in front of the player for inspection.

## Where they are used
| Use | Models |
|---|---|
| Held weapon | assault-rifle, service-pistol, pump-shotgun, **rpg-7** (OGA CC0) |
| Drivable vehicles | military-utility-vehicle, pickup-truck, offroad-4x4, ambulance, semi-truck, main-battle-tank, tracked-infantry-fighting-vehicle, utility-helicopter, light-helicopter, vintage-prop-fighter (table: ContactVehicleSpec.cpp) |
| Parked static scenery | (the towed-howitzer below only; every other vehicle is drivable) |
| Vegetation | silver-birch, european-beech, aspen, scots-pine, norway-spruce, young-spruce, dead-spruce, hazel-shrub, juniper-shrub, bracken-fern, grass-clump (dense scatter + wind lean), granite-boulder, limestone-boulder-medium, half-buried-boulder |
| Base scenery | military-guard-tower, timber-sandbag-bunker, sandbag-wall-straight/corner, sandbag-firing-position, concrete-block-barricade, road-barrier, shipping-container-40ft, camouflage-net-on-poles, camping-tent, radio-mast-camp, pine-supply-crate, ammo-can, first-aid-kit, hiking-backpack, outdoor-back-stretcher, towed-howitzer |
| Placed in the Kestrel Ridge, Port Harrow, Hollow Town and TEST maps (see `ContactMapScenery.cpp`) | village-house, warehouse, school-building, hospital-building, apartment-block, factory-hall, shipping-container-40ft |
| **Player-placed (build mode, T)** | 49 catalog entries spanning fortifications, bunker modules, tents, containers, supply crates, ground weapons, masts and rocks (see `ContactBuild.cpp`). Uses existing base scenery models plus 24 newly imported kits below. |
| Imported but not placed as map scenery | wooden-interior-door, steel-security-door, grass-clump (weapons are held or build-placed) |

## Limits
- Models are game-quality PBR assets, not photogrammetry scans.
- Imported size is about 190 MB of `Content/Imported`; `ExternalAssets/` (sources, `node_modules`) is not needed at runtime.
- Other free sources identified but not used: Mint.gg (static vehicles), Poly Haven (small props).

## Character model
**Soldier** - Grab3D, CC0 (rigged GLB/FBX, `ExternalAssets/soldier/`). Decimated to 50,000 triangles (`ExternalAssets/tools/decimate_skinned.mjs`), units fixed (`fix_skinned_units.mjs`), imported by `Tools/Editor/ImportSoldier.py` to `/Game/Characters/Soldier`. `T_Soldier_UniformMask` (made by us) marks cloth vs skin for the country tint. Runtime: `Source/ContactBody/Private/ContactSoldierBody.cpp`. Only the male soldier is used.

## Audio
Real CC0 recordings, selected and trimmed by `Tools/Audio` into `Content/Audio` (manifest: `Content/Audio/manifest.json`); sources and licences per clip are in `Docs/AUDIO_CREDITS.md`. `ExternalAssets/audio/raw` holds the original downloads (about 400 MB, regenerable, not needed at runtime). The project has no `.gitignore`; add one before committing `ExternalAssets/`, `Intermediate/`, `Saved/` and `Binaries/`.

## Made in code (no external source)
Worn gear (helmet, plate carrier, patrol pack, utility belt, knee pads: `ContactSoldierGear.cpp`), the camouflage uniform texture, terrain and surface textures, and the rain/snow material.


## Derived: soldier finger rig
The Grab3D soldier (CC0) was modified by ExternalAssets/tools/add_fingers.mjs, which adds 30 finger joints and re-weights the glove vertices. It is our modification of that CC0 asset, not a separate download. Ring and little finger curl is weak (see STATUS).

## 2026-12-15 note
No new third-party assets this round. Pistol and shotgun use the already-imported `service-pistol` and `pump-shotgun` models; the marksman reuses the assault-rifle model and the automatic rifleman the carbine model. The menu viewfinder, map sketch and replay bar are drawn in code (no textures).

## 2026-12-16 note - guns and effects
- Guns: no new models. The three CC0 tevy.dev weapon models are unchanged; see `Docs/GUN_ASSETS.md` for the audit, candidate free sources (licences to be verified by you) and the import slots.
- Effects (`ContactFx`): sprites use two procedural materials built in code (`Tools/Editor/BuildFx.py`: `M_ContactParticle`, `M_ContactParticleAdd`); no external texture or sound was added. The shell-case landing sound reuses the recorded bullet-impact-on-metal clips from `Docs/AUDIO_CREDITS.md`.

## 2026-12-15 note - Mega Weapon Pack arsenal (3dassets.dev)
- **Source:** [Mega Weapon Pack](https://3dassets.dev/packs/mega-weapon-pack) (CC0 1.0). AI-authored invented designs; no real makes/models.
- **Added:** 24 rifles + 12 pistols/revolvers (`mwp-*` slugs). Markers (`muzzle`, `sight`, `shell_eject`, `grip_offhand`) injected by `ExternalAssets/tools/Fetch-MegaWeapons.mjs` from the pack's connector metadata, then `convert.mjs` + `ImportModels.py`.
- **In game:** new `EContactWeapon` values each map to their own mesh. Pick the **Armory** role to cycle every gun. Marksman role uses `mwp-marksman-rifle`.

## 2026-12-15 note - spent cartridge casings (OpenGameArt)
- **Source:** [CC0 Flat Ammunition](https://opengameart.org/content/cc0-flat-ammunition) by Pichuliru (CC0). Loose rounds used: `5.56x45`, `9x19`, `12 Gauge` from the pack's `Loose Ammo` folder.
- **Pipeline:** zip under `ExternalAssets/Casings/`, converted GLBs in `ExternalAssets/ue/casing-{rifle,pistol,shotgun}.glb`, import via `Tools/Editor/ImportCasings.py` to `/Game/Imported/Casings/SM_Casing{Rifle,Pistol,Shotgun}`.
- **In game:** `ContactFx::EjectCasing` instances the matching mesh (falls, bounces, rests). Cylinder fallback if the import has not been run.

## 2026-12-15/16 note - build kit (24 new CC0 models from tevy.dev)
Downloaded, converted and imported for field building: `earth-filled-barrier-block`, `sandbag-wall-curved`, `foam-barrier`, `tyre-barrier`, `tyre-and-pallet-barricade`, `blue-wooden-sawhorse-barrier`, `corrugated-sheet-barricade-fence`, `car-door-shield-barricade`, `cold-war-bunker-blast-door`, `cold-war-bunker-corridor-straight`, `cold-war-bunker-corridor-corner`, `cold-war-bunker-t-junction`, `cold-war-bunker-control-room`, `cold-war-bunker-stair-down`, `container-stack-20-ft-three-high`, `black-steel-street-bollard`, `folding-steel-bollard`, `steel-crowd-control-barrier`, `container-yard-floodlight-mast`, `floodlight-mast`, `timber-sawhorse`, `wooden-pallet`, `wooden-palisade-watchtower`, `concrete-wall`. All CC0 1.0. Catalog size in game: **49** placeable pieces (more than 30).

## 2026-12-15 note - RPG-7 (OpenGameArt)
- **Source:** OpenGameArt RPG-7 FBX + texture (public domain / CC0 listing on OGA; FBX dated 2016). Converted with Godot `FBX2glTF`, scaled/centred (`ExternalAssets/tools/prep_rpg.mjs`), baked by `convert.mjs`, imported to `/Game/Imported/Rpg7/rpg-7`.
- **In game:** `[ContactWeaponModels] Rpg=rpg-7` in `Config/DefaultGame.ini`. Clear that line to fall back to the procedural `ContactModels::BuildRpg` stand-in.
- **Markers:** `muzzle`, `sight`, `grip_offhand`, `shell_eject` (empties added in prep). ~1014 triangles, one albedo texture.