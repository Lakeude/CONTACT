"""Measures a recorded WAV: per-0.25 s RMS/peak (dBFS), clipping, DC, silence. Usage: python AnalyzeWav.py file.wav"""
import sys, wave, struct, math

w = wave.open(sys.argv[1], "rb")
ch, sw, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
raw = w.readframes(n)
if sw == 2:
    s = struct.unpack("<%dh" % (len(raw) // 2), raw); full = 32768.0
elif sw == 4:
    s = struct.unpack("<%di" % (len(raw) // 4), raw); full = 2147483648.0
else:
    raise SystemExit("unsupported sample width %d" % sw)
print("channels=%d width=%d rate=%d seconds=%.2f" % (ch, sw, rate, n / rate))
step = rate // 4
clip = 0
rows = []
for i in range(0, n - step, step):
    seg = s[i * ch:(i + step) * ch]
    rms = math.sqrt(sum(x * x for x in seg) / len(seg)) / full
    pk = max(abs(x) for x in seg) / full
    clip += sum(1 for x in seg if abs(x) >= full * 0.999)
    rows.append((i / rate, 20 * math.log10(max(rms, 1e-6)), 20 * math.log10(max(pk, 1e-6))))
for t, r, p in rows:
    bar = "#" * max(0, int((r + 80) / 2))
    print("%5.2fs rms %6.1f dB  peak %6.1f dB %s" % (t, r, p, bar))
print("clipped samples:", clip)
mean = sum(s) / len(s) / full
print("DC offset: %.5f" % mean)
