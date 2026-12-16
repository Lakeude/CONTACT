"""List the pivot/marker nodes (not plain meshes) and overall bounds (cm, model frame) of vehicle models: python parts_probe.py slug ..."""
import json, os, sys
D = os.path.join(os.path.dirname(__file__), "..", "..", "Content", "Models")
for slug in sys.argv[1:]:
    parts = json.load(open(os.path.join(D, slug + ".parts.json")))["parts"]
    lo = [1e9] * 3; hi = [-1e9] * 3
    for p in parts:
        if p.get("mesh"):
            for i in range(3):
                lo[i] = min(lo[i], p["boundsMin"][i]); hi[i] = max(hi[i], p["boundsMax"][i])
    print("==", slug, "meshes", sum(1 for p in parts if p.get("mesh")), "nodes", len(parts))
    print("  bounds (glTF m, x right? y up z): min", [round(v, 2) for v in lo], "max", [round(v, 2) for v in hi])
    for p in parts:
        n = p["node"]
        if p.get("mesh") and not any(k in n for k in ("wheel", "rotor", "track", "turret", "gun", "steer", "door", "barrel")):
            continue
        print("   %-24s parent %-18s mesh %-16s pivot %s" % (n, p["parent"], p.get("mesh") or "-", [round(v, 2) for v in p["pivot"]]))
