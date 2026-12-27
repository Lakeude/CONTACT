"""Fetch CC0 bullet-flesh and choke previews from Freesound (public CDN previews) into ExternalAssets/audio/raw/freesound-cc0."""
import os
import re
import urllib.request

UA = {"User-Agent": "Mozilla/5.0 (CONTACT game dev)"}
OUT = os.path.join(os.path.dirname(__file__), "..", "..", "ExternalAssets", "audio", "raw", "freesound-cc0")
os.makedirs(OUT, exist_ok=True)

# (sound_id, username, out_name) — all CC0 on Freesound
CLIPS = [
    (138478, "JustInvoke", "bullet_blood_01"),
    (138479, "JustInvoke", "bullet_blood_02"),
    (138480, "JustInvoke", "bullet_blood_03"),
    (138481, "JustInvoke", "bullet_blood_04"),
    (444723, "Breviceps", "choke_cough_01"),
]


def fetch(url):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read()


for sid, user, name in CLIPS:
    page = f"https://freesound.org/people/{user}/sounds/{sid}/"
    try:
        html = fetch(page).decode("utf8", "replace")
    except Exception as e:
        print("FAIL page", page, e)
        continue
    m = re.search(r"https://cdn\.freesound\.org/previews/[^\"']+-hq\.(?:mp3|ogg)", html)
    if not m:
        m = re.search(r"https://cdn\.freesound\.org/previews/[^\"']+\.(?:mp3|ogg)", html)
    if not m:
        print("NO PREVIEW", page)
        continue
    url = m.group(0)
    data = fetch(url)
    ext = url.rsplit(".", 1)[-1]
    path = os.path.join(OUT, f"{name}.{ext}")
    with open(path, "wb") as f:
        f.write(data)
    print("saved", path, len(data), "from", url)
