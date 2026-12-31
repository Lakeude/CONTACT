# Photo-real asset swap (fact-checked)

Goal: replace procedural / game-stylized look with verified photoscanned or human-authored hyperreal assets. Nothing enters the game until it passes a fact-check in `Tools/Assets/photoreal_catalog.json`.

## What is already photo-real in-game

| Category | Asset | Verdict |
|---|---|---|
| Guns | RETROFLESHED Arsenal `rfa-*` | **Pass** — real firearms, 2K base/normal/ORM. Already preferred over `mwp-*`. |
| Casings | Pichuliru CC0 Flat Ammunition | **Pass** — real cartridge shapes. |
| Surfaces (new) | Poly Haven photoscans → `MI_*` | **Pass** — see below. |

## What was rejected (not photo-real enough)

| Asset | Why rejected |
|---|---|
| Mega Weapon Pack `mwp-*` | AI-authored invented guns, flat colours |
| Poly Haven trees as drop-in vegetation | Film meshes (millions of tris); need Megascans/Megaplants LODs |
| Broadside / anime soldier packs | Stylized |
| Random Sketchfab tanks/buildings | Mixed licences; break CONTACT wheel/door/turret node contracts |

## Surfaces (done this round)

1. `powershell -File Tools\Assets\Fetch-PhotorealSurfaces.ps1 -Res 2k`  
   Downloads only `verdict=pass` Poly Haven textures (CC0, human/photoscanned) into `ExternalAssets/photoreal/surfaces/<Kind>/`.
2. Close the editor, then:  
   `UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=Tools/Editor/ImportPhotorealTextures.py`  
   Overwrites `/Game/Textures/T_<Kind>_{BC,N,ORM}` and refreshes `MI_*`.

Credit: [Poly Haven](https://polyhaven.com) (CC0). Catalog maps each gameplay surface (Concrete, Asphalt, Soil, …) to a specific PH id with a written reason.

**Do not** re-run `ContactProcTexLibrary.generate_all_texture_assets` after this import — that would overwrite the photoscans with procedural noise. `BuildArt.py` already skips generation when `T_Grass_BC` exists.

## Still needed (manual / Epic account)

### Quixel Megascans (Fab)

As of Nov 2026 the full Megascans library is free again on Fab under the Fab Standard License (commercial projects OK; no standalone redistrib). These are true photogrammetry rocks, debris, ground and vegetation — the right upgrade for tevy trees/rocks/buildings props.

1. Sign into Fab with your Epic account.
2. Download Nanite-ready 3D assets (rocks, bark, debris, modular walls) into a local Fab library.
3. Migrate into `/Game/Imported/Megascans/...` and retarget vegetation / scenery spawners.

Cannot be scripted without Fab auth (project rule: Sketchfab/Fab need a user token).

### Character

**Done.** Grab3D Full (4K textures, skinned ~150k mesh with finger bones) is imported under `/Game/Characters/Soldier`. Pipeline: download Full + Rigged from grab3d.com → `skin_full_from_rig.mjs` → decimate → fix units → add fingers → uniform mask → `ImportSoldier.py` + `BuildSoldierPhys.py`.

### Vehicles & buildings

Keep tevy.dev until Megascans modular kits are wired. There is **no** free CC0 photogrammetry Humvee/tank pack that preserves CONTACT’s driven pivots (wheels, rotors, turrets). Blind swaps would break driving.

## Fact-check rule

Before adding any new third-party mesh or texture:

1. Open the publisher page; confirm licence (CC0 / Fab Standard / Arsenal commercial OK).
2. Confirm it is photogrammetry or carefully authored PBR of a **real** object — not AI flat-pack, not low-poly stylized.
3. Add an entry to `photoreal_catalog.json` with `verdict=pass|reject` and a one-line `why`.
4. Only then fetch / import.
