"""Reports the soldier physics asset used for ragdoll planning.

CONTACT ragdoll ownership: the invisible UE mannequin driver is what Chaos simulates.
The Grab3D soldier mesh follows via retarget. This script documents the soldier PA so we
know how far it is from being able to own the sim itself.

Run:  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript="Tools/Editor/BuildSoldierPhys.py"
"""
import unreal

SOLDIER = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
PA_HINT = "/Game/Characters/Soldier/SKM_Soldier/PhysicsAsset/SKM_Soldier_PhysicsAsset"

mesh = unreal.load_asset(SOLDIER)
if not mesh:
    unreal.log_error("CONTACT: SKM_Soldier missing at %s" % SOLDIER)
else:
    pa = mesh.get_editor_property("physics_asset")
    if not pa:
        pa = unreal.load_asset(PA_HINT)
    if not pa:
        unreal.log_warning("CONTACT: soldier has no PhysicsAsset (ragdoll stays on the mannequin driver).")
    else:
        bodies = pa.get_editor_property("skeletal_body_setups") or []
        constraints = pa.get_editor_property("constraint_setup") or []
        unreal.log("CONTACT soldier PA: %s — %d bodies, %d constraints" % (pa.get_name(), len(bodies), len(constraints)))
        names = []
        for b in bodies:
            if b:
                names.append(str(b.get_editor_property("bone_name")))
        unreal.log("CONTACT soldier PA bones: %s" % ", ".join(names))
        need = ["Hips", "Spine", "Spine01", "Spine02", "neck", "Head",
                "LeftArm", "LeftForeArm", "LeftHand", "RightArm", "RightForeArm", "RightHand",
                "LeftUpLeg", "LeftLeg", "RightUpLeg", "RightLeg"]
        missing = [n for n in need if n not in names]
        if missing:
            unreal.log_warning("CONTACT soldier PA incomplete (mannequin remains ragdoll owner). Missing: %s" % ", ".join(missing))
        else:
            unreal.log("CONTACT soldier PA looks complete — a future -ContactSoldierRagdoll flag could flip ownership.")
unreal.log("CONTACT: BuildSoldierPhys done (report only; ownership unchanged).")
