# Audio credits

Every recording in `Content/Audio` comes from an OpenGameArt.org page published under **CC0 1.0** (public-domain dedication; no attribution is required, listed here anyway). `Tools/Assets/oga.py` refuses pages that are not CC0, `Tools/Assets/build_audio.py` turns the downloads into `Content/Audio`.

| Source page | Used for |
|---|---|
| https://opengameart.org/content/100-cc0-sfx | Explosion, Footstep (ShallowWater) |
| https://opengameart.org/content/25-cc0-bang-firework-sfx | Explosion |
| https://opengameart.org/content/35-wooden-crackshitsdestructions | BulletImpact (Wood) |
| https://opengameart.org/content/4-dry-snow-steps | BulletImpact (Snow), Footstep (Snow) |
| https://opengameart.org/content/40-cc0-water-splash-slime-sfx | BulletImpact (Mud), BulletImpact (ShallowWater) |
| https://opengameart.org/content/41-snow-shoe-steps | Footstep (Snow) |
| https://opengameart.org/content/5-break-crunch-impacts | BulletImpact (Wood), DebrisCrash |
| https://opengameart.org/content/51-ui-sound-effects-buttons-switches-and-clicks | UIClick |
| https://opengameart.org/content/75-cc0-breaking-falling-hit-sfx | BulletImpact (Asphalt), BulletImpact (Concrete), BulletImpact (Glass), BulletImpact (Grass), BulletImpact (Gravel), BulletImpact (Metal), BulletImpact (Sand), BulletImpact (Snow), BulletImpact (Soil), BulletImpact (Stone), BulletImpact (Wood), DebrisCrash, Footstep (Glass) |
| https://opengameart.org/content/9-wet-snow-steps | Footstep (Snow) |
| https://opengameart.org/content/ambient-bird-sounds | Ambience |
| https://opengameart.org/content/breathing-tired | Breath |
| https://opengameart.org/content/crickets-ambient-noise-loopable | Ambience |
| https://opengameart.org/content/different-steps-on-wood-stone-leaves-gravel-and-mud | BulletImpact (Grass), BulletImpact (Gravel), Footstep (Grass), Footstep (Gravel), Footstep (Mud), Footstep (Stone), Footstep (Wood) |
| https://opengameart.org/content/fantozzis-footsteps-grasssand-stone | Footstep (Sand), Footstep (Stone) |
| https://opengameart.org/content/footsteps-0 | Footstep (Soil) |
| https://opengameart.org/content/gun-reload-sounds | Reload |
| https://opengameart.org/content/metal-footsteps-on-concrete | Footstep (Metal) |
| https://opengameart.org/content/muffled-distant-explosion | Explosion |
| https://opengameart.org/content/racing-car-engine-sound-loops | EngineLoop |
| https://opengameart.org/content/radio-noise-1 | RadioSquelch |
| https://opengameart.org/content/rain-long-thunder | Thunder |
| https://opengameart.org/content/rain-loopable | Ambience |
| https://opengameart.org/content/steps-in-wood-floor | Footstep (Wood) |
| https://opengameart.org/content/the-free-firearm-sound-library | PistolShot, RifleShot |
| https://opengameart.org/content/water-splash-and-sand-footsteps | BulletImpact (Sand), Footstep (Sand), Footstep (ShallowWater) |
| https://opengameart.org/content/wind1 | Ambience |

## Still synthesised (no CC0 recording used)
`BulletCrack`, engine body/RPM shaping beyond the loop sample, `ShotgunShot`, and `Ringing` (post-blast tinnitus for suppression deafness). The casing-landing "tink" reuses a metal impact recording. `BodyHit` / `BodyHurt` use the bank below when present; synth is fallback only (Neck PreferTag synthesises a choke). Nobody has listened to any of these through speakers.

## Body hit / hurt (added by `Tools/Assets/build_body_audio.py`)

| Source | Used for |
|---|---|
| https://freesound.org/people/JustInvoke/sounds/138478/ (CC0 Bullet Blood 1–4) | BodyHit |
| https://freesound.org/people/Breviceps/sounds/444723/ (CC0 Short cough / choke → gargle) | BodyHurt (Gargle) |
| https://opengameart.org/content/40-wet-towel-clubpoundhitattack-sounds | BodyHit |
| https://opengameart.org/content/15-vocal-male-strainhurtpainjump-sounds | BodyHurt |
| https://opengameart.org/content/grunts-male-death-and-pain | BodyHurt |
| https://opengameart.org/content/impact | BodyHit |
