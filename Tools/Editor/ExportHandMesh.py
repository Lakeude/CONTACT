"""Export soldier hand vertices, weights, triangles and bone positions for offline inspection. Read-only."""
import json
import unreal

MESH = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
mesh = unreal.EditorAssetLibrary.load_asset(MESH)
dyn = unreal.DynamicMesh()
unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
    mesh, dyn, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())

actor = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
comp = actor.skeletal_mesh_component
comp.set_skeletal_mesh_asset(mesh)

bones = {}
i = 0
while True:
    n = str(comp.get_bone_name(i))
    if n == "None":
        break
    loc = comp.get_socket_location(n)
    bones[n] = {"parent": str(comp.get_parent_bone(n)), "loc": [loc.x, loc.y, loc.z]}
    i += 1

mod = unreal.SkinWeightModifier()
mod.set_skeletal_mesh(mesh)
nv = unreal.GeometryScript_MeshQueries.get_vertex_count(dyn)
nw = mod.get_num_vertices()

verts = []
for v in range(nv):
    pos = unreal.GeometryScript_MeshQueries.get_vertex_position(dyn, v)
    p = pos[0] if isinstance(pos, tuple) else pos
    weights = {}
    if v < nw:
        w = mod.get_vertex_weights(v)
        if w:
            weights = {str(b): float(val) for b, val in w.items()}
    verts.append({"p": [p.x, p.y, p.z], "w": weights})

tris = []
nt = unreal.GeometryScript_MeshQueries.get_num_triangle_i_ds(dyn)
for t in range(nt):
    res = unreal.GeometryScript_MeshQueries.get_triangle_indices(dyn, t)
    if isinstance(res, tuple):
        idx = res[0]
        valid = res[-1] if len(res) > 1 else True
    else:
        idx = res
        valid = True
    if not valid:
        continue
    tris.append([int(idx.x), int(idx.y), int(idx.z)])

out = r"C:\Users\price\OneDrive\Documents\Unreal Projects\CONTACT\Saved\Shots\handmesh.json"
with open(out, "w") as f:
    json.dump({"bones": bones, "verts": verts, "tris": tris}, f)
unreal.log("HANDEXPORT verts %d weights %d tris %d bones %d" % (nv, nw, len(tris), len(bones)))
actor.destroy_actor()
