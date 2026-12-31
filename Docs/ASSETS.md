# Imported assets

Most third-party models come from **tevy.dev**, whose models are published under **CC0 1.0** (public domain; no attribution required, but credited here). The list is `Tools/Assets/models.json` (**76 models** after the build-kit round). The exceptions are the guns, the casings and the soldier, each credited in its own note below. Sketchfab needs a user token and Fab/Megascans/MetaHuman need an Epic account, so neither was used.

Where a slug the game uses differs from the tevy slug it is fetched from, the pair is listed under `sources` in `Tools/Assets/models.json` (`offroad-4x4` is tevy's `suv`, `vintage-prop-fighter` is tevy's `delta-fighter`). The game's slug is the fixed one: code, maps and tests key off it.

## Pipeline (reproducible)
1. `Tools/Assets/Fetch-Assets.ps1 [-Only slug,slug]` downloads each `lod0.glb` to `ExternalAssets/glb/`, converts it with `ExternalAssets/tools/convert.mjs` (Node: decodes `EXT_meshopt_compression`, transcodes `KHR_texture_basisu` KTX2 to PNG, bakes every mesh node to world space in the model frame X-forward / Y-right / Z-up, writes `<slug>.parts.json` with every node's pivot, bounds and parent) to `ExternalAssets/ue/`, and copies the sidecar to `Content/Models/`.
2. `Tools/Editor/ImportModels.py` imports into `/Game/Imported/<Pascal>/<slug>/{StaticMeshes,Materials,Textures}` with Interchange (editor commandlet: `UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=...`). `CONTACT_REIMPORT=1` forces a re-import.
3. `Tools/Editor/SetupImportedMeshes.py` applies the per-group policy (idempotent): Nanite on for trees/shrubs/rocks/structures (off for meshes that have glass), capsule collision on tree trunks, 26-DOP on rocks, complex-as-simple on structures, box on props; and moves every alpha-masked material (leaves, needles, grass) onto `/Game/Materials/M_ImportedFoliage` (masked, two-sided).
4. Runtime: `ContactAssets::Spawn` (`ContactModels.h`) rebuilds a model's hierarchy as scene components so wheels, steering hubs, bolts and doors can be rotated about their real pivots. `AContactModelProp` is a replicated static decoration actor. Vegetation uses hierarchical instanced meshes.

`-ContactModels=slug,slug` (with `-ContactModelsDist=` / `-ContactModelsYaw=`) lays models out in front of the player for inspection.

## Where they are used
| Use | Models |
|---|---|
| Held weapon | `rfa-*` (RETROFLESHED Arsenal, 40 guns), each falling back to the `ph-*` / `mwp-*` / `rpg-7` model it replaced until the pack is fetched — see `Docs/GUN_ASSETS.md` |
| Drivable vehicles | military-utility-vehicle, pickup-truck, offroad-4x4, ambulance, semi-truck, main-battle-tank, tracked-infantry-fighting-vehicle, utility-helicopter, light-helicopter, vintage-prop-fighter (table: ContactVehicleSpec.cpp) |
| Parked static scenery | (the towed-howitzer below only; every other vehicle is drivable) |
| Vegetation | silver-birch, european-beech, aspen, scots-pine, norway-spruce, young-spruce, dead-spruce, hazel-shrub, juniper-shrub, bracken-fern, grass-clump (dense scatter + wind lean), granite-boulder, limestone-boulder-medium, half-buried-boulder |
| Base scenery | military-guard-tower, timber-sandbag-bunker, sandbag-wall-straight/corner, sandbag-firing-position, concrete-block-barricade, road-barrier, shipping-container-40ft, camouflage-net-on-poles, camping-tent, radio-mast-camp, pine-supply-crate, ammo-can, first-aid-kit, hiking-backpack, outdoor-back-stretcher, towed-howitzer |
| Placed in the Kestrel Ridge, Port Harrow, Hollow Town and TEST maps (see `ContactMapScenery.cpp`) | village-house, warehouse, school-building, hospital-building, apartment-block, factory-hall, shipping-container-40ft |
| **Player-placed (build mode, T)** | 49 catalog entries spanning fortifications, bunker modules, tents, containers, supply crates, ground weapons, masts and rocks (see `ContactBuild.cpp`). Uses existing base scenery models plus 24 newly imported kits below. |
| Imported but not placed as map scenery | wooden-interior-door, steel-security-door, grass-clump (weapons are held or build-placed) |

## Limits
- Most **meshes** are still game-quality PBR (tevy.dev), not photogrammetry scans. Guns use Arsenal (`rfa-*`). Surface **materials** can be swapped to Poly Haven photoscans — see `Docs/PHOTOREAL_ASSETS.md` and `Tools/Assets/photoreal_catalog.json`.
- Imported size is about 190 MB of `Content/Imported`; `ExternalAssets/` (sources, `node_modules`) is not needed at runtime.
- Megascans (Fab) is the preferred next step for photo-real rocks/vegetation/buildings; it needs an Epic login and cannot be fetched by script.

## Photo-real surfaces (Poly Haven CC0)
`Tools/Assets/Fetch-PhotorealSurfaces.ps1` downloads fact-checked 2K maps; `Tools/Editor/ImportPhotorealTextures.py` replaces `/Game/Textures/T_*` and refreshes `MI_*`. Do not regenerate procedural textures after that import.

## Character model
**Soldier** - Grab3D Full quality (CC0): 4K PBR maps + ~150k triangles (skinned from the Full 800k static onto the Grab3D armature via `ExternalAssets/tools/skin_full_from_rig.mjs`, then `decimate_skinned.mjs` → `fix_skinned_units.mjs` → `add_fingers.mjs` → `make_uniform_mask.mjs`). Imported by `Tools/Editor/ImportSoldier.py` to `/Game/Characters/Soldier`. `T_Soldier_UniformMask` marks cloth vs skin for the country tint. Runtime: `Source/ContactBody/Private/ContactSoldierBody.cpp`. Only the male soldier is used.

## Audio
Real CC0 recordings, selected and trimmed by `Tools/Audio` into `Content/Audio` (manifest: `Content/Audio/manifest.json`); sources and licences per clip are in `Docs/AUDIO_CREDITS.md`. `ExternalAssets/audio/raw` holds the original downloads (about 400 MB, regenerable, not needed at runtime). The project has no `.gitignore`; add one before committing `ExternalAssets/`, `Intermediate/`, `Saved/` and `Binaries/`.

## Made in code (no external source)
Worn gear (helmet, plate carrier, patrol pack, utility belt, knee pads: `ContactSoldierGear.cpp`), the camouflage uniform texture, terrain and surface textures, and the rain/snow material.


## Derived: soldier finger rig
The Grab3D soldier (CC0) was modified by ExternalAssets/tools/add_fingers.mjs, which adds 30 finger joints and re-weights the glove vertices. It is our modification of that CC0 asset, not a separate download. Ring and little finger curl is weak (see STATUS).

## 2026-12-15 note
No new third-party assets this round. Pistol and shotgun use the already-imported `service-pistol` and `pump-shotgun` models; the marksman reuses the assault-rifle model and the automatic rifleman the carbine model. The menu viewfinder, map sketch and replay bar are drawn in code (no textures).

## 2026-12-16 note - guns and effects
- Guns: no new models in this round (the Arsenal swap below came later the same day); see `Docs/GUN_ASSETS.md` for the audit, candidate free sources (licences to be verified by you) and the import slots.
- Effects (`ContactFx`): sprites use two procedural materials built in code (`Tools/Editor/BuildFx.py`: `M_ContactParticle`, `M_ContactParticleAdd`); no external texture or sound was added. The shell-case landing sound reuses the recorded bullet-impact-on-metal clips from `Docs/AUDIO_CREDITS.md`.

## 2026-12-16 note - real firearms (RETROFLESHED Arsenal) and a refreshed vehicle fleet

**Guns.** All 40 weapons now name a [RETROFLESHED Arsenal](https://retrofleshed.itch.io/arsenal) model (`rfa-*`): real firearms with base colour, normal and ORM
maps to 2048, three LODs and a convex collider, in place of the AI-authored Mega Weapon Pack designs and the three Poly Haven guns. The licence is **free for
commercial use, no credit required, but not CC0**: no re-uploading it as an asset pack, and no use as AI training data. itch.io will not serve the archive to a
script, so the download is a manual step and the pack is not in this repository. Until someone does it, every weapon keeps the mesh it had — see
`Docs/GUN_ASSETS.md` for the fetch, the per-weapon fallback and what `ExternalAssets/tools/Fetch-ArsenalWeapons.mjs` does to the sockets and the optics.

**Vehicles.** Six of the ten drivable vehicles were re-fetched from tevy.dev as genuinely different models (the other four were already tevy's latest and no
better model there kept the node names the code drives). The fleet lost its six near-duplicate twins (`armoured-scrap-truck`, `muscle-car`, `tow-truck`,
`fire-engine`, `cement-mixer-truck`, `stealth-fighter` — each was byte-identical to a vehicle already in the list) and six labels in `ContactVehicleSpec.cpp`
were corrected to describe the mesh that actually loads. `vintage-prop-fighter` now loads tevy's `delta-fighter`: the spec's box, seats, eye point and tricycle
gear were re-measured off that airframe with `Tools/Assets/Inspect-Model.ps1`. The slug is historical and stays, because maps and tests use it.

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