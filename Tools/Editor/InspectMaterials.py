import unreal
for p in ("/Game/Imported/SilverBirch/silver-birch/StaticMeshes/leaves", "/Game/Imported/ScotsPine/scots-pine/StaticMeshes/needles"):
    m = unreal.EditorAssetLibrary.load_asset(p)
    for i in range(m.get_num_sections(0)):
        mat = m.get_material(i)
        unreal.log("CONTACT-MAT %s sec %d -> %s (%s) nanite=%s" % (m.get_name(), i, mat.get_path_name() if mat else None, mat.get_class().get_name() if mat else None, m.get_editor_property("nanite_settings").get_editor_property("enabled")))
        if mat and isinstance(mat, unreal.MaterialInstanceConstant):
            par = mat.get_editor_property("parent")
            unreal.log("CONTACT-MAT   parent=%s blend=%s" % (par.get_path_name(), par.get_editor_property("blend_mode") if isinstance(par, unreal.Material) else "?"))
            for t in mat.get_editor_property("texture_parameter_values"):
                tex = t.get_editor_property("parameter_value")
                unreal.log("CONTACT-MAT   tex %s=%s" % (t.get_editor_property("parameter_info").get_editor_property("name"), tex.get_path_name() if tex else None))
