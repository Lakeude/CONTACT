"""Which bones own the glove vertices nearest each soldier fingertip, and where the mannequin fingertips rest."""
import unreal

SOLDIER = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
MANNY = "/MoverExamples/Characters/Mannequins/Meshes/SKM_Manny_Simple"

mesh = unreal.EditorAssetLibrary.load_asset(SOLDIER)
dyn = unreal.DynamicMesh()
opts = unreal.GeometryScriptCopyMeshFromAssetOptions()
lod = unreal.GeometryScriptMeshReadLOD()
unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(mesh, dyn, opts, lod)
unreal.log("TIPINSPECT copied verts %s" % unreal.GeometryScript_MeshQueries.get_vertex_count(dyn))

actor = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
comp = actor.skeletal_mesh_component
comp.set_skeletal_mesh_asset(mesh)

mod = unreal.SkinWeightModifier()
ok = mod.set_skeletal_mesh(mesh)
unreal.log("TIPINSPECT modifier %s verts %s" % (ok, mod.get_num_vertices() if ok else -1))

tips = [
    "RightHandThumb3", "RightHandIndex3", "RightHandMiddle3", "RightHandRing3", "RightHandPinky3",
    "LeftHandThumb3", "LeftHandIndex3", "LeftHandMiddle3", "LeftHandRing3", "LeftHandPinky3",
]
tip_loc = {name: comp.get_socket_location(name) for name in tips}

n = min(mod.get_num_vertices(), unreal.GeometryScript_MeshQueries.get_vertex_count(dyn))
near = {name: [] for name in tips}
for v in range(n):
    pos = unreal.GeometryScript_MeshQueries.get_vertex_position(dyn, v)
    # get_vertex_position may return (vector, valid) 
    p = pos[0] if isinstance(pos, tuple) else pos
    for name in tips:
        t = tip_loc[name]
        d2 = (p.x - t.x) ** 2 + (p.y - t.y) ** 2 + (p.z - t.z) ** 2
        if d2 < 4.0:  # 2 cm
            near[name].append((d2, v))

for name in tips:
    near[name].sort()
    counts = {}
    for _, v in near[name][:50]:
        weights = mod.get_vertex_weights(v)
        best = None
        best_w = -1.0
        if weights:
            for bone, w in weights.items():
                fw = float(w)
                if fw > best_w:
                    best_w = fw
                    best = str(bone)
        counts[best] = counts.get(best, 0) + 1
    ranked = sorted(counts.items(), key=lambda kv: -kv[1])
    unreal.log("TIPINSPECT %s near %d owners %s" % (name, len(near[name]), ranked[:6]))

for finger in ("Thumb", "Index", "Middle", "Ring", "Pinky"):
    a = comp.get_socket_location("RightHand%s1" % finger)
    b = comp.get_socket_location("RightHand%s3" % finger)
    unreal.log("TIPINSPECT right %s span %.2f knuckle %s tip %s" % (finger, (b - a).length(), a, b))

actor.destroy_actor()

manny = unreal.EditorAssetLibrary.load_asset(MANNY)
unreal.log("TIPINSPECT manny asset %s" % manny)
if manny:
    actor_m = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
    comp_m = actor_m.skeletal_mesh_component
    comp_m.set_skeletal_mesh_asset(manny)
    for bone in ("hand_r", "thumb_03_r", "index_01_r", "index_03_r", "middle_03_r", "ring_03_r", "pinky_01_r", "pinky_03_r",
                 "hand_l", "index_03_l", "pinky_03_l", "thumb_03_l"):
        unreal.log("TIPINSPECT manny %s loc %s" % (bone, comp_m.get_socket_location(bone)))
    actor_m.destroy_actor()
