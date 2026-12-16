import unreal
m = unreal.load_asset("/MoverExamples/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple")
for i, mat in enumerate(m.materials):
    unreal.log("CONTACT-MANNY slot %d name=%s mat=%s" % (i, mat.material_slot_name, mat.material_interface.get_path_name() if mat.material_interface else None))
