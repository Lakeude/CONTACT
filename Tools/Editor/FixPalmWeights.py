"""Move glove vertices that sit on the fingers off the wrist bone and onto the finger bones."""
import unreal

MESH = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
mesh = unreal.EditorAssetLibrary.load_asset(MESH)
if not mesh:
    raise RuntimeError("missing soldier mesh")

dyn = unreal.DynamicMesh()
unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
    mesh, dyn, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())

actor = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
comp = actor.skeletal_mesh_component
comp.set_skeletal_mesh_asset(mesh)

mod = unreal.SkinWeightModifier()
if not mod.set_skeletal_mesh(mesh):
    raise RuntimeError("skin weight modifier failed")

n = min(mod.get_num_vertices(), unreal.GeometryScript_MeshQueries.get_vertex_count(dyn))

def finger_bones(hand):
    names = []
    for finger in ("Thumb", "Index", "Middle", "Ring", "Pinky"):
        for joint in (1, 2, 3):
            names.append("%s%s%d" % (hand, finger, joint))
    return names

moved = {"RightHand": 0, "LeftHand": 0}
for hand in ("RightHand", "LeftHand"):
    hand_loc = comp.get_socket_location(hand)
    fingers = finger_bones(hand)
    finger_loc = {b: comp.get_socket_location(b) for b in fingers}
    for v in range(n):
        weights = mod.get_vertex_weights(v)
        if not weights:
            continue
        best = None
        best_w = -1.0
        for bone, w in weights.items():
            fw = float(w)
            if fw > best_w:
                best_w = fw
                best = str(bone)
        if best != hand:
            continue
        pos = unreal.GeometryScript_MeshQueries.get_vertex_position(dyn, v)
        p = pos[0] if isinstance(pos, tuple) else pos
        hd = (p - hand_loc).length()
        ranked = sorted(((p - loc).length(), b) for b, loc in finger_loc.items())
        nearest_d, nearest = ranked[0]
        second_d, second = ranked[1]
        # Wrist-weighted finger verts sit closer to a finger bone than to the wrist, and out along the finger.
        if nearest_d > 4.5 or nearest_d + 0.4 >= hd or hd < 3.0:
            continue
        w0 = 1.0 / max(nearest_d, 0.15)
        w1 = 1.0 / max(second_d, 0.15)
        total = w0 + w1
        new_w = {
            unreal.Name(nearest): w0 / total,
            unreal.Name(second): w1 / total,
        }
        mod.set_vertex_weights(v, new_w)
        moved[hand] += 1

mod.normalize_all_weights()
ok = mod.commit_weights_to_skeletal_mesh()
saved = unreal.EditorAssetLibrary.save_asset(MESH, only_if_is_dirty=False)
unreal.log("PALMFIX moved right %d left %d commit %s saved %s" % (moved["RightHand"], moved["LeftHand"], ok, saved))
actor.destroy_actor()
