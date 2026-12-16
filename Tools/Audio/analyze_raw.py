"""Measures raw recordings: channel correlation (does a mono mix cancel?), onsets, band energies, crest factor."""
import sys, glob, os
import numpy as np, soundfile as sf
from scipy.signal import butter, sosfilt

RAW = os.path.join(os.path.dirname(__file__), "..", "..", "ExternalAssets", "audio", "raw")


def band(x, sr, lo, hi):
    sos = butter(4, [lo / (sr / 2), min(hi, sr / 2 - 1) / (sr / 2)], btype="band", output="sos")
    return float(np.sqrt(np.mean(sosfilt(sos, x) ** 2)) + 1e-12)


def onsets(x, sr, thr_db=-24, gap=0.08):
    win = int(sr * 0.003)
    env = np.convolve(np.abs(x), np.ones(win) / win, mode="same")
    ok = np.where(env > env.max() * 10 ** (thr_db / 20))[0]
    out, last = [], -10 ** 9
    for i in ok:
        if i - last > sr * gap:
            out.append(i / sr)
        last = i
    return out


for pat in sys.argv[1:]:
    for p in sorted(glob.glob(os.path.join(RAW, pat), recursive=True)):
        try:
            x, sr = sf.read(p, dtype="float32", always_2d=True)
        except Exception as e:
            print("skip", p, e); continue
        mono = x.mean(axis=1)
        l, r = x[:, 0], x[:, -1]
        corr = float(np.corrcoef(l, r)[0, 1]) if x.shape[1] > 1 and l.std() > 0 and r.std() > 0 else 1.0
        rl, rr, rm = np.sqrt(np.mean(l ** 2)), np.sqrt(np.mean(r ** 2)), np.sqrt(np.mean(mono ** 2))
        cancel = rm / max((rl + rr) / 2, 1e-9)
        pk = np.abs(x).max()
        o = onsets(mono, sr)
        print("%-70s %5.1fs sr %d ch %d peak %.2f corrLR %.2f monoKeep %.2f onsets %d first %s | <200Hz %.4f 200-2k %.4f 2k-8k %.4f" % (
            os.path.relpath(p, RAW)[:70], len(x) / sr, sr, x.shape[1], pk, corr, cancel, len(o), ["%.2f" % t for t in o[:6]],
            band(mono, sr, 40, 200), band(mono, sr, 200, 2000), band(mono, sr, 2000, 8000)))
