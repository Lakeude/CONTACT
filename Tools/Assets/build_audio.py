"""Turn the downloaded CC0 recordings (ExternalAssets/audio/raw, fetched with oga.py) into the game's audio bank.

Output (read at runtime by ContactAudio, no editor import needed):
  Content/Audio/<Sound>/<name>.wav     16-bit mono PCM
  Content/Audio/manifest.json          which clip is for which sound / surface / distance
  Docs/AUDIO_CREDITS.md                every source page, author link and licence

  python Tools/Assets/build_audio.py
Every source page used here is licensed CC0 1.0 on opengameart.org (oga.py refuses to download anything else).
"""
import csv
import glob
import json
import math
import os
import sys

import numpy as np
import soundfile as sf
from scipy.signal import butter, resample_poly, sosfilt
from math import gcd

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
RAW = os.path.join(ROOT, "ExternalAssets", "audio", "raw")
OUT = os.path.join(ROOT, "Content", "Audio")

CLIPS = []      # manifest rows
CREDITS = {}    # page slug -> title


def src(slug, pattern):
    paths = sorted(glob.glob(os.path.join(RAW, slug, "**", pattern), recursive=True))
    if not paths:
        print("MISSING", slug, pattern)
    return paths


def load_mono(path):
    x, sr = sf.read(path, dtype="float32", always_2d=True)
    return x.mean(axis=1), sr


def resample(x, sr, target):
    if sr == target:
        return x
    g = gcd(int(sr), int(target))
    return resample_poly(x, target // g, sr // g).astype(np.float32)


def trim(x, sr, floor_db=-48.0, pre_ms=4.0, tail_db=-55.0):
    """Cut leading silence (keeping a few ms) and the trailing near-silence."""
    a = np.abs(x)
    if a.max() <= 1e-6:
        return x
    peak = a.max()
    lead = np.argmax(a > peak * 10 ** (floor_db / 20))
    lead = max(0, lead - int(sr * pre_ms / 1000))
    env = np.convolve(a, np.ones(int(sr * 0.01)) / int(sr * 0.01), mode="same")
    idx = np.where(env > peak * 10 ** (tail_db / 20))[0]
    end = idx[-1] + 1 if len(idx) else len(x)
    return x[lead:end]


def fade_out(x, sr, ms=25):
    n = min(len(x), int(sr * ms / 1000))
    if n > 1:
        x = x.copy()
        x[-n:] *= np.linspace(1, 0, n, dtype=np.float32) ** 2
    return x


def normalise(x, peak=0.9):
    m = np.abs(x).max()
    return x if m < 1e-6 else (x * (peak / m)).astype(np.float32)


def slices(x, sr, min_gap=0.12, thr_db=-28, max_len=0.8, pre=0.012):
    """Split a recording of several events (steps, shots) at its onsets."""
    win = max(1, int(sr * 0.004))
    env = np.convolve(np.abs(x), np.ones(win) / win, mode="same")
    ref = env.max()
    above = env > ref * 10 ** (thr_db / 20)
    onsets, last = [], -10 ** 9
    for i in np.where(above)[0]:
        if i - last > sr * min_gap:
            onsets.append(i)
        last = i
    out = []
    for k, o in enumerate(onsets):
        s = max(0, o - int(sr * pre))
        e = min(len(x), o + int(sr * max_len)) if k + 1 == len(onsets) else min(onsets[k + 1] - int(sr * pre), o + int(sr * max_len))
        if e - s > sr * 0.04:
            out.append(x[s:e])
    return out


def make_loop(x, sr, fade_s=1.5):
    n = int(sr * fade_s)
    if len(x) <= 2 * n:
        return x
    t = np.linspace(0, np.pi / 2, n, dtype=np.float32)
    head = x[:n] * np.sin(t) + x[-n:] * np.cos(t)     # equal-power blend of the end into the start
    return np.concatenate([head, x[n:-n]]).astype(np.float32)


def lowpass(x, sr, hz):
    return sosfilt(butter(2, hz / (sr / 2), btype="low", output="sos"), x).astype(np.float32)


def add(sound, surface, name, x, sr, slug, gain=1.0, min_cm=0, max_cm=0, peak=0.9, target_sr=None, shape=True, loop=False, credit=None):
    if shape:
        x = fade_out(trim(x, sr), sr)
    x = normalise(x, peak)
    if target_sr:
        x = resample(x, sr, target_sr)
        sr = target_sr
    d = os.path.join(OUT, sound)
    os.makedirs(d, exist_ok=True)
    fname = "%s.wav" % name.replace("*", "any")
    sf.write(os.path.join(d, fname), x, sr, subtype="PCM_16")
    row = {"sound": sound, "surface": surface, "file": "%s/%s" % (sound, fname), "gain": gain, "seconds": round(len(x) / sr, 3), "source": slug}
    if min_cm:
        row["minDistCm"] = min_cm
    if max_cm:
        row["maxDistCm"] = max_cm
    CLIPS.append(row)
    CREDITS[slug] = credit or slug


def pitch_variants(x, sr, ratios):
    """A few resampled copies (the pitch moves with the speed, like a different person / shoe)."""
    out = []
    for r in ratios:
        num = int(round(r * 1000))
        g = gcd(num, 1000)
        out.append(resample_poly(x, 1000 // g, num // g).astype(np.float32))
    return out


def sheet_for(slug):
    """Filename -> description from the firearm library's master sheet."""
    sheet = {}
    csvp = glob.glob(os.path.join(RAW, slug, "**", "Prepared Master Sheet.csv"), recursive=True)
    if csvp:
        for row in csv.DictReader(open(csvp[0], encoding="utf8", errors="replace")):
            sheet[row["Filename"]] = row["Description"].lower()
    return sheet


def main():
    if os.path.isdir(OUT):
        for f in glob.glob(os.path.join(OUT, "*", "*.wav")):
            os.remove(f)
    os.makedirs(OUT, exist_ok=True)

    # --------------------------------------------------------------------- footsteps
    STEP = dict(peak=0.7, target_sr=44100)

    def steps(surfaces, slug, paths, tag, slice_it=False, variants=None, max_len=0.5, gain=1.0, credit=None):
        n = 0
        for p in paths:
            x, sr = load_mono(p)
            parts = slices(x, sr, max_len=max_len) if slice_it else [x]
            for part in parts:
                for k, v in enumerate(pitch_variants(part, sr, variants) if variants else [part]):
                    n += 1
                    for s in surfaces:
                        add("Footstep", s, "%s_%s_%02d" % (s.lower(), tag, n), v, sr, slug, gain=gain, credit=credit, **STEP)
        return n

    kdd = "different-steps-on-wood-stone-leaves-gravel-and-mud"
    steps(["Stone"], "fantozzis-footsteps-grasssand-stone", src("fantozzis-footsteps-grasssand-stone", "Fantozzi-Stone*.flac"), "fanto")
    steps(["Stone"], kdd, src(kdd, "stone01.ogg"), "kdd", variants=[0.94, 1.0, 1.07])
    steps(["Wood"], kdd, src(kdd, "wood0*.ogg"), "kdd", max_len=0.35, variants=[0.92, 1.0, 1.1])
    steps(["Wood"], "steps-in-wood-floor", src("steps-in-wood-floor", "*.wav"), "floor", slice_it=True, max_len=0.5)
    steps(["Metal"], "metal-footsteps-on-concrete", src("metal-footsteps-on-concrete", "metal_steps_*.wav")[:12], "mc", gain=1.0)
    steps(["Gravel"], kdd, src(kdd, "gravel.ogg"), "kdd", slice_it=True, max_len=0.45, variants=[0.93, 1.0, 1.08])
    steps(["Sand"], "fantozzis-footsteps-grasssand-stone", src("fantozzis-footsteps-grasssand-stone", "Fantozzi-Sand*.flac"), "fanto")
    steps(["Sand"], "water-splash-and-sand-footsteps", src("water-splash-and-sand-footsteps", "sand_footsteps_0.mp3"), "seq", slice_it=True, max_len=0.5)
    steps(["Mud"], kdd, src(kdd, "mud02.ogg"), "kdd", variants=[0.9, 0.97, 1.05, 1.12], gain=1.2)
    steps(["Grass"], kdd, src(kdd, "leaves0*.ogg"), "kdd", variants=[0.95, 1.0, 1.06])
    steps(["Soil"], "footsteps-0", [p for p in src("footsteps-0", "0*.ogg") if any(k in p for k in ("01-", "03-", "04-", "05-"))], "gen", max_len=0.35, variants=[0.94, 1.0, 1.07])
    steps(["Snow"], "4-dry-snow-steps", src("4-dry-snow-steps", "snow_step_dry-0*.flac"), "dry")
    steps(["Snow"], "9-wet-snow-steps", src("9-wet-snow-steps", "snow_step_wet-0*.flac")[:5], "wet")
    steps(["Snow"], "41-snow-shoe-steps", src("41-snow-shoe-steps", "Corsica_S-Snow_Shoes-0[1-4].flac"), "shoe")
    steps(["ShallowWater"], "water-splash-and-sand-footsteps", src("water-splash-and-sand-footsteps", "splash[12]_0.wav"), "splash", max_len=0.7)
    steps(["ShallowWater"], "100-cc0-sfx", src("100-cc0-sfx", "splash_0[12].ogg"), "splash", max_len=0.7)
    steps(["Glass"], "75-cc0-breaking-falling-hit-sfx", src("75-cc0-breaking-falling-hit-sfx", "bfh1_glass_falling_0[1-4].ogg"), "shards", max_len=0.5)

    # --------------------------------------------------------------------- firearms (real recordings of an AR-15 and a 1911, Walther PPQ, SKS)
    fa = "the-free-firearm-sound-library"
    sheet = {}
    csvp = glob.glob(os.path.join(RAW, fa, "**", "Prepared Master Sheet.csv"), recursive=True)
    if csvp:
        for row in csv.DictReader(open(csvp[0], encoding="utf8", errors="replace")):
            sheet[row["Filename"]] = row["Description"].lower()

    def gun(sound, gun_dir, near, name, gain=1.0):
        for p in src(fa, "*.wav"):
            if os.path.basename(os.path.dirname(p)) != gun_dir:
                continue
            d = sheet.get(os.path.basename(p), "")
            if ("burst" in d) or ("near distance" in d) != near:
                continue
            x, sr = load_mono(p)
            x = x[: int(sr * 4.5)]   # one shot (some takes carry a longer room tail or a second event)
            add(sound, "*", "%s_%s_%s" % (name, "near" if near else "mid", os.path.splitext(os.path.basename(p))[0]), x, sr, fa, gain=gain, peak=0.95,
                min_cm=0 if near else 6000, target_sr=44100)
    # (the old one-clip-per-file gun() above is superseded by weapon_audio.build_guns: every shot is cut out and processed)
    import weapon_audio
    weapon_audio.build_guns(sys.modules[__name__])
    weapon_audio.build_impacts(sys.modules[__name__])
    weapon_audio.build_breath(sys.modules[__name__])

    # --------------------------------------------------------------------- impacts, explosions, debris
    bfh = "75-cc0-breaking-falling-hit-sfx"
    IMP = dict(peak=0.85, target_sr=44100)

    def many(sound, surfaces, slug, paths, tag, max_len=0.6, gain=1.0, min_cm=0, **kw):
        for k, p in enumerate(paths):
            x, sr = load_mono(p)
            x = x[: int(sr * max_len)]
            for s in surfaces:
                add(sound, s, "%s_%s_%02d" % (s.lower(), tag, k + 1), x, sr, slug, gain=gain, min_cm=min_cm, **{**IMP, **kw})

    wood = "35-wooden-crackshitsdestructions"

    exp = "25-cc0-bang-firework-sfx"
    many("Explosion", ["*"], "100-cc0-sfx", src("100-cc0-sfx", "explosion.ogg"), "cc0", 1.5, gain=1.0, shape=True, peak=0.95)
    many("Explosion", ["*"], exp, src(exp, "cannon_0[1-3].ogg"), "cannon", 2.0, peak=0.95)
    many("Explosion", ["*"], "muffled-distant-explosion", src("muffled-distant-explosion", "*.wav"), "far", 5.0, peak=0.95, min_cm=15000)
    many("DebrisCrash", ["*"], bfh, src(bfh, "bfh1_rock_breaking_0*.ogg"), "rock", 1.5)
    many("DebrisCrash", ["*"], bfh, src(bfh, "bfh1_wood_breaking_0*.ogg"), "wood", 1.5)
    many("DebrisCrash", ["*"], bfh, src(bfh, "bfh1_breaking_0*.ogg"), "gen", 1.5)
    many("DebrisCrash", ["*"], "5-break-crunch-impacts", src("5-break-crunch-impacts", "impactcrunch0*.flac"), "crunch", 1.2)

    # --------------------------------------------------------------------- gear, UI, radio, breath
    many("Reload", ["*"], "gun-reload-sounds", src("gun-reload-sounds", "assaultriflereload1_0.wav"), "rifle", 2.0, peak=0.8)
    many("Reload", ["*"], "gun-reload-sounds", src("gun-reload-sounds", "gunreload1.wav"), "mag", 2.0, peak=0.8)
    ui = "51-ui-sound-effects-buttons-switches-and-clicks"
    many("UIClick", ["*"], ui, src(ui, "click3.wav") + src(ui, "switch16.wav") + src(ui, "switch2.wav"), "ui", 0.4, peak=0.6)
    x, sr = load_mono(src("radio-noise-1", "*.wav")[0])
    for k, start in enumerate((2.0, 7.5, 13.0, 21.0)):   # 0.28 s bursts of real radio static with a quick attack and release
        seg = x[int(start * sr):int((start + 0.28) * sr)].copy()
        env = np.minimum(1.0, np.minimum(np.arange(len(seg)) / (0.01 * sr), (len(seg) - np.arange(len(seg))) / (0.06 * sr)))
        add("RadioSquelch", "*", "squelch_%d" % (k + 1), (seg * env).astype(np.float32), sr, "radio-noise-1", peak=0.7, shape=False, target_sr=16000)

    # --------------------------------------------------------------------- ambience loops (looped seamlessly)
    LOOP = "Ambience"
    for name, slug, pat, sr_out, rms in (
        ("wind_a", "wind1", "wind1.wav", 22050, 0.05), ("wind_b", "wind1", "wind4.wav", 22050, 0.05),
        ("rain_light", "rain-loopable", "Rain OGG/4.ogg", 32000, 0.05), ("rain_heavy", "rain-loopable", "Rain OGG/2.ogg", 32000, 0.05),
        ("birds", "ambient-bird-sounds", "birds-isaiah658_0.ogg", 32000, 0.04), ("crickets", "crickets-ambient-noise-loopable", "crickets_1.mp3", 32000, 0.04),
    ):
        p = src(slug, pat)
        if not p:
            continue
        x, sr = load_mono(p[0])
        x = x[: int(sr * 40)]
        x = make_loop(resample(x, sr, sr_out), sr_out, 1.5)
        x = (x * (rms / max(1e-6, float(np.sqrt((x ** 2).mean()))))).astype(np.float32)
        d = os.path.join(OUT, LOOP)
        os.makedirs(d, exist_ok=True)
        sf.write(os.path.join(d, name + ".wav"), x, sr_out, subtype="PCM_16")
        CLIPS.append({"sound": LOOP, "surface": "*", "file": "%s/%s.wav" % (LOOP, name), "gain": 1.0, "seconds": round(len(x) / sr_out, 2), "loop": True, "source": slug})
        CREDITS[slug] = slug

    # thunder one-shot cut from "Rain + Long Thunder" (the loudest transient region)
    x, sr = load_mono(src("rain-long-thunder", "*.ogg")[0])
    k = int(np.argmax(np.abs(x)))
    s = max(0, k - int(sr * 0.5))
    add("Thunder", "*", "thunder_1", x[s:s + int(sr * 9)], sr, "rain-long-thunder", peak=0.9, target_sr=32000)

    # engine layer: six short low-rpm to high-rpm loops (played pitch-shifted and cross-faded by RPM)
    for k, p in enumerate(src("racing-car-engine-sound-loops", "loop_*.wav")):
        x, sr = load_mono(p)
        d = os.path.join(OUT, "EngineLoop")
        os.makedirs(d, exist_ok=True)
        sf.write(os.path.join(d, "loop_%d.wav" % k), normalise(x, 0.8), sr, subtype="PCM_16")
        CLIPS.append({"sound": "EngineLoop", "surface": "*", "file": "EngineLoop/loop_%d.wav" % k, "gain": 1.0, "seconds": round(len(x) / sr, 3), "loop": True, "source": "racing-car-engine-sound-loops"})
        CREDITS["racing-car-engine-sound-loops"] = "racing-car-engine-sound-loops"

    with open(os.path.join(OUT, "manifest.json"), "w", encoding="utf8") as f:
        json.dump({"clips": CLIPS}, f, indent=1)

    with open(os.path.join(ROOT, "Docs", "AUDIO_CREDITS.md"), "w", encoding="utf8") as f:
        f.write("# Audio credits\n\nEvery recording in `Content/Audio` comes from an OpenGameArt.org page published under **CC0 1.0** "
                "(public-domain dedication; no attribution is required, listed here anyway). `Tools/Assets/oga.py` refuses pages that are not CC0, "
                "`Tools/Assets/build_audio.py` turns the downloads into `Content/Audio`.\n\n| Source page | Used for |\n|---|---|\n")
        for slug in sorted(CREDITS):
            used = sorted({"%s%s" % (c["sound"], "" if c["surface"] == "*" else " (%s)" % c["surface"]) for c in CLIPS if slug == c.get("source") or slug in c.get("also", [])})
            f.write("| https://opengameart.org/content/%s | %s |\n" % (slug, ", ".join(used)))
    print("clips:", len(CLIPS), "pages:", len(CREDITS))
    by = {}
    for c in CLIPS:
        by.setdefault(c["sound"], []).append(c)
    for s, v in by.items():
        print("  %-14s %3d clips, %.1f s total" % (s, len(v), sum(c["seconds"] for c in v)))


if __name__ == "__main__":
    main()


