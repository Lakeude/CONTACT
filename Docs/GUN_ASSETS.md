# Gun models: what ships, what is missing, what to import

## Honest state

I cannot author a high-quality, correctly proportioned firearm mesh with PBR metal / polymer / wear textures from code. A model made of boxes and cylinders
would be a fake, so none was made. The guns in the game are the **imported CC0 models from tevy.dev** (already in the project, see `Docs/ASSETS.md`):

| Slot | Slug | Triangles (LOD0) | Textures | Named parts the code uses |
|---|---|---|---|---|
| rifle (default carbine) | `assault-rifle` | 38,446 | 1 material: base colour, normal, ORM (occlusion / roughness / metal) | bolt, charging_handle, magazine, selector, trigger, grip_offhand, muzzle, shell_eject, sight |
| pistol (default) | `service-pistol` | 10,948 | same | slide, magazine, trigger, muzzle, shell_eject, sight |
| shotgun | `pump-shotgun` | 23,528 | same | pump, shell, trigger, muzzle, grip_offhand, shell_eject, sight |
| RPG | `rpg-7` (OpenGameArt CC0) | 1,014 | 1 albedo | muzzle, sight, grip_offhand, shell_eject |
| **+24 rifles, +12 pistols** | `mwp-*` (3dassets.dev Mega Weapon Pack, CC0) | ~20–40k each | flat PBR colours (no maps) | muzzle, sight, shell_eject, grip_offhand (+ slide/bolt/magazine where present) |

Limits you should know about:

- **Wear** is whatever is painted into those three texture sets. The project does not add its own wear layer.
- The **marksman rifle and the carbine are drawn with the same rifle model** (the marksman is only slower-firing and deeper-sounding). There is no
  separate 7.62 model.
- Proportions were checked only by overall length (tests: rifle 70-110 cm, pistol 14-30, shotgun 85-130). I did not measure them against real drawings.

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

## Free models worth trying (NOT downloaded, NOT verified by me)

I found these by search. **Read the licence on the download page yourself before using any of them**; sites change terms.

| Source | What it is | Licence as listed | Notes |
|---|---|---|---|
| RETROFLESHED "Arsenal" (itch.io) | about 128 guns, GLB/glTF, LOD0-2, PBR textures to 2048, articulated named parts, sockets `Socket_Muzzle`, `Socket_Optic`, `Socket_Handguard`, `Socket_Grip`, `Socket_Eject` | "free for commercial use, no credit"; no re-upload, no use in AI training data | Best fit: it already has sockets the checker understands. Needs a manual click-through download on itch.io. |
| 3dassets.dev "Mega Weapon Pack" | about 173 GLB | CC0 1.0 | The site flags it as AI-generated and the designs are invented, not real weapons. Check quality and proportions by eye. |
| Polyy.AI "3D Low-Poly Guns Pack" (itch.io) | 25 guns | CC0 | Low-poly and "AI assisted"; probably too simple for this game's look. |
| Riclmbr "Realistic Gun Pack 25" | 25 realistic guns | listed as paid, yet claims CC0: **contradictory, do not use until clarified** | |
| tevy.dev | the three models already shipped | CC0 1.0 | More weapons may exist there: browse for slugs, and add any to `Tools/Assets/models.json`. |

## How to put a model into a slot

The slots are the three keys of `[ContactWeaponModels]` in `Config/DefaultGame.ini` (`Rifle=`, `Pistol=`, `Shotgun=`). Empty means the shipped model.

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
