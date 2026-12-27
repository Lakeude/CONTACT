"""Re-import utility-helicopter (new 4K helijah UH-60 Black Hawk) and all 24 native 4K Poly Haven
interior furniture GLBs into /Game/Imported/Interiors/<Slug>/, forcing MaxTextureSize=4096 and LODBias=0
on every imported Texture2D so no asset is mip-capped below 4K.
"""
import json
import os
import unreal

PROJECT = unreal.SystemLibrary.get_project_directory()
tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary


def enforce_4k_textures(folder):
    count = 0
    for a in eal.list_assets(folder, recursive=True, include_folder=False):
        obj = eal.load_asset(a)
        if isinstance(obj, unreal.Texture2D):
            obj.set_editor_property("max_texture_size", 4096)
            obj.set_editor_property("lod_bias", 0)
            obj.set_editor_property("never_stream", False)
            eal.save_loaded_asset(obj, only_if_is_dirty=False)
            count += 1
    return count


def import_glb(src, dest, wipe=True):
    if wipe and eal.does_directory_exist(dest):
        eal.delete_directory(dest)
    t = unreal.AssetImportTask()
    t.set_editor_property("filename", src)
    t.set_editor_property("destination_path", dest)
    t.set_editor_property("automated", True)
    t.set_editor_property("replace_existing", True)
    t.set_editor_property("save", True)
    tools.import_asset_tasks([t])


# 1. Re-import utility-helicopter (helijah 4K PBR UH-60 Black Hawk)
heli_src = os.path.join(PROJECT, "ExternalAssets", "ue", "utility-helicopter.glb")
heli_dest = "/Game/Imported/UtilityHelicopter"
if os.path.exists(heli_src):
    import_glb(heli_src, heli_dest, wipe=True)
    nt = enforce_4k_textures(heli_dest)
    unreal.log("CONTACT-INT-IMPORT utility-helicopter -> %d assets (%d textures pinned to 4K)" % (
        len(eal.list_assets(heli_dest, recursive=True, include_folder=False)), nt))

# 2. Re-import all 24 native 4K Poly Haven CC0 interior furniture GLBs
glb_dir = os.path.join(PROJECT, "ExternalAssets", "interior_models")
manifest = {}
for fname in sorted(os.listdir(glb_dir)):
    if not fname.endswith(".glb") or not fname.startswith("SM_Int_"):
        continue
    slug = fname[len("SM_Int_"):-4]
    src = os.path.join(glb_dir, fname)
    dest = "/Game/Imported/Interiors/" + slug
    try:
        import_glb(src, dest, wipe=True)
    except Exception as e:
        unreal.log_error("CONTACT-INT-IMPORT %s failed: %s" % (slug, e))
        continue

    nt = enforce_4k_textures(dest)
    mesh_obj = None
    for a in eal.list_assets(dest, recursive=True, include_folder=False):
        obj = eal.load_asset(a)
        if isinstance(obj, unreal.StaticMesh):
            mesh_obj = obj
            break
    if mesh_obj:
        bb = mesh_obj.get_bounding_box()
        sz = bb.max - bb.min
        manifest[slug] = {
            "path": mesh_obj.get_path_name(),
            "size": [round(sz.x, 2), round(sz.y, 2), round(sz.z, 2)],
        }
        unreal.log("CONTACT-INT-IMPORT OK %s (%d 4K tex) size=[%.1f, %.1f, %.1f]" % (slug, nt, sz.x, sz.y, sz.z))

out_json = os.path.join(PROJECT, "Content", "Models", "interior_props.json")
with open(out_json, "w") as f:
    json.dump(manifest, f, indent=2)
unreal.log("CONTACT-INT-IMPORT DONE: %d/24 4K meshes saved." % len(manifest))
