"""Energy per octave band (dB, relative to the loudest band) for bank clips: python band_probe.py Breath/breath_01.wav ..."""
import os, sys, numpy as np, soundfile as sf
BANK = os.path.join(os.path.dirname(__file__), "..", "..", "Content", "Audio")
edges = [20, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 16000]
for rel in sys.argv[1:]:
    x, sr = sf.read(os.path.join(BANK, rel), dtype="float32")
    X = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / sr)
    e = [X[(f >= a) & (f < b)].sum() for a, b in zip(edges[:-1], edges[1:])]
    m = max(e)
    print("%-30s" % rel, " ".join("%d-%d:%5.1f" % (a, b, 10 * np.log10(v / m + 1e-12)) for (a, b), v in zip(zip(edges[:-1], edges[1:]), e)))
