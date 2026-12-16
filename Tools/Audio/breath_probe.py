import glob, os, numpy as np, soundfile as sf
from scipy.signal import butter, sosfilt
RAW = os.path.join(os.path.dirname(__file__), "..", "..", "ExternalAssets", "audio", "raw", "breathing-tired")
p = glob.glob(os.path.join(RAW, "**", "*.wav"), recursive=True)[0]
x, sr = sf.read(p, dtype="float32", always_2d=True)
x = x.mean(axis=1)
y = sosfilt(butter(4, 250 / (sr / 2), btype="high", output="sos"), x)
win = int(sr * 0.05)
env = np.sqrt(np.convolve(y * y, np.ones(win) / win, mode="same"))
print(p, sr, len(x) / sr, "s; raw rms %.4f  hp rms %.4f  hp peak %.4f" % (np.sqrt((x * x).mean()), np.sqrt((y * y).mean()), np.abs(y).max()))
step = int(sr * 0.1)
for i in range(0, len(x) - step, step):
    e = env[i:i + step].mean()
    print("%.1f s  %s %.4f" % (i / sr, "#" * int(e / env.max() * 50), e))
