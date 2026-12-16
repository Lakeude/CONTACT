"""Waveform + spectrogram image of a WAV window. Usage: python PlotWav.py in.wav out.png [startSec] [endSec]"""
import sys, wave
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

w = wave.open(sys.argv[1], "rb")
ch, rate, n = w.getnchannels(), w.getframerate(), w.getnframes()
x = np.frombuffer(w.readframes(n), dtype=np.int16).astype(np.float32) / 32768.0
x = x.reshape(-1, ch).mean(axis=1)
t0 = float(sys.argv[3]) if len(sys.argv) > 3 else 0.0
t1 = float(sys.argv[4]) if len(sys.argv) > 4 else n / rate
x = x[int(t0 * rate):int(t1 * rate)]
fig, ax = plt.subplots(2, 1, figsize=(12, 7), sharex=True)
ax[0].plot(np.arange(len(x)) / rate + t0, x, lw=0.4)
ax[0].set_ylim(-1, 1); ax[0].set_ylabel("amplitude")
ax[1].specgram(x, NFFT=1024, Fs=rate, noverlap=768, cmap="magma", vmin=-120, vmax=-30, xextent=(t0, t0 + len(x) / rate))
ax[1].set_ylim(0, 12000); ax[1].set_ylabel("Hz"); ax[1].set_xlabel("seconds")
plt.tight_layout(); plt.savefig(sys.argv[2], dpi=80)
