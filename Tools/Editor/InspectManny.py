"""Dumps the Manny skeleton and animation facts the body code depends on. Output goes to the log (grep for CONTACTINSPECT)."""
import unreal

BASE = "/MoverExamples/Characters/Mannequins"
mesh = unreal.load_asset(BASE + "/Meshes/SKM_Manny_Simple")
unreal.log("CONTACTINSPECT mesh=%s" % mesh)
skel = mesh.skeleton
unreal.log("CONTACTINSPECT skeleton=%s" % skel.get_path_name())
names = unreal.SkeletalMeshEditorSubsystem().get_skeleton_bone_names() if False else None
bones = skel.get_editor_property("bone_tree") if False else None

# Bone hierarchy via the reference skeleton
ref = skel.get_reference_pose() if hasattr(skel, "get_reference_pose") else None
try:
    count = skel.get_num_bones()
    for i in range(count):
        unreal.log("CONTACTINSPECT bone %d %s parent=%s" % (i, skel.get_bone_name(i), skel.get_bone_name(skel.get_parent_index(i)) if skel.get_parent_index(i) >= 0 else "-"))
except Exception as e:
    unreal.log("CONTACTINSPECT bone listing failed: %s" % e)

for n in ["MM_Idle", "MM_Walk_Fwd", "MM_Walk_InPlace", "MM_Run_Fwd", "MF_Unarmed_Jog_Fwd", "MF_Unarmed_Jog_Bwd", "MF_Unarmed_Jog_Left", "MF_Unarmed_Jog_Right",
          "MM_Unarmed_Crouch_Idle", "MM_Unarmed_Crouch_Walk_Fwd", "MM_Unarmed_Crouch_Walk_Bwd", "MM_Unarmed_Crouch_Walk_Left", "MM_Unarmed_Crouch_Walk_Right",
          "MM_Unarmed_Crouch_Entry", "MM_Unarmed_Crouch_Exit"]:
    a = unreal.load_asset(BASE + "/Animations/Manny/" + n)
    try:
        unreal.log("CONTACTINSPECT anim %s len=%.3f rootmotion=%s loop=%s" % (n, a.get_play_length(), a.get_editor_property("enable_root_motion"), a.get_editor_property("loop")))
    except Exception as e:
        unreal.log("CONTACTINSPECT anim %s: %s (%s)" % (n, a, e))
