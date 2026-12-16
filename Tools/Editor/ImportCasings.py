"""Import CC0 loose-ammo casings (Pichuliru Flat Ammunition) into fixed paths under /Game/Imported/Casings/.

Run (editor closed):
  UnrealEditor-Cmd CONTACT.uproject -nullrhi -unattended -nopause -NoSplash
    -ExecutePythonScript=.../Tools/Editor/ImportCasings.py
"""
import os
import unreal

PROJECT = unreal.SystemLibrary.get_project_directory()
UE_DIR = os.path.join(PROJECT, "ExternalAssets", "ue")
DEST_ROOT = "/Game/Imported/Casings"

# (source glb stem without .glb, final StaticMesh path without class suffix)
JOBS = (
    ("casing-rifle", "/Game/Imported/Casings/SM_CasingRifle"),
    ("casing-pistol", "/Game/Imported/Casings/SM_CasingPistol"),
    ("casing-shotgun", "/Game/Imported/Casings/SM_CasingShotgun"),
)

tools = unreal.AssetToolsHelpers.get_asset_tools()
unreal.EditorAssetLibrary.make_directory(DEST_ROOT)

for src_name, final_path in JOBS:
    src = os.path.join(UE_DIR, src_name + ".glb")
    if not os.path.exists(src):
        unreal.log_error("CONTACT-CASING missing %s" % src)
        continue
    import_dir = DEST_ROOT + "/_import_" + src_name
    if unreal.EditorAssetLibrary.does_directory_exist(import_dir):
        unreal.EditorAssetLibrary.delete_directory(import_dir)
    unreal.EditorAssetLibrary.make_directory(import_dir)

    task = unreal.AssetImportTask()
    task.set_editor_property("filename", src)
    task.set_editor_property("destination_path", import_dir)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    tools.import_asset_tasks([task])

    listed = unreal.EditorAssetLibrary.list_assets(import_dir, recursive=True, include_folder=False)
    mesh_path = None
    for a in listed:
        data = unreal.EditorAssetLibrary.find_asset_data(a)
        if str(data.asset_class_path.asset_name) == "StaticMesh":
            mesh_path = a
            break
    if not mesh_path:
        unreal.log_error("CONTACT-CASING %s: no StaticMesh in %s (%s)" % (src_name, import_dir, listed))
        continue

    # Duplicate/rename to a stable path the game loads.
    if unreal.EditorAssetLibrary.does_asset_exist(final_path):
        unreal.EditorAssetLibrary.delete_asset(final_path)
    ok = unreal.EditorAssetLibrary.duplicate_asset(mesh_path, final_path)
    unreal.EditorAssetLibrary.save_asset(final_path)
    unreal.log("CONTACT-CASING %s -> %s (from %s, ok=%s)" % (src_name, final_path, mesh_path, ok))
