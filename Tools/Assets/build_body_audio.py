"""Build BodyHit / BodyHurt bank clips from CC0 downloads and merge into Content/Audio/manifest.json.

Sources (all CC0):
  - Freesound JustInvoke Bullet Blood 1-4 (flesh bullet impact)
  - Freesound Breviceps Short cough/choke (neck)
  - OGA 40 wet towel hits (body impacts)
  - OGA 15 vocal male strain/hurt (pain)
  - OGA grunts of male death and pain
  - OGA Impact (extra punch/impact layer)

Does NOT wipe the rest of the audio bank — only replaces BodyHit/BodyHurt entries and their wav files.
"""
import glob
import json
import math
import os
from math import gcd

import numpy as np
import soundfile as sf
from scipy.signal import resample_poly

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
RAW = os.path.join(ROOT, "ExternalAssets", "audio", "raw")
OUT = os.path.join(ROOT, "Content", "Audio")
MANIFEST = os.path.join(OUT, "manifest.json")
CREDITS = os.path.join(ROOT, "Docs", "AUDIO_CREDITS.md")

REGIONS = ["Head", "Neck", "Torso", "ArmL", "ArmR", "LegL", "LegR"]
CLIPS = []


def load_mono(path):
    x, sr = sf.read(path, dtype="float32", always_2d=True)
    return x.mean(axis=1).astype(np.float32), sr


def resample(x, sr, target):
    if sr == target:
        return x
    g = gcd(int(sr), int(target))
    return resample_poly(x, target // g, sr // g).astype(np.float32)


def normalise(x, peak=0.9):
    m = float(np.abs(x).max())
    return x if m < 1e-6 else (x * (peak / m)).astype(np.float32)


def trim(x, sr, floor_db=-46.0, pre_ms=3.0, tail_db=-52.0):
    a = np.abs(x)
    if a.max() <= 1e-6:
        return x
    peak = a.max()
    lead = int(np.argmax(a > peak * 10 ** (floor_db / 20)))
    lead = max(0, lead - int(sr * pre_ms / 1000))
    env = np.convolve(a, np.ones(max(1, int(sr * 0.008))) / max(1, int(sr * 0.008)), mode="same")
    idx = np.where(env > peak * 10 ** (tail_db / 20))[0]
    end = int(idx[-1] + 1) if len(idx) else len(x)
    return x[lead:end]


def fade_out(x, sr, ms=20):
    n = min(len(x), int(sr * ms / 1000))
    if n > 1:
        x = x.copy()
        x[-n:] *= np.linspace(1, 0, n, dtype=np.float32) ** 2
    return x


def pitch(x, sr, ratio):
    num = int(round(ratio * 1000))
    g = gcd(num, 1000)
    return resample_poly(x, 1000 // g, num // g).astype(np.float32)


def slices(x, sr, min_gap=0.18, thr_db=-26, max_len=1.2, pre=0.01):
    win = max(1, int(sr * 0.004))
    env = np.convolve(np.abs(x), np.ones(win) / win, mode="same")
    ref = env.max()
    above = env > ref * 10 ** (thr_db / 20)
    onsets, last = [], -10**9
    for i in np.where(above)[0]:
        if i - last > sr * min_gap:
            onsets.append(i)
        last = i
    out = []
    for k, o in enumerate(onsets):
        s = max(0, o - int(sr * pre))
        e = min(len(x), o + int(sr * max_len)) if k + 1 == len(onsets) else min(onsets[k + 1] - int(sr * pre), o + int(sr * max_len))
        if e - s > sr * 0.05:
            out.append(x[s:e])
    return out


def src(slug, pattern):
    return sorted(glob.glob(os.path.join(RAW, slug, "**", pattern), recursive=True))


def add(sound, name, x, sr, source, tag="", gain=1.0, peak=0.88, target_sr=44100, max_s=None):
    x = trim(x, sr)
    if max_s:
        x = x[: int(sr * max_s)]
    x = fade_out(x, sr)
    x = normalise(x, peak)
    x = resample(x, sr, target_sr)
    sr = target_sr
    d = os.path.join(OUT, sound)
    os.makedirs(d, exist_ok=True)
    fname = "%s.wav" % name
    sf.write(os.path.join(d, fname), x, sr, subtype="PCM_16")
    row = {
        "sound": sound,
        "surface": "*",
        "file": "%s/%s" % (sound, fname),
        "gain": gain,
        "seconds": round(len(x) / sr, 3),
        "source": source,
    }
    if tag:
        row["tag"] = tag
    CLIPS.append(row)


def main():
    # wipe previous BodyHit / BodyHurt wavs only
    for sound in ("BodyHit", "BodyHurt"):
        d = os.path.join(OUT, sound)
        if os.path.isdir(d):
            for f in glob.glob(os.path.join(d, "*.wav")):
                os.remove(f)
        os.makedirs(d, exist_ok=True)

    # ---- BodyHit: real bullet-flesh + wet body impacts ----
    bullet = src("freesound-cc0", "bullet_blood_*.mp3")
    n = 0
    for p in bullet:
        x, sr = load_mono(p)
        for r in (0.88, 0.94, 1.0, 1.06, 1.12, 1.18):
            n += 1
            tag = REGIONS[(n - 1) % len(REGIONS)]
            add("BodyHit", "bullet_%s_%02d" % (tag.lower(), n), pitch(x, sr, r), sr, "freesound-justinvoke-bullet-blood", tag=tag, peak=0.95, max_s=0.35, gain=1.15)

    towel = src("40-wet-towel-clubpoundhitattack-sounds", "wet_towel_on_body-*.flac")
    for i, p in enumerate(towel[:32]):
        x, sr = load_mono(p)
        for k, r in enumerate((0.92, 1.0, 1.08)):
            n += 1
            tag = REGIONS[(i + k) % len(REGIONS)]
            add("BodyHit", "wet_%s_%02d" % (tag.lower(), n), pitch(x, sr, r), sr, "40-wet-towel-clubpoundhitattack-sounds", tag=tag, peak=0.9, max_s=0.45, gain=1.05)

    impacts = src("impact", "*.flac") + src("impact", "*.ogg") + src("impact", "*.wav")
    for i, p in enumerate(impacts[:12]):
        x, sr = load_mono(p)
        for part in slices(x, sr, max_len=0.35)[:3] or [x[: int(sr * 0.35)]]:
            n += 1
            tag = REGIONS[n % len(REGIONS)]
            add("BodyHit", "impact_%s_%02d" % (tag.lower(), n), part, sr, "impact", tag=tag, peak=0.85, max_s=0.4, gain=0.95)

    # Untagged pool (PreferTag falls back here)
    for p in bullet:
        x, sr = load_mono(p)
        for r in (0.9, 1.0, 1.1):
            add("BodyHit", "bullet_any_%02d" % (len(CLIPS) + 1), pitch(x, sr, r), sr, "freesound-justinvoke-bullet-blood", peak=0.95, max_s=0.35, gain=1.15)

    # ---- BodyHurt: pain vocals + wet gargle (neck always / head chance use PreferTag Gargle) ----
    screams = src("15-vocal-male-strainhurtpainjump-sounds", "slightscream-*.flac")
    for i, p in enumerate(screams):
        x, sr = load_mono(p)
        for k, r in enumerate((0.9, 1.0, 1.1)):
            tag = REGIONS[(i + k) % len(REGIONS)]
            if tag == "Neck":
                continue  # neck / gargle uses wet clips below
            add("BodyHurt", "pain_%s_%02d" % (tag.lower(), i * 3 + k + 1), pitch(x, sr, r), sr, "15-vocal-male-strainhurtpainjump-sounds", tag=tag, peak=0.8, max_s=0.9, gain=1.0)

    grunts = src("grunts-male-death-and-pain", "*.wav")
    for p in grunts:
        x, sr = load_mono(p)
        parts = slices(x, sr, min_gap=0.35, max_len=1.0, thr_db=-30)
        for i, part in enumerate(parts[:24]):
            tag = REGIONS[i % len(REGIONS)]
            if tag == "Neck":
                add("BodyHurt", "gargle_wet_%02d" % (i + 1), part[: int(sr * 0.85)], sr, "grunts-male-death-and-pain", tag="Gargle", peak=0.8, max_s=0.95, gain=1.1)
            else:
                add("BodyHurt", "grunt_%s_%02d" % (tag.lower(), i + 1), part, sr, "grunts-male-death-and-pain", tag=tag, peak=0.8, max_s=1.0, gain=1.0)

    choke = src("freesound-cc0", "choke_*.mp3")
    for p in choke:
        x, sr = load_mono(p)
        for i, r in enumerate((0.85, 0.9, 0.95, 1.0, 1.05, 1.1, 1.15, 1.22, 0.88, 1.18, 0.92, 1.08, 0.97, 1.03, 1.12, 0.86, 1.2, 0.94, 1.06, 1.14, 0.91, 1.01, 1.16, 0.89)):
            add("BodyHurt", "gargle_%02d" % (i + 1), pitch(x, sr, r), sr, "freesound-breviceps-choke", tag="Gargle", peak=0.9, max_s=1.0, gain=1.2)

    # Untagged hurt fallbacks
    for i, p in enumerate(screams[:10]):
        x, sr = load_mono(p)
        add("BodyHurt", "pain_any_%02d" % (i + 1), x, sr, "15-vocal-male-strainhurtpainjump-sounds", peak=0.8, max_s=0.85, gain=1.0)

    # merge manifest
    existing = {"clips": []}
    if os.path.isfile(MANIFEST):
        with open(MANIFEST, encoding="utf8") as f:
            existing = json.load(f)
    kept = [c for c in existing.get("clips", []) if c.get("sound") not in ("BodyHit", "BodyHurt")]
    merged = kept + CLIPS
    with open(MANIFEST, "w", encoding="utf8") as f:
        json.dump({"clips": merged}, f, indent=1)

    # append credits note (don't rewrite the whole credits table from build_audio)
    note = (
        "\n## Body hit / hurt (added by `Tools/Assets/build_body_audio.py`)\n\n"
        "| Source | Used for |\n|---|---|\n"
        "| https://freesound.org/people/JustInvoke/sounds/138478/ (CC0 Bullet Blood 1–4) | BodyHit |\n"
        "| https://freesound.org/people/Breviceps/sounds/444723/ (CC0 Short cough / choke → gargle) | BodyHurt (Gargle) |\n"
        "| https://opengameart.org/content/40-wet-towel-clubpoundhitattack-sounds | BodyHit |\n"
        "| https://opengameart.org/content/15-vocal-male-strainhurtpainjump-sounds | BodyHurt |\n"
        "| https://opengameart.org/content/grunts-male-death-and-pain | BodyHurt |\n"
        "| https://opengameart.org/content/impact | BodyHit |\n"
    )
    if os.path.isfile(CREDITS):
        text = open(CREDITS, encoding="utf8").read()
        if "Body hit / hurt" not in text:
            open(CREDITS, "a", encoding="utf8").write(note)
    print("BodyHit/BodyHurt clips:", len(CLIPS))
    by = {}
    for c in CLIPS:
        by.setdefault((c["sound"], c.get("tag", "")), 0)
        by[(c["sound"], c.get("tag", ""))] += 1
    for k in sorted(by):
        print(" ", k, by[k])


if __name__ == "__main__":
    main()
