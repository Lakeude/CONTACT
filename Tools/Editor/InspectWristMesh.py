"""Read-only inspection of the soldier hand mesh, bones, LODs and skin weights."""
import unreal

MESH = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
mesh = unreal.EditorAssetLibrary.load_asset(MESH)
unreal.log("WRIST mesh %s" % mesh.get_name())

actor = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
comp = actor.skeletal_mesh_component
comp.set_skeletal_mesh_asset(mesh)

names = []
i = 0
while True:
    n = comp.get_bone_name(i)
    if str(n) == "None":
        break
    names.append(str(n))
    i += 1
for idx, n in enumerate(names):
    parent = comp.get_parent_bone(n)
    loc = comp.get_socket_location(n)
    rot = comp.get_socket_rotation(n)
    if any(k in n for k in ("Hand", "Arm", "Fore")):
        unreal.log("WRIST bone %d %s parent %s loc (%.2f %.2f %.2f) rot (%.1f %.1f %.1f)" % (
            idx, n, parent, loc.x, loc.y, loc.z, rot.pitch, rot.yaw, rot.roll))

dyn = unreal.DynamicMesh()
for lod_index in range(4):
    lod = unreal.GeometryScriptMeshReadLOD()
    lod.lod_index = lod_index
    d = unreal.DynamicMesh()
    try:
        unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(mesh, d, unreal.GeometryScriptCopyMeshFromAssetOptions(), lod)
        unreal.log("WRIST lod %d verts %s" % (lod_index, unreal.GeometryScript_MeshQueries.get_vertex_count(d)))
        if lod_index == 0:
            dyn = d
    except Exception as e:
        unreal.log("WRIST lod %d failed %s" % (lod_index, e))

mod = unreal.SkinWeightModifier()
ok = mod.set_skeletal_mesh(mesh)
n = min(mod.get_num_vertices(), unreal.GeometryScript_MeshQueries.get_vertex_count(dyn))
unreal.log("WRIST weights ok %s verts %d meshverts %d" % (ok, mod.get_num_vertices(), unreal.GeometryScript_MeshQueries.get_vertex_count(dyn)))

for hand in ("RightHand", "LeftHand"):
    hand_loc = comp.get_socket_location(hand)
    prefix = hand
    counts = {}
    far = []
    for v in range(n):
        pos = unreal.GeometryScript_MeshQueries.get_vertex_position(dyn, v)
        p = pos[0] if isinstance(pos, tuple) else pos
        weights = mod.get_vertex_weights(v)
        if not weights:
            continue
        best = None
        best_w = -1.0
        infl = []
        for bone, w in weights.items():
            fw = float(w)
            infl.append((str(bone), fw))
            if fw > best_w:
                best_w = fw
                best = str(bone)
        if not best or not best.startswith(prefix) and best != prefix.replace("Hand", "ForeArm"):
            continue
        counts[best] = counts.get(best, 0) + 1
        if best == hand:
            d = (p - hand_loc).length()
            if d > 9.0:
                infl.sort(key=lambda t: -t[1])
                far.append((d, v, p, infl[:3]))
    unreal.log("WRIST %s dominant counts %s" % (hand, sorted(counts.items(), key=lambda kv: -kv[1])))
    far.sort(key=lambda t: -t[0])
    unreal.log("WRIST %s hand-weighted farther than 9cm: %d" % (hand, len(far)))
    for d, v, p, infl in far[:25]:
        rel = p - hand_loc
        unreal.log("WRIST %s far v%d d%.2f rel(%.2f %.2f %.2f) %s" % (hand, v, d, rel.x, rel.y, rel.z, infl))

actor.destroy_actor()
