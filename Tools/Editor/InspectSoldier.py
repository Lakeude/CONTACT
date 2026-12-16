import unreal
eal = unreal.EditorAssetLibrary
for a in eal.list_assets("/Game/Characters/Soldier", recursive=True, include_folder=False):
    o = eal.load_asset(a)
    extra = ""
    if isinstance(o, unreal.Texture2D):
        extra = "%dx%d srgb=%s comp=%s" % (o.blueprint_get_size_x(), o.blueprint_get_size_y(), o.get_editor_property("srgb"), o.get_editor_property("compression_settings"))
    unreal.log("SOLDIERINSPECT %s %s %s" % (a, o.get_class().get_name(), extra))
mesh = eal.load_asset("/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier")
for s in mesh.get_editor_property("materials"):
    unreal.log("SOLDIERINSPECT slot %s %s" % (s.get_editor_property("material_slot_name"), s.get_editor_property("material_interface")))
mat = eal.load_asset("/Game/Characters/Soldier/SKM_Soldier/Materials/M_Soldier")
for e in unreal.MaterialEditingLibrary.get_used_textures(mat) if hasattr(unreal.MaterialEditingLibrary, "get_used_textures") else []:
    unreal.log("SOLDIERINSPECT mat uses %s" % e.get_name())
unreal.log("SOLDIERINSPECT mat expressions %d" % unreal.MaterialEditingLibrary.get_num_material_expressions(mat))
