"""Build a unique gunshot clip set per CONTACT weapon slug from the existing CC0 bank.

Reads Content/Audio RifleShot/PistolShot masters, writes tagged variants under
Content/Audio/WeaponShot/, and merges them into manifest.json with a "tag" field
so ContactAudio can pick the right family per gun.

  python Tools/Assets/build_weapon_sounds.py
"""
from __future__ import annotations

import json
import os
import struct
import wave
from pathlib import Path

import numpy as np
from scipy.signal import butter, sosfilt

ROOT = Path(__file__).resolve().parents[2]
AUDIO = ROOT / "Content" / "Audio"
MANIFEST = AUDIO / "manifest.json"
OUT = AUDIO / "WeaponShot"

# (slug, family ar15|ak47|m1911|ppq, pitch, low_cut_hz, body_gain)
PROFILES = [
    ("assault-rifle", "ar15", 1.00, 40, 1.0),
    ("mwp-short-carbine", "ar15", 1.06, 55, 0.9),
    ("mwp-standard-rifle", "ar15", 0.98, 35, 1.1),
    ("mwp-long-barrel-rifle", "ar15", 0.92, 30, 1.15),
    ("mwp-bullpup-rifle", "ar15", 1.04, 50, 0.95),
    ("mwp-piston-carbine", "ak47", 1.00, 30, 1.2),
    ("mwp-wood-stock-rifle", "ak47", 0.94, 28, 1.25),
    ("mwp-folding-stock-rifle", "ak47", 1.02, 40, 1.05),
    ("mwp-battle-rifle", "ak47", 0.88, 25, 1.35),
    ("mwp-bullpup-battle-rifle", "ak47", 0.90, 28, 1.3),
    ("mwp-suppressed-rifle", "ar15", 1.12, 80, 0.55),
    ("mwp-marksman-rifle", "ar15", 0.86, 25, 1.2),
    ("mwp-tanker-carbine", "ak47", 1.05, 45, 1.0),
    ("mwp-carry-handle-rifle", "ar15", 0.97, 38, 1.05),
    ("mwp-heavy-tri-rail", "ar15", 0.95, 32, 1.2),
    ("mwp-semi-auto-marksman", "ar15", 0.84, 22, 1.25),
    ("mwp-battle-marksman", "ak47", 0.82, 22, 1.35),
    ("mwp-bullpup-marksman", "ar15", 0.87, 30, 1.15),
    ("mwp-wood-bolt-sniper", "ak47", 0.78, 20, 1.4),
    ("mwp-chassis-bolt-sniper", "ar15", 0.76, 18, 1.45),
    ("mwp-folding-chassis-sniper", "ar15", 0.80, 22, 1.35),
    ("mwp-heavy-barrel-sniper", "ak47", 0.72, 18, 1.5),
    ("mwp-suppressed-bolt-sniper", "ar15", 0.90, 70, 0.5),
    ("mwp-anti-materiel", "ak47", 0.65, 15, 1.7),
    ("mwp-lever-action", "ak47", 0.91, 30, 1.2),
    ("service-pistol", "m1911", 1.00, 50, 1.0),
    ("mwp-compact-pistol", "ppq", 1.08, 60, 0.85),
    ("mwp-service-pistol", "m1911", 0.98, 45, 1.05),
    ("mwp-long-slide-pistol", "m1911", 0.92, 40, 1.15),
    ("mwp-subcompact-pistol", "ppq", 1.12, 70, 0.8),
    ("mwp-machine-pistol", "ppq", 1.04, 55, 0.95),
    ("mwp-target-pistol", "m1911", 0.95, 42, 1.1),
    ("mwp-service-revolver", "m1911", 0.88, 35, 1.25),
    ("mwp-magnum-revolver", "m1911", 0.78, 25, 1.5),
    ("mwp-snub-revolver", "ppq", 1.05, 55, 1.15),
    ("mwp-single-action-revolver", "m1911", 0.85, 30, 1.3),
    ("mwp-break-top-revolver", "m1911", 0.90, 35, 1.2),
    ("mwp-flare-pistol", "ppq", 0.70, 80, 0.7),
]


def _read_wav(path: Path):
    with wave.open(str(path), "rb") as w:
        assert w.getsampwidth() == 2
        nch = w.getnchannels()
        sr = w.getframerate()
        raw = w.readframes(w.getnframes())
    x = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
    if nch > 1:
        x = x.reshape(-1, nch).mean(axis=1)
    return x, sr


def _write_wav(path: Path, x: np.ndarray, sr: int):
    path.parent.mkdir(parents=True, exist_ok=True)
    y = np.clip(x, -1, 1)
    pcm = (y * 32767.0).astype(np.int16)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(pcm.tobytes())


def _hp(x, sr, hz):
    return sosfilt(butter(2, max(hz, 10) / (sr / 2), btype="high", output="sos"), x).astype(np.float32)


def _lp(x, sr, hz):
    return sosfilt(butter(2, min(hz, sr * 0.45) / (sr / 2), btype="low", output="sos"), x).astype(np.float32)


def _pitch(x, ratio):
    if abs(ratio - 1.0) < 1e-3:
        return x.astype(np.float32)
    n = max(2, int(len(x) / ratio))
    t = np.linspace(0, len(x) - 1, n)
    return np.interp(t, np.arange(len(x)), x).astype(np.float32)


def _norm(x, peak=0.95):
    m = float(np.max(np.abs(x))) + 1e-9
    return (x * (peak / m)).astype(np.float32)


def masters(family: str):
    folder = "RifleShot" if family in ("ar15", "ak47") else "PistolShot"
    paths = sorted((AUDIO / folder).glob(f"{family}_near_*.wav"))
    if not paths:
        paths = sorted((AUDIO / folder).glob(f"{family}_*.wav"))
    return paths[:6]


def main():
    man = json.loads(MANIFEST.read_text(encoding="utf-8"))
    # drop previous WeaponShot entries
    man["clips"] = [c for c in man.get("clips", []) if not str(c.get("file", "")).startswith("WeaponShot/")]
    OUT.mkdir(parents=True, exist_ok=True)
    made = 0
    for slug, family, pitch, lowcut, body in PROFILES:
        srcs = masters(family)
        if not srcs:
            print("no masters for", family, slug)
            continue
        sound = "RifleShot" if family in ("ar15", "ak47") else "PistolShot"
        for i, src in enumerate(srcs[:3]):
            x, sr = _read_wav(src)
            x = _pitch(x, pitch)
            x = _hp(x, sr, lowcut)
            x = x + _lp(x, sr, 160.0) * (body - 1.0) * 0.5
            x = _norm(x, 0.92)
            name = f"{slug}_{i + 1}.wav"
            rel = f"WeaponShot/{name}"
            _write_wav(OUT / name, x, sr)
            man["clips"].append(
                {
                    "sound": sound,
                    "surface": "*",
                    "file": rel,
                    "gain": 1.0,
                    "seconds": round(len(x) / sr, 3),
                    "source": "derived-from-free-firearm-sound-library",
                    "tag": slug,
                    "minDistCm": 0,
                    "maxDistCm": 4000,
                }
            )
            made += 1
    MANIFEST.write_text(json.dumps(man, indent=1), encoding="utf-8")
    print(f"wrote {made} weapon clips; manifest clips={len(man['clips'])}")


if __name__ == "__main__":
    main()
