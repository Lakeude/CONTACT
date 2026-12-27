"""Find glove vertices weighted to the wrist that actually sit on the fingers."""
import unreal

MESH = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
mesh = unreal.EditorAssetLibrary.load_asset(MESH)
dyn = unreal.DynamicMesh()
unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
    mesh, dyn, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())

actor = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
comp = actor.skeletal_mesh_component
comp.set_skeletal_mesh_asset(mesh)

mod = unreal.SkinWeightModifier()
mod.set_skeletal_mesh(mesh)
n = min(mod.get_num_vertices(), unreal.GeometryScript_MeshQueries.get_vertex_count(dyn))

def bones_for(side):
    prefix = "LeftHand" if side == 0 else "RightHand"
    names = [prefix]
    for finger in ("Thumb", "Index", "Middle", "Ring", "Pinky"):
        for joint in (1, 2, 3):
            names.append("%s%s%d" % (prefix, finger, joint))
    return names

for side, hand in ((1, "RightHand"), (0, "LeftHand")):
    hand_loc = comp.get_socket_location(hand)
    finger_bones = bones_for(side)[1:]
    finger_loc = {b: comp.get_socket_location(b) for b in finger_bones}
    hand_dom = 0
    closer_to_finger = 0
    fingerish = 0
    min_z = 1e9
    max_finger_d = 0.0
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
        hand_dom += 1
        pos = unreal.GeometryScript_MeshQueries.get_vertex_position(dyn, v)
        p = pos[0] if isinstance(pos, tuple) else pos
        hd = (p - hand_loc).length()
        nearest = None
        nd = 1e9
        for b, loc in finger_loc.items():
            d = (p - loc).length()
            if d < nd:
                nd = d
                nearest = b
        if nd + 0.4 < hd:
            closer_to_finger += 1
            if p.z < min_z:
                min_z = p.z
            if nd > max_finger_d:
                max_finger_d = nd
        if nd < 2.6 and hd > 3.2:
            fingerish += 1
    unreal.log("PALMWEIGHT %s handDom %d closerToFinger %d fingerish %d lowestFingerishZ %.2f" % (
        hand, hand_dom, closer_to_finger, fingerish, min_z if closer_to_finger else 0.0))

actor.destroy_actor()
