"""Pulls JPEG frames out of an MJPEG AVI: python ExtractAviFrame.py <file.avi> <frame index> [<frame index> ...] (writes <file>_<n>.jpg next to it)."""
import struct, sys, collections
path = sys.argv[1]
d = open(path, "rb").read()
assert d[:4] == b"RIFF" and d[8:12] == b"AVI ", "not an AVI"
frames = []
def walk(s, e):
    p = s
    while p + 8 <= e:
        cid = d[p:p+4]; size = struct.unpack("<I", d[p+4:p+8])[0]; data = p + 8
        if cid == b"LIST": walk(data + 4, data + size)
        elif cid == b"00dc": frames.append(d[data:data+size])
        p = data + size + (size & 1)
walk(12, len(d))
distinct = len(set(frames))
print("frames", len(frames), "distinct", distinct, "size histogram top", collections.Counter(len(f) for f in frames).most_common(3))
for a in sys.argv[2:]:
    i = min(int(a), len(frames) - 1)
    out = path.rsplit(".", 1)[0] + "_%d.jpg" % i
    open(out, "wb").write(frames[i]); print("wrote", out)
