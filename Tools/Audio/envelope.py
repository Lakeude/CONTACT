"""Prints a coarse loudness envelope (dBFS per 100 ms) and the dominant band for a file, to see where events are."""
import sys, numpy as np, soundfile as sf
from scipy.signal import butter, sosfilt

x, sr = sf.read(sys.argv[1], dtype="float32", always_2d=True)
x = x.mean(axis=1)
step = int(sr * float(sys.argv[2]) if len(sys.argv) > 2 else sr * 0.1)
bands = [(60, 300), (300, 1200), (1200, 4000), (4000, 12000)]
filt = [sosfilt(butter(4, [lo / (sr / 2), min(hi, sr / 2 - 1) / (sr / 2)], btype="band", output="sos"), x) for lo, hi in bands]
print("sr", sr, "dur %.2f" % (len(x) / sr), "peak %.3f" % np.abs(x).max())
for i in range(0, len(x) - step, step):
    seg = x[i:i + step]
    rms = np.sqrt(np.mean(seg ** 2)) + 1e-9
    b = [np.sqrt(np.mean(f[i:i + step] ** 2)) + 1e-9 for f in filt]
    print("%5.2f  %6.1f dB  %s  low %.4f mid %.4f hi %.4f air %.4f" % (i / sr, 20 * np.log10(rms), "#" * max(0, int((20 * np.log10(rms) + 70) / 1.5)), *b))
