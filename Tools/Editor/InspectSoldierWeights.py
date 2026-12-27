"""Logs whether SKM_Soldier finger bones actually own the glove vertices."""
import unreal

MESH = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
mesh = unreal.EditorAssetLibrary.load_asset(MESH)
unreal.log("WEIGHTINSPECT mesh %s" % mesh)
if not mesh:
    raise RuntimeError("missing soldier mesh")

mod = unreal.SkinWeightModifier()
ok = mod.set_skeletal_mesh(mesh)
unreal.log("WEIGHTINSPECT modifier %s verts %s" % (ok, mod.get_num_vertices() if ok else -1))
if not ok:
    raise RuntimeError("skin weight modifier failed")

n = mod.get_num_vertices()
finger_dom = 0
hand_dom = 0
other_dom = 0
right_chain = 0
right_finger_dom = 0
right_hand_dom = 0
left_chain = 0
left_finger_dom = 0
left_hand_dom = 0
finger_weight_sum = 0.0
hand_weight_on_fingerish = 0
dominant_counts = {}

def is_finger(name):
    return ("HandThumb" in name or "HandIndex" in name or "HandMiddle" in name or "HandRing" in name or "HandPinky" in name)

for v in range(n):
    weights = mod.get_vertex_weights(v)
    if not weights:
        continue
    best_bone = None
    best_w = -1.0
    right_inf = False
    left_inf = False
    finger_w = 0.0
    for bone, w in weights.items():
        name = str(bone)
        fw = float(w)
        if fw > best_w:
            best_w = fw
            best_bone = name
        if name.startswith("RightHand"):
            right_inf = True
        if name.startswith("LeftHand"):
            left_inf = True
        if is_finger(name):
            finger_w += fw
    if not best_bone:
        continue
    dominant_counts[best_bone] = dominant_counts.get(best_bone, 0) + 1
    if is_finger(best_bone):
        finger_dom += 1
    elif best_bone in ("LeftHand", "RightHand"):
        hand_dom += 1
    else:
        other_dom += 1
    if right_inf:
        right_chain += 1
        if is_finger(best_bone) and best_bone.startswith("Right"):
            right_finger_dom += 1
        elif best_bone == "RightHand":
            right_hand_dom += 1
        if finger_w < 0.35 and best_bone == "RightHand":
            hand_weight_on_fingerish += 1
    if left_inf:
        left_chain += 1
        if is_finger(best_bone) and best_bone.startswith("Left"):
            left_finger_dom += 1
        elif best_bone == "LeftHand":
            left_hand_dom += 1
    finger_weight_sum += finger_w

unreal.log("WEIGHTINSPECT all verts %d fingerDom %d handDom %d otherDom %d" % (n, finger_dom, hand_dom, other_dom))
unreal.log("WEIGHTINSPECT right chain %d fingerDom %d handDom %d" % (right_chain, right_finger_dom, right_hand_dom))
unreal.log("WEIGHTINSPECT left chain %d fingerDom %d handDom %d" % (left_chain, left_finger_dom, left_hand_dom))
unreal.log("WEIGHTINSPECT right hand-dom with finger weight under 0.35: %d" % hand_weight_on_fingerish)

interesting = [
    "RightHand", "RightHandThumb1", "RightHandThumb2", "RightHandThumb3",
    "RightHandIndex1", "RightHandIndex2", "RightHandIndex3",
    "RightHandMiddle1", "RightHandMiddle2", "RightHandMiddle3",
    "RightHandRing1", "RightHandRing2", "RightHandRing3",
    "RightHandPinky1", "RightHandPinky2", "RightHandPinky3",
    "LeftHand", "LeftHandIndex3", "LeftHandMiddle3",
]
for name in interesting:
    unreal.log("WEIGHTINSPECT dominant %s %d" % (name, dominant_counts.get(name, 0)))
