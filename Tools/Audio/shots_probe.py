import sys, glob, os, numpy as np, soundfile as sf
RAW = os.path.join(os.path.dirname(__file__), "..", "..", "ExternalAssets", "audio", "raw")
for pat in sys.argv[1:]:
    for p in sorted(glob.glob(os.path.join(RAW, pat), recursive=True)):
        x, sr = sf.read(p, dtype="float32", always_2d=True)
        m = x.mean(axis=1)
        win = int(sr * 0.003)
        env = np.convolve(np.abs(m), np.ones(win) / win, mode="same")
        peak = env.max()
        ok = np.where(env > peak * 10 ** (-24 / 20))[0]
        on, last = [], -10 ** 9
        for i in ok:
            if i - last > sr * 0.3:
                on.append(i)
            last = i
        print(os.path.relpath(p, RAW)[-60:], "dur %.1f" % (len(m) / sr))
        for o in on:
            seg = env[o:o + int(sr * 0.05)]
            after = env[o + int(sr * 0.3):o + int(sr * 0.6)]
            print("   t=%.2f  peak %.0f%% of max   level 0.3-0.6s after: %.0f dB" % (o / sr, 100 * seg.max() / peak, 20 * np.log10((after.mean() + 1e-9) / seg.max())))
