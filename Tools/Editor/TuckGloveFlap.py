"""Lay the flap that sticks out from the little-finger side of each glove against the hand.

The flap is a pair of separate pieces on the little-finger side of each glove, weighted to the hand bone.
When the hand closes on a grip, the pieces hang below the grip. Their vertices are moved onto the glove
surface underneath them, slightly outside it, and smoothed. Vertices that share a position, including
copies split by UV and normal seams, receive the same position so the seams stay closed. Vertices that
meet the surrounding glove stay where they are. Skin weights and topology are unchanged.
"""
import json
import unreal

MESH = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
ROOT = r"C:\Users\price\OneDrive\Documents\Unreal Projects\CONTACT"
SOURCE = ROOT + r"\Saved\Shots\handmesh.json"
TARGET = ROOT + r"\Saved\Shots\audit\flap_conform_positions.json"

mesh = unreal.EditorAssetLibrary.load_asset(MESH)
if not mesh:
    raise RuntimeError("missing soldier mesh")

dyn = unreal.DynamicMesh()
unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
    mesh, dyn, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())

src = json.load(open(SOURCE, encoding="utf-8"))["verts"]
dst = json.load(open(TARGET, encoding="utf-8"))
nv = unreal.GeometryScript_MeshQueries.get_vertex_count(dyn)
if nv != len(src) or nv != len(dst):
    raise RuntimeError("vertex count mismatch: mesh %d source %d target %d" % (nv, len(src), len(dst)))


def position(v):
    pos = unreal.GeometryScript_MeshQueries.get_vertex_position(dyn, v)
    return pos[0] if isinstance(pos, tuple) else pos


mismatch = 0
for v in range(nv):
    p = position(v)
    s = src[v]["p"]
    if abs(p.x - s[0]) > 1e-3 or abs(p.y - s[1]) > 1e-3 or abs(p.z - s[2]) > 1e-3:
        mismatch += 1
if mismatch:
    raise RuntimeError("%d mesh vertices differ from the exported mesh; positions were not changed" % mismatch)

moved = 0
for v in range(nv):
    q = dst[v]
    s = src[v]["p"]
    if abs(q[0] - s[0]) > 1e-5 or abs(q[1] - s[1]) > 1e-5 or abs(q[2] - s[2]) > 1e-5:
        dyn.set_vertex_position(v, unreal.Vector(q[0], q[1], q[2]), True)
        moved += 1

opts = unreal.GeometryScriptCopyMeshToAssetOptions()
opts.set_editor_property("bUseOriginalVertexOrder", True)
opts.set_editor_property("bEnableRecomputeNormals", True)
opts.set_editor_property("bEnableRecomputeTangents", True)
write_lod = unreal.GeometryScriptMeshWriteLOD()
result = unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(dyn, mesh, opts, write_lod)
outcome = result[-1] if isinstance(result, tuple) else None
saved = unreal.EditorAssetLibrary.save_asset(MESH, only_if_is_dirty=False)
unreal.log("GLOVEFLAP conformed vertices %d outcome %s saved %s verts %d" % (moved, outcome, saved, nv))
