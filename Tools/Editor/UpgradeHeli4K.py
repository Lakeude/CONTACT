import os, unreal
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
proj = unreal.SystemLibrary.get_project_directory()
for folder, slug in [("UtilityHelicopter", "utility-helicopter"), ("LightHelicopter", "light-helicopter")]:
    src_dir = os.path.join(proj, "ExternalAssets", "veh_4k", "imported", slug)
    dest = f"/Game/Imported/{folder}/{slug}/Textures"
    for f in sorted(os.listdir(src_dir)):
        if not f.endswith(".png") or not f.startswith(slug + "_tex"):
            continue
        name = f[:-4]
        is_n = name.endswith("_normal")
        srgb = name.endswith("_diffuse")
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", os.path.join(src_dir, f))
        task.set_editor_property("destination_path", dest)
        task.set_editor_property("destination_name", name)
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("replace_existing_settings", False)
        task.set_editor_property("save", False)
        tools.import_asset_tasks([task])
        tex = eal.load_asset(f"{dest}/{name}")
        if tex and isinstance(tex, unreal.Texture2D):
            tex.set_editor_property("srgb", bool(srgb))
            if is_n:
                tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property("max_texture_size", 4096)
            tex.set_editor_property("lod_bias", 0)
            tex.set_editor_property("never_stream", False)
            eal.save_loaded_asset(tex)
            unreal.log(f"CONTACT-HELI4K {slug}/{name} -> {tex.blueprint_get_size_x()}x{tex.blueprint_get_size_y()} (sRGB={srgb}, N={is_n})")
unreal.log("CONTACT-HELI4K DONE!")
