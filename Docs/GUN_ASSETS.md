# Gun models: what ships, what is missing, what to import

## Honest state

I cannot author a high-quality, correctly proportioned firearm mesh with PBR metal / polymer / wear textures from code. A model made of boxes and cylinders
would be a fake, so none was made. Every gun in the game is an imported third-party model.

Each weapon now names a **RETROFLESHED Arsenal** model first and the model it used before that second. The Arsenal pack cannot be downloaded without a
person clicking through itch.io, so until someone runs the fetch (below) every weapon keeps the mesh it had; nothing turns into a box. `ContactWeapons::ModelSlug`
makes that choice per weapon by asking `ContactAssets::HasModel`, so a half-finished fetch leaves the rest of the arsenal alone.

**Mount contract:** every usable gun needs hard markers `grip_main`, `grip_offhand`, and `magazine_geo0` / `shell_geo0`. Missing markers fall back to authored vectors and log once per slug (`CONTACT weapon mounts: …`) so a bad Arsenal import shows up in the log instead of looking like floating hands.

| Slot | Preferred model | Falls back to | Named parts the code uses |
|---|---|---|---|
| rifle (default carbine) | `rfa-m4a1` | `ph-bolt-rifle` (Poly Haven, CC0) | bolt, charging_handle, magazine, selector, trigger, grip_offhand, muzzle, shell_eject, sight |
| pistol (default) | `rfa-glock17` | `ph-service-pistol` (Poly Haven, CC0) | slide, magazine, trigger, muzzle, shell_eject, sight |
| shotgun | `rfa-remington870` | `ph-pump-shotgun` (3dassets.dev, CC0) | pump, shell, trigger, muzzle, grip_offhand, shell_eject, sight |
| RPG | `rfa-rpg7` | `rpg-7` (OpenGameArt, CC0) | muzzle, sight, grip_offhand, shell_eject |
| **+24 rifles, +12 pistols** | `rfa-*` (one per `EContactWeapon`) | `mwp-*` (3dassets.dev Mega Weapon Pack, CC0) | muzzle, sight, shell_eject, grip_offhand (+ slide/bolt/magazine where present) |

The two packs are not of the same quality, which is the point of the swap: the Mega Weapon Pack is AI-authored, invented designs with flat colours and no
texture maps, while the Arsenal guns are real firearms with base colour, normal and ORM maps at up to 2048, three LODs and a convex collider each. The
flat-pack material swap in `ContactAssets::EnhanceImportedLook` only touches `mwp-` and `ph-pump` slugs, so an Arsenal gun keeps its authored PBR.

Limits you should know about:

- **Wear** is whatever is painted into those three texture sets. The project does not add its own wear layer.
- The **marksman rifle and the carbine are drawn with the same rifle model** (the marksman is only slower-firing and deeper-sounding). There is no
  separate 7.62 model.
- Proportions were checked only by overall length (tests: rifle 70-110 cm, pistol 14-30, shotgun 85-130). I did not measure them against real drawings.

## Fetching the Arsenal guns (manual first step, then one command)

RETROFLESHED "Arsenal" (128 guns) is **free for commercial use with no credit required**, but it is **not** CC0: the licence forbids re-uploading it as an
asset pack and forbids its use as AI training data. Keep the archive out of any redistributed build and do not add the raw pack to a public mirror of this
repository.

1. Download **Arsenal 128 v2.1** from <https://retrofleshed.itch.io/arsenal-128-free-3d-guns> (Single-file GLB part 1 + part 2, plus Ammo/attachments) and unpack
   into `ExternalAssets/Arsenal/` (optics under `ExternalAssets/Arsenal/attachments/`). Subfolders are fine: the fetcher walks the tree. This was done once for
   the 2026-12-16 import; re-run only if you wipe `ExternalAssets/Arsenal/` or want a newer pack version.
2. `node ExternalAssets/tools/Fetch-ArsenalWeapons.mjs` — for each of the 40 guns the game names it finds the file by filename alias, drops the LOD1/LOD2 and
   collider nodes, renames the pack's sockets to the markers this project reads (`Socket_Muzzle` to `muzzle`, `Socket_Optic` to `sight`, `Socket_Handguard`
   to `grip_offhand`, `Socket_Eject` to `shell_eject`, `Socket_Grip` to `grip_main`), parents a real optic mesh onto `Socket_Optic` where the weapon is meant
   to be scoped, invents any marker the file lacks, then runs `convert.mjs` and copies the sidecar to `Content/Models/`. It prints one line per gun saying what
   it dropped and what it had to invent.
3. Import: close the editor, then
   `UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=Tools/Editor/ImportModels.py` with `CONTACT_IMPORT_LIST` set to the
   `rfa-*` slugs (comma separated) and `CONTACT_REIMPORT=1`.
4. Start the game. Each weapon picks its Arsenal mesh up on its own; no config change is needed beyond the four `[ContactWeaponModels]` lines that are already
   set to `rfa-*`.

The optic is the reason step 2 exists. The old guns' "sight" marker was a bare point on a flat moulded rail, so aiming looked down a blocky nub; the fetcher
attaches an actual optic body (red dot, holographic, prism or telescopic, chosen per weapon) at `Socket_Optic` and the existing `SanitizeOpticLocal` /
`MeasureStockBehindOptic` code then lines the eye up behind the real glass.

## What the game now does with them (Phase 3 code, all built and tested where noted)

- **Muzzle flash**: a short additive core, a few jets and a grey gas puff, scaled per weapon (pistol small, shotgun big) and halved when aiming so it does not
  hide the target; a point light at the muzzle for the same instant. Position comes from the model's `muzzle` node.
- **Shell ejection**: CC0 cartridge meshes (Pichuliru Flat Ammunition: 5.56×45 / 9×19 / 12 gauge) per shot, spawned at the model's `shell_eject` node, thrown up
  and back with the shooter's own speed, falling, bouncing and resting (pooled ISMs, max 96). The shotgun throws its hull when the pump is worked (0.45 s later).
  Import: `Tools/Editor/ImportCasings.py`. Tests: `Contact.Fx.Casings*`.
- **Case landing sound**: on hard ground (concrete, asphalt, metal, wood) a quiet, pitched-up metal impact, only when the shooter is near.
  This **reuses the recorded bullet-impact-on-metal clips**: there is no brass-case recording in the library.
- **Layered gun sound**: each shot is a synthesised/recorded muzzle layer (crack, blast, low boom, reverb tail), plus a separate supersonic crack
  placed where the bullet passes the listener (rifle rounds only), plus the impact at the hit. The shotgun's shot is **synthesised** (no recording).
- **Sway**: the rifle lags a quick turn of the view (less when aimed) and now also has a slow breathing figure-of-eight (about 3 mm at the hip, 1 mm aimed).
  This is a visual offset of the held weapon only; it does not move the bullet.

## Other free sources (NOT downloaded, NOT verified by me)

I found these by search. **Read the licence on the download page yourself before using any of them**; sites change terms.

| Source | What it is | Licence as listed | Notes |
|---|---|---|---|
| 3dassets.dev "Mega Weapon Pack" | about 173 GLB | CC0 1.0 | The site flags it as AI-generated and the designs are invented, not real weapons. Check quality and proportions by eye. |
| Polyy.AI "3D Low-Poly Guns Pack" (itch.io) | 25 guns | CC0 | Low-poly and "AI assisted"; probably too simple for this game's look. |
| Riclmbr "Realistic Gun Pack 25" | 25 realistic guns | listed as paid, yet claims CC0: **contradictory, do not use until clarified** | |
| tevy.dev | the three models already shipped | CC0 1.0 | More weapons may exist there: browse for slugs, and add any to `Tools/Assets/models.json`. |

## How to put a model into a slot

The slots are the four keys of `[ContactWeaponModels]` in `Config/DefaultGame.ini` (`Rifle=`, `Pistol=`, `Shotgun=`, `Rpg=`). Empty, or a model that has not been
imported, means the slot's fallback from the table above.

1. Download a `.glb` (glTF 2.0 binary) of the weapon. Use glTF's usual metres and +Y up. The loader maps the model frame the same way as the shipped guns, so
   if a new gun points the wrong way in game, its authoring axis differs: re-export it facing the way `assault-rifle.glb` does.
2. Check it before importing:
   `powershell -File Tools\Assets\Check-WeaponModel.ps1 -Glb <file.glb> -Slot rifle`
   It lists triangles, textures and which of the required parts are present:
   - rifle: `bolt`, `magazine`, `muzzle`, `sight`, `grip_offhand`, `shell_eject`
   - pistol: `slide`, `magazine`, `muzzle`, `shell_eject`
   - shotgun: `pump`, `muzzle`, `shell_eject`
   A name containing the word counts; the RETROFLESHED sockets map as `Socket_Muzzle` = muzzle, `Socket_Optic` = sight, `Socket_Handguard` = grip_offhand,
   `Socket_Eject` = shell_eject. A part that is missing falls back to a default position: the gun still works, but the flash, case or left hand will not
   sit exactly right.
3. Import it: `powershell -File Tools\Assets\Import-Weapon.ps1 -Glb <file.glb> -Slug my-rifle -Slot rifle`
   (needs node for the converter; close the editor first). The script prints the config line.
4. Put that line in `Config/DefaultGame.ini` under `[ContactWeaponModels]`, start the game, and look at the grip, sight line, magazine and the first shot.

Not verified: no third-party model has been run through steps 3-4 (the script was only run on the existing CC0 rifle with `-SkipImport`). The **rifle
reload and inspect animations** are authored around the shipped rifle's `magazine_geo0` node and bounds; a different rifle may need those tuned
(`ContactWeaponAnim`).
