"""Import the 4K photoscanned surface maps (base colour, normal, ORM and height) over /Game/Textures/T_<Kind>_{BC,N,ORM,H}.

Sources are ExternalAssets/photoreal/surfaces/<Kind>/{BC,N,ORM,H}.jpg (Poly Haven and ambientCG, CC0).
The previous 2K sources are kept in ExternalAssets/photoreal/surfaces_2k_backup.

Run (editor closed):
  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=<absolute path>/Tools/Editor/ImportPhotoreal4K.py
"""
import os
import unreal

KINDS = [
    "Grass", "Soil", "Sand", "Gravel", "Concrete", "Asphalt", "Wood", "Metal",
    "Rock", "Snow", "Mud", "Plaster", "GunMetal", "Polymer", "Fabric", "Rubber",
]

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
src_root = os.path.join(project, "ExternalAssets", "photoreal", "surfaces")
tex_dir = "/Game/Textures"
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary

tasks = []
for kind in KINDS:
    for suffix in ("BC", "N", "ORM", "H"):
        src = os.path.join(src_root, kind, suffix + ".jpg")
        if not os.path.isfile(src):
            unreal.log_warning("CONTACT 4K: missing %s" % src)
            continue
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", src.replace("\\", "/"))
        task.set_editor_property("destination_path", tex_dir)
        task.set_editor_property("destination_name", "T_%s_%s" % (kind, suffix))
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("automated", True)
        task.set_editor_property("save", False)
        tasks.append((task, kind, suffix))

tools.import_asset_tasks([t[0] for t in tasks])

imported = 0
for task, kind, suffix in tasks:
    path = "%s/T_%s_%s" % (tex_dir, kind, suffix)
    tex = unreal.load_asset(path)
    if not tex:
        unreal.log_warning("CONTACT 4K: failed to load %s" % path)
        continue
    if suffix == "BC":
        tex.set_editor_property("srgb", True)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    elif suffix == "N":
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    elif suffix == "ORM":
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    else:
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    tex.set_editor_property("max_texture_size", 0)
    unreal.EditorAssetLibrary.save_loaded_asset(tex)
    imported += 1
    unreal.log("CONTACT 4K: %s %dx%d" % (path, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))

# Point every surface instance at its maps, including the new height map.
instances = ["MI_" + k for k in KINDS]
instances += ["MI_Obj_GunMetal", "MI_Obj_Polymer", "MI_Obj_Paint", "MI_Obj_Rubber", "MI_Obj_Fabric", "MI_Obj_Flag",
              "MI_Obj_Brick", "MI_Obj_Bark", "MI_Obj_Foliage", "MI_Obj_Conifer", "MI_Obj_Rock",
              "MI_Uniform_Body", "MI_Uniform_Torso"]
kind_for = {
    "MI_Obj_GunMetal": "GunMetal", "MI_Obj_Polymer": "Polymer", "MI_Obj_Paint": "Metal", "MI_Obj_Rubber": "Rubber",
    "MI_Obj_Fabric": "Fabric", "MI_Obj_Flag": "Fabric", "MI_Obj_Brick": "Plaster", "MI_Obj_Bark": "Wood",
    "MI_Obj_Foliage": "Grass", "MI_Obj_Conifer": "Grass", "MI_Obj_Rock": "Rock",
    "MI_Uniform_Body": "Fabric", "MI_Uniform_Torso": "Fabric",
}
for name in instances:
    mi = unreal.load_asset("/Game/Materials/" + name)
    if not mi:
        continue
    kind = kind_for.get(name, name[3:])
    for param, suffix in (("BaseTex", "BC"), ("NormalTex", "N"), ("ORMTex", "ORM"), ("HeightTex", "H")):
        tex = unreal.load_asset("%s/T_%s_%s" % (tex_dir, kind, suffix))
        if tex:
            mel.set_material_instance_texture_parameter_value(mi, param, tex)
    mel.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi)

unreal.log("CONTACT 4K: imported %d texture maps" % imported)
