"""Lists the clips of the sound bank for the given sounds, with measured peak / rms / length / clipping."""
import json, sys, wave, struct, math, collections, os

root = os.path.join(os.path.dirname(__file__), "..", "..", "Content", "Audio")
m = json.load(open(os.path.join(root, "manifest.json")))
want = set(sys.argv[1:]) or {"RifleShot", "PistolShot", "BulletImpact", "Breath"}
groups = collections.defaultdict(list)
for x in m["clips"]:
    groups[x["sound"]].append(x)
for k, v in groups.items():
    if k not in want:
        continue
    print("==", k, len(v))
    for x in v:
        path = os.path.join(root, x["file"])
        w = wave.open(path)
        n = w.getnframes(); ch = w.getnchannels(); sr = w.getframerate()
        d = struct.unpack("<%dh" % (n * ch), w.readframes(n))
        peak = max(abs(s) for s in d) / 32768.0
        rms = math.sqrt(sum(s * s for s in d) / len(d)) / 32768.0
        clip = sum(1 for s in d if abs(s) >= 32700) / len(d)
        # time to fall 30 dB below peak
        win = int(sr * 0.01)
        env = [max(abs(s) for s in d[i:i + win]) / 32768.0 for i in range(0, len(d) - win, win)]
        pk = max(env)
        last = max((i for i, e in enumerate(env) if e > pk * 0.03), default=0) * 0.01
        print("  %-9s %-34s %.2fs peak %.2f rms %.3f clip %.4f tail30dB %.2fs gain %.2f  %s" % (x.get("surface"), x["file"], n / sr, peak, rms, clip, last, x["gain"], x["source"]))
