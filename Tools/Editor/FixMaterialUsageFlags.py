"""Sets the usage flags that imported foliage, props and the soldier material need, so the renderer uses them instead of the default material."""
import os
import re
import unreal

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
paths = set()
log_dir = os.path.join(project, "Saved", "Logs")
logs = [os.path.join(log_dir, f) for f in os.listdir(log_dir) if f.endswith(".log")] if os.path.isdir(log_dir) else []
logs.append(os.path.join(os.environ.get("TEMP", ""), "contact_capture.log"))
for log in logs:
    if not os.path.isfile(log):
        continue
    with open(log, "r", encoding="utf-8", errors="ignore") as fh:
        for line in fh:
            m = re.search(r"Material (\S+) missing usage flag (SkeletalMesh|InstancedStaticMeshes)", line)
            if m:
                paths.add((m.group(1).split(".")[0], m.group(2)))

# Always include the materials named by the latest captures.
paths.add(("/Game/Characters/Soldier/SKM_Soldier/Materials/Material_1", "SkeletalMesh"))

fixed = 0
for path, flag in sorted(paths):
    mat = unreal.load_asset(path)
    if mat is None:
        unreal.log_warning("CONTACT usage: cannot load " + path)
        continue
    base = mat.get_base_material() if hasattr(mat, "get_base_material") else mat
    prop = "used_with_skeletal_mesh" if flag == "SkeletalMesh" else "used_with_instanced_static_meshes"
    if not base.get_editor_property(prop):
        base.set_editor_property(prop, True)
        unreal.MaterialEditingLibrary.recompile_material(base)
        unreal.EditorAssetLibrary.save_loaded_asset(base)
        fixed += 1
        unreal.log("CONTACT usage: %s -> %s" % (base.get_path_name(), prop))
unreal.log("CONTACT usage: fixed %d materials (checked %d)" % (fixed, len(paths)))
