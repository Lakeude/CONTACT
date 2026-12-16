"""Gunshots, bullet impacts and the out-of-breath clips for the audio bank (called from build_audio.py).

Everything here starts from the CC0 recordings in ExternalAssets/audio/raw:
  * every real shot found in the firearm library (AR-15, AK-47 for rifles; 1911, Walther PPQ for pistols) is cut out on its
    own, given low-end body and a soft limiter (the library is quiet and thin next to the other clips), and pitched a few ways;
  * bullet impacts are made per surface from recorded hits / debris, with a short bullet "snap" on the front and, on hard
    surfaces, a ricochet whine (the whine is synthesised; every other layer is a recording);
  * the breathing clip holds three breaths separated by silence and a low rumble: they are cut apart, high-passed and
    normalised one by one.
"""
import glob
import os

import numpy as np
from scipy.signal import butter, sosfilt


def _hp(x, sr, hz, order=4):
    return sosfilt(butter(order, hz / (sr / 2), btype="high", output="sos"), x).astype(np.float32)


def _lp(x, sr, hz, order=2):
    return sosfilt(butter(order, min(hz, sr * 0.45) / (sr / 2), btype="low", output="sos"), x).astype(np.float32)


def _fade(x, sr, in_ms=3.0, out_ms=30.0):
    x = x.copy()
    a, b = int(sr * in_ms / 1000), int(sr * out_ms / 1000)
    if a > 1:
        x[:a] *= np.linspace(0, 1, a, dtype=np.float32)
    if b > 1:
        x[-b:] *= np.linspace(1, 0, b, dtype=np.float32) ** 2
    return x


def _norm(x, peak=1.0):
    m = float(np.abs(x).max())
    return x if m < 1e-9 else (x * (peak / m)).astype(np.float32)


def _mix(base, layer, gain, at=0):
    out = base.copy()
    n = min(len(layer), len(out) - at)
    if n > 0:
        out[at:at + n] += layer[:n] * gain
    return out


# ------------------------------------------------------------------------------------------------ gunshots
def shot_slices(B, x, sr, rel_db=-24.0, min_gap=0.3, min_peak=0.5, pre=0.006, max_len=3.0):
    """Each real shot in a take: an onset whose peak is at least min_peak of the loudest one (rattles and room echoes are far lower)."""
    win = max(1, int(sr * 0.003))
    env = np.convolve(np.abs(x), np.ones(win) / win, mode="same")
    ref = float(env.max())
    onsets, last = [], -10 ** 9
    for i in np.where(env > ref * 10 ** (rel_db / 20))[0]:
        if i - last > sr * min_gap:
            onsets.append(i)
        last = i
    keep = [o for o in onsets if env[o:o + int(sr * 0.05)].max() >= ref * min_peak]
    out = []
    for k, o in enumerate(keep):
        s = max(0, o - int(sr * pre))
        e = min(len(x), o + int(sr * max_len))
        if k + 1 < len(keep):
            e = min(e, keep[k + 1] - int(sr * pre))
        out.append(x[s:e])
    return out


def punch(x, sr, body_gain=1.7, drive=3.4):
    """Low-end body (a gunshot's chest-thump is mostly under 200 Hz, which these close recordings barely hold) and a soft limiter
    that lifts the decay against the peak, so the shot is as loud as it is long rather than one thin click."""
    x = _norm(x, 1.0)
    y = x + _lp(x, sr, 180.0, 2) * body_gain
    y = _hp(y, sr, 25.0, 2)                       # no DC / sub rumble
    y = np.tanh(drive * _norm(y, 1.0)) / np.tanh(drive)
    return y.astype(np.float32)


def build_guns(B):
    fa = "the-free-firearm-sound-library"
    sheet = B.sheet_for(fa)
    ratios = (0.94, 1.0, 1.06)
    counts = {}

    def gun(sound, gun_dir, near, tag, gain):
        for p in B.src(fa, "*.wav"):
            if os.path.basename(os.path.dirname(p)) != gun_dir:
                continue
            d = sheet.get(os.path.basename(p), "")
            if ("burst" in d) or ("near distance" in d) != near:
                continue
            x, sr = B.load_mono(p)
            for k, shot in enumerate(shot_slices(B, x, sr)):
                shot = B.trim(B.resample(shot, sr, 44100), 44100, floor_db=-50.0, pre_ms=6.0, tail_db=-52.0 if not near else -50.0)
                shot = _fade(shot, 44100, 0.3, 150.0)
                shot = punch(shot, 44100)
                for j, v in enumerate(B.pitch_variants(shot, 44100, ratios)):
                    name = "%s_%s_%s_s%d_%d" % (tag, "near" if near else "mid", os.path.splitext(os.path.basename(p))[0], k + 1, j + 1)
                    B.add(sound, "*", name, v, 44100, fa, gain=gain, peak=0.97, min_cm=0 if near else 6000, target_sr=44100, shape=False)
                    counts[sound] = counts.get(sound, 0) + 1

    gun("RifleShot", "AR-15", True, "ar15", 1.0)
    gun("RifleShot", "AR-15", False, "ar15", 1.0)
    gun("RifleShot", "AK-47", True, "ak47", 1.0)
    gun("RifleShot", "AK-47", False, "ak47", 1.0)
    gun("PistolShot", "1911", True, "m1911", 1.0)
    gun("PistolShot", "1911", False, "m1911", 1.0)
    gun("PistolShot", "Walther PPQ", True, "ppq", 1.0)
    gun("PistolShot", "Walther PPQ", False, "ppq", 1.0)
    print("  gunshots:", counts)


# ------------------------------------------------------------------------------------------------ impacts
def _snap(sr, rng, ms=5.0):
    """The bullet's own crack on the front of an impact: a few ms of high-passed noise."""
    n = int(sr * ms / 1000)
    return (_hp(rng.standard_normal(n).astype(np.float32), sr, 2500.0, 2) * np.exp(-np.arange(n) / (n * 0.3))).astype(np.float32)


def _whine(sr, rng, f0, f1, seconds):
    """Ricochet: a falling tone with a little noise, the sound of a tumbling fragment leaving the surface."""
    n = int(sr * seconds)
    t = np.arange(n) / sr
    f = f0 + (f1 - f0) * (1 - np.exp(-t / (seconds * 0.35))) / (1 - np.exp(-1 / 0.35))
    ph = 2 * np.pi * np.cumsum(f) / sr
    tone = np.sin(ph) + 0.35 * np.sin(2 * ph + 0.7)
    tone += 0.25 * _hp(rng.standard_normal(n).astype(np.float32), sr, 1500.0, 2)
    env = np.minimum(1.0, t / 0.004) * np.exp(-t / (seconds * 0.38))
    return (tone * env).astype(np.float32)


def build_impacts(B):
    sr = 44100
    rng = np.random.default_rng(7)
    bfh = "75-cc0-breaking-falling-hit-sfx"
    wood = "35-wooden-crackshitsdestructions"

    def load(slug, pattern, seconds=0.5):
        out = []
        for p in B.src(slug, pattern):
            x, s0 = B.load_mono(p)
            x = B.resample(x[: int(s0 * seconds)], s0, sr)
            out.append(B.trim(x, sr, floor_db=-42.0, tail_db=-48.0))
        return out

    def impact(surface, slug, base, tag, lp=None, ratio=1.0, debris=None, debris_gain=0.0, snap=0.6, whine=0.0, length=0.35, gain=1.0, body=0.0, also=()):
        x = _norm(base, 1.0)
        if ratio != 1.0:
            x = B.pitch_variants(x, sr, [ratio])[0]
        if lp:
            x = _lp(x, sr, lp, 3)
        x = _norm(x[: int(sr * length)], 1.0)
        if body:
            x = x + _lp(x, sr, 150.0, 2) * body
        if debris is not None and debris_gain:
            d = _hp(_norm(debris[: int(sr * 0.5)], 1.0), sr, 700.0, 2)
            x = np.concatenate([x, np.zeros(max(0, len(d) + int(sr * 0.02) - len(x)), np.float32)])
            x = _mix(x, _fade(d, sr, 4.0, 60.0), debris_gain, int(sr * 0.02))
        if snap:
            x = _mix(x, _snap(sr, rng), snap)
        if whine:
            f0 = float(rng.uniform(2600, 4200))
            x = np.concatenate([x, np.zeros(max(0, int(sr * 0.5) - len(x)), np.float32)])
            x = _mix(x, _whine(sr, rng, f0, f0 * float(rng.uniform(0.35, 0.55)), float(rng.uniform(0.28, 0.45))), whine, int(sr * 0.006))
        x = _fade(x, sr, 0.5, 40.0)
        x = np.tanh(x * (0.12 / max(1e-5, float(np.sqrt((x ** 2).mean()))))).astype(np.float32)   # same loudness for every variant
        B.add("BulletImpact", surface, "%s_%s" % (surface.lower(), tag), x, sr, slug, gain=gain, peak=0.85, shape=True)
        extra = sorted({s for s in also if s and s != slug})
        if extra:
            B.CLIPS[-1]["also"] = extra
        for s in extra:
            B.CREDITS.setdefault(s, s)

    hits = load(bfh, "bfh1_hit_*.ogg", 0.4)
    rock_hit = load(bfh, "bfh1_rock_hit_01.ogg", 0.4)
    metal_hit = load(bfh, "bfh1_metal_hit_0[1-6].ogg", 0.5)
    wood_hit = load(bfh, "bfh1_wood_hit_0*.ogg", 0.4)
    glass_hit = load(bfh, "bfh1_glass_hit_0*.ogg", 0.5)
    crunch = load("5-break-crunch-impacts", "impactcrunch0*.flac", 0.5)
    wood_crack = load(wood, "impactwood0[1-6].mp3.flac", 0.5)
    pebbles = load(bfh, "bfh1_rock_falling_0[1-6].ogg", 0.5)
    leaves = load("different-steps-on-wood-stone-leaves-gravel-and-mud", "leaves0*.ogg", 0.4)
    gravel = load("different-steps-on-wood-stone-leaves-gravel-and-mud", "gravel.ogg", 0.5)
    sand = load("water-splash-and-sand-footsteps", "sand_footsteps_0.mp3", 0.5)
    snow = load("4-dry-snow-steps", "snow_step_dry-0*.flac", 0.5)
    slime = load("40-cc0-water-splash-slime-sfx", "slime_0[1-6].ogg", 0.5)
    splash = load("40-cc0-water-splash-slime-sfx", "splash_0[1-6].ogg", 0.6)
    ks = "different-steps-on-wood-stone-leaves-gravel-and-mud"

    def pick(lst, k):
        return lst[k % len(lst)] if lst else np.zeros(int(sr * 0.1), np.float32)

    # hard surfaces: a sharp strike; every other variant also carries a ricochet whine
    for surface in ("Stone", "Concrete", "Asphalt"):
        for k in range(7):
            base = pick(rock_hit + hits[4:7], k)
            impact(surface, bfh, base, "hit%02d" % (k + 1), ratio=(0.85, 1.0, 1.15)[k % 3], debris=pick(pebbles, k), debris_gain=0.35, snap=0.7, also=(bfh,),
                   whine=0.22 if k % 2 else 0.0, length=0.3, body=0.5 if surface != "Stone" else 0.3)
    for k in range(7):
        impact("Metal", bfh, pick(metal_hit, k), "ping%02d" % (k + 1), ratio=(0.9, 1.0, 1.1)[k % 3], snap=0.9, whine=0.3 if k % 2 == 0 else 0.0, length=0.45)
    for k in range(6):
        impact("Wood", wood if k % 2 else bfh, pick(wood_hit + [w[: int(sr * 0.16)] for w in wood_crack], k), "thock%02d" % (k + 1), ratio=(0.9, 1.0, 1.12)[k % 3],
               debris=pick(crunch, k), debris_gain=0.18, snap=0.4, length=0.22, body=0.4, also=(bfh, wood, "5-break-crunch-impacts"))
    for k in range(6):
        impact("Glass", bfh, pick(glass_hit, k), "pane%02d" % (k + 1), ratio=(0.95, 1.0, 1.08)[k % 3], snap=0.5, length=0.5)

    # soft ground: a dull thump (the round buried in it) and a puff of what it threw up
    soft = {
        "Soil":   dict(slug=bfh, lp=650, ratio=0.7, debris=lambda k: pick(gravel, k), dg=0.30, snap=0.35, body=1.0),
        "Grass":  dict(slug=ks, lp=480, ratio=0.65, debris=lambda k: pick(leaves, k), dg=0.55, snap=0.25, body=1.1),
        "Gravel": dict(slug=ks, lp=1400, ratio=0.9, debris=lambda k: pick(gravel, k), dg=0.8, snap=0.5, body=0.6),
        "Sand":   dict(slug="water-splash-and-sand-footsteps", lp=520, ratio=0.65, debris=lambda k: pick(sand, k), dg=0.6, snap=0.2, body=1.0),
        "Snow":   dict(slug="4-dry-snow-steps", lp=420, ratio=0.6, debris=lambda k: pick(snow, k), dg=0.55, snap=0.15, body=0.8),
    }
    for surface, c in soft.items():
        for k in range(6):
            impact(surface, c["slug"], pick(hits[:4] + rock_hit, k), "thump%02d" % (k + 1), lp=c["lp"], ratio=c["ratio"] * (0.92, 1.0, 1.1)[k % 3],
                   debris=c["debris"](k), debris_gain=c["dg"], snap=c["snap"], length=0.3, body=c["body"], also=(bfh, c["slug"]))
    for k in range(6):
        impact("Mud", "40-cc0-water-splash-slime-sfx", pick(slime, k), "splat%02d" % (k + 1), lp=1600, ratio=(0.85, 1.0, 1.15)[k % 3], snap=0.15,
               length=0.4, body=0.6)
    for k in range(6):
        impact("ShallowWater", "40-cc0-water-splash-slime-sfx", pick(splash, k), "plunk%02d" % (k + 1), ratio=(0.9, 1.0, 1.1)[k % 3], snap=0.0, length=0.5)


# ------------------------------------------------------------------------------------------------ breathing
def build_breath(B):
    slug = "breathing-tired"
    x, sr = B.load_mono(B.src(slug, "*.wav")[0])
    x = _hp(x, sr, 300.0, 6)                           # the take has a constant low rumble ~40 dB under the breaths
    windows = ((0.08, 0.78), (1.22, 1.95), (2.36, 3.10))
    n = 0
    for a, b in windows:
        seg = _fade(x[int(a * sr):int(b * sr)], sr, 25.0, 120.0)
        seg = _norm(seg, 0.9)
        for ratio in (0.9, 1.0, 1.12):
            v = B.pitch_variants(seg, sr, [ratio])[0]
            n += 1
            B.add("Breath", "*", "breath_%02d" % n, v, sr, slug, peak=0.9, target_sr=32000, shape=False)
    print("  breaths:", n)
