"""Applies the finger rig worked out by rig_soldier_hands.py to SKM_Soldier, in place (materials, textures and the other bones are untouched).

Run:  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=<abs>/Tools/Editor/ApplyHandRig.py
Input: Saved/Shots/audit/fixnow17/hand_rig.json, or the path in the environment variable CONTACT_HAND_RIG.
"""
import json
import os
import unreal

MESH = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
ROOT = unreal.Paths.convert_relative_path_to_full(unreal.SystemLibrary.get_project_directory())
RIG = os.environ.get("CONTACT_HAND_RIG") or os.path.join(ROOT, "Saved", "Shots", "audit", "fixnow17", "hand_rig.json")
FINGERS = ("Thumb", "Index", "Middle", "Ring", "Pinky")

rig = json.load(open(RIG))
mesh = unreal.EditorAssetLibrary.load_asset(MESH)
if not mesh:
    raise RuntimeError("missing soldier mesh")


def position(dyn, v):
    pos = unreal.GeometryScript_MeshQueries.get_vertex_position(dyn, v)
    return pos[0] if isinstance(pos, tuple) else pos


# ---- 1. the glove vertices go back to where the model had them (an earlier edit pressed the thumbs flat) ----
dyn = unreal.DynamicMesh()
unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
    mesh, dyn, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
restored = 0
# The mesh's vertex order changes when it is written back, so every entry says where its vertex must be now.
for key, move in rig["restore"].items():
    v = int(key)
    gap = (position(dyn, v) - unreal.Vector(*move["from"])).length()
    if gap > 0.002:
        raise RuntimeError("vertex %d is %.3f cm from where the rig expects it: nothing was saved" % (v, gap))
    dyn.set_vertex_position(v, unreal.Vector(*move["to"]), True)
    restored += 1
opts = unreal.GeometryScriptCopyMeshToAssetOptions()
opts.set_editor_property("bUseOriginalVertexOrder", True)
opts.set_editor_property("bEnableRecomputeNormals", True)
opts.set_editor_property("bEnableRecomputeTangents", True)
unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(dyn, mesh, opts, unreal.GeometryScriptMeshWriteLOD())
unreal.log("HANDRIG vertices restored %d" % restored)

# ---- 2. the finger bones move into the real fingers; they keep the hand's orientation ----
mod = unreal.SkeletonModifier()
if not mod.set_skeletal_mesh(mesh):
    raise RuntimeError("skeleton modifier failed")
names, transforms = [], []
for side in ("Left", "Right"):
    for finger in FINGERS:
        parent = side + "Hand"
        parent_global = mod.get_bone_transform(parent, True)
        for joint in (1, 2, 3):
            name = "%sHand%s%d" % (side, finger, joint)
            if str(mod.get_parent_name(name)) != parent:
                raise RuntimeError("%s is not a child of %s" % (name, parent))
            want = unreal.Transform()
            want.translation = unreal.Vector(*rig["bones"][name])
            want.rotation = mod.get_bone_transform(name, True).rotation
            want.scale3d = parent_global.scale3d
            names.append(name)
            transforms.append(want.make_relative(parent_global))
            parent, parent_global = name, want
if not mod.set_bones_transforms(names, transforms, True):
    raise RuntimeError("set_bones_transforms failed")
if not mod.commit_skeleton_to_skeletal_mesh():
    raise RuntimeError("commit skeleton failed")

# ---- 3. weights ----
skin = unreal.SkinWeightModifier()
if not skin.set_skeletal_mesh(mesh):
    raise RuntimeError("skin weight modifier failed")
# Matched by position, not by index: copies of a vertex split by a seam share a position and get the same weights.
fresh = unreal.DynamicMesh()
unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
    mesh, fresh, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
CELL = 0.01
table = {}
for entry in rig["by_position"]:
    table.setdefault(tuple(int(round(c / CELL)) for c in entry["p"]), entry)


def lookup(p):
    base = [int(round(c / CELL)) for c in (p.x, p.y, p.z)]
    best, best_d = None, 0.004
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dz in (-1, 0, 1):
                e = table.get((base[0] + dx, base[1] + dy, base[2] + dz))
                if e:
                    d = (p - unreal.Vector(*e["p"])).length()
                    if d < best_d:
                        best, best_d = e, d
    return best


count, written, strangers, used = skin.get_num_vertices(), 0, 0, set()
for v in range(count):
    entry = lookup(position(fresh, v))
    if entry is None:
        continue
    now = skin.get_vertex_weights(v)
    if not any("Hand" in str(b) for b in now.keys()):
        strangers += 1
    if skin.set_vertex_weights(v, {unreal.Name(b): float(w) for b, w in entry["w"].items()}, True):
        written += 1
        used.add(id(entry))
unreal.log("HANDRIG weight slots %d matched %d without a hand weight before %d" % (count, written, strangers))
if strangers > 0.02 * max(written, 1):
    raise RuntimeError("weights and vertices are numbered differently: nothing was saved")
skin.normalize_all_weights()
if not skin.commit_weights_to_skeletal_mesh():
    raise RuntimeError("commit weights failed")

# ---- check what is on the asset now, then save ----
check = unreal.SkeletonModifier()
check.set_skeletal_mesh(mesh)
worst = max((check.get_bone_transform(n, True).translation - unreal.Vector(*rig["bones"][n])).length() for n in names)
unreal.log("HANDRIG weights %d of %d, worst bone error %.3f cm" % (len(used), len(table), worst))
if worst > 0.05 or len(used) < 0.98 * len(table):
    raise RuntimeError("the rig did not land on the asset; nothing was saved")
saved = unreal.EditorAssetLibrary.save_asset(MESH, only_if_is_dirty=False)
skeleton = mesh.get_editor_property("skeleton")
saved_skeleton = unreal.EditorAssetLibrary.save_loaded_asset(skeleton, only_if_is_dirty=False)
unreal.log("HANDRIG saved mesh %s skeleton %s" % (saved, saved_skeleton))
