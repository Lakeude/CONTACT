"""Import downloaded .glb models into /Game/Imported/<name>/.

Usage (run through the editor commandlet, see Tools/Assets/Import-Assets.ps1):
    -ExecutePythonScript=ImportModels.py with env CONTACT_IMPORT_LIST = comma-separated names (default: every glb in ExternalAssets/ue)
Each model ends up as /Game/Imported/<Name>/<assets...>. A summary line "CONTACT-IMPORT name -> n assets" is logged.
"""
import os
import unreal

PROJECT = unreal.SystemLibrary.get_project_directory()
GLB_DIR = os.path.join(PROJECT, "ExternalAssets", "ue")
wanted = os.environ.get("CONTACT_IMPORT_LIST", "")
names = [n.strip() for n in wanted.split(",") if n.strip()]
if not names:
    names = sorted(f[:-4] for f in os.listdir(GLB_DIR) if f.endswith(".glb"))

tools = unreal.AssetToolsHelpers.get_asset_tools()


def pascal(name):
    return "".join(p.capitalize() for p in name.replace("_", "-").split("-"))


for name in names:
    src = os.path.join(GLB_DIR, name + ".glb")
    if not os.path.exists(src):
        unreal.log_warning("CONTACT-IMPORT missing %s" % src)
        continue
    dest = "/Game/Imported/" + pascal(name)
    if os.environ.get("CONTACT_REIMPORT"):
        # Wipe first so same-named meshes (body, wheels) cannot keep a stale older import.
        if unreal.EditorAssetLibrary.does_directory_exist(dest):
            unreal.EditorAssetLibrary.delete_directory(dest)
            unreal.log("CONTACT-IMPORT wiped %s for reimport" % dest)
    elif unreal.EditorAssetLibrary.does_directory_exist(dest) and unreal.EditorAssetLibrary.list_assets(dest):
        unreal.log("CONTACT-IMPORT %s already imported" % name)
        continue
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", src)
    task.set_editor_property("destination_path", dest)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    try:
        tools.import_asset_tasks([task])
        out = task.get_editor_property("imported_object_paths")
        unreal.log("CONTACT-IMPORT %s -> %d assets: %s" % (name, len(out), ", ".join(str(o) for o in out)[:300]))
    except Exception as e:  # noqa
        unreal.log_error("CONTACT-IMPORT %s failed: %s" % (name, e))
    # include everything Interchange created beside it (textures, materials)
    listed = unreal.EditorAssetLibrary.list_assets(dest, recursive=True, include_folder=False)
    unreal.log("CONTACT-IMPORT %s contents: %d" % (name, len(listed)))
    for a in listed:
        unreal.log("CONTACT-IMPORT   %s" % a)
