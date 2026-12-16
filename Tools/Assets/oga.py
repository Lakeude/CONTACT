"""OpenGameArt helper: search CC0 sound effects, list a page's files, download them.

  python oga.py search "<keywords>"          -> /content/<slug> | title
  python oga.py list <slug> [<slug> ...]     -> license + file URLs
  python oga.py get <slug> <outdir>          -> downloads every audio file (and unzips archives) of a page
Only pages whose license line says CC0 are downloaded.
"""
import io
import os
import re
import sys
import urllib.parse
import urllib.request
import zipfile

UA = {"User-Agent": "Mozilla/5.0 (CONTACT game dev; contact: local)"}
BASE = "https://opengameart.org"


def fetch(url):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read()


def page(slug):
    html = fetch(BASE + "/content/" + slug).decode("utf8", "replace")
    lic = re.findall(r'href="https?://[^"]*(?:creativecommons|licenses)[^"]*"[^>]*>([^<]+)<', html)
    title = re.search(r"<title>([^<|]+)", html)
    i = html.find("field-name-field-art-licenses")
    cc0 = i >= 0 and "license-name'>CC0<" in html[i:i + 900]
    files = re.findall(r'href="(https?://opengameart\.org/sites/default/files/[^"]+)"', html)
    files = [f for f in dict.fromkeys(files) if re.search(r"\.(wav|ogg|mp3|flac|zip|7z)(\?|$)", f, re.I)]
    return title.group(1).strip() if title else slug, lic, cc0, files


def cmd_search(q):
    u = BASE + "/art-search-advanced?keys=" + urllib.parse.quote(q) + "&field_art_type_tid%5B%5D=13&field_art_licenses_tid%5B%5D=4&sort_by=count&sort_order=DESC"
    html = fetch(u).decode("utf8", "replace")
    for slug, title in re.findall(r'href="/content/([^"]+)"[^>]*>([^<]+)<', html):
        if slug != "faq":
            print("  %s | %s" % (slug, title))


def cmd_list(slugs):
    for s in slugs:
        t, lic, cc0, files = page(s)
        print("== %s (%s) license=%s cc0=%s" % (s, t, ",".join(dict.fromkeys(lic)), cc0))
        for f in files:
            print("   " + f)


def cmd_get(slug, out):
    t, lic, cc0, files = page(slug)
    if not cc0:
        print("SKIP %s: not marked CC0" % slug)
        return
    os.makedirs(out, exist_ok=True)
    for f in files:
        name = urllib.parse.unquote(os.path.basename(urllib.parse.urlparse(f).path))
        data = fetch(f)
        if name.lower().endswith(".7z"):
            import py7zr
            with py7zr.SevenZipFile(io.BytesIO(data)) as z:
                z.extractall(os.path.join(out, os.path.splitext(name)[0]))
            print("un7z", name)
        elif name.lower().endswith(".zip"):
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                z.extractall(os.path.join(out, os.path.splitext(name)[0]))
            print("unzipped", name)
        else:
            with open(os.path.join(out, name), "wb") as fh:
                fh.write(data)
            print("saved", name, len(data))


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[0] == "search":
        cmd_search(a[1])
    elif a[0] == "list":
        cmd_list(a[1:])
    elif a[0] == "get":
        cmd_get(a[1], a[2])

