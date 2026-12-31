"""Prints the expression graph of the surface, object and terrain master materials."""
import unreal

mel = unreal.MaterialEditingLibrary
for path in ("/Game/Materials/M_ContactSurface", "/Game/Materials/M_ContactObject", "/Game/Materials/M_ContactTerrain", "/Game/Materials/M_Obj_Glass"):
    mat = unreal.load_asset(path)
    if not mat:
        unreal.log("GRAPH missing " + path)
        continue
    unreal.log("GRAPH === %s expressions=%d" % (path, mel.get_num_material_expressions(mat)))
    for e in mel.get_material_expressions(mat):
        desc = e.get_class().get_name()
        extra = ""
        for prop in ("parameter_name", "description", "code"):
            try:
                v = e.get_editor_property(prop)
                if prop == "code":
                    v = str(v).replace("\n", " | ")[:160]
                extra += " %s=%s" % (prop, v)
            except Exception:
                pass
        unreal.log("GRAPH   %s%s" % (desc, extra))
    for prop in ("blend_mode", "shading_model", "refraction_method", "translucency_lighting_mode"):
        try:
            unreal.log("GRAPH   prop %s=%s" % (prop, mat.get_editor_property(prop)))
        except Exception:
            pass
    for mp in (unreal.MaterialProperty.MP_BASE_COLOR, unreal.MaterialProperty.MP_NORMAL, unreal.MaterialProperty.MP_ROUGHNESS,
               unreal.MaterialProperty.MP_METALLIC, unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, unreal.MaterialProperty.MP_REFRACTION,
               unreal.MaterialProperty.MP_OPACITY, unreal.MaterialProperty.MP_PIXEL_DEPTH_OFFSET):
        try:
            node = mel.get_material_property_input_node(mat, mp)
            unreal.log("GRAPH   input %s <- %s" % (mp, node.get_class().get_name() if node else None))
        except Exception as ex:
            unreal.log("GRAPH   input %s error %s" % (mp, ex))
for t in ("/Game/Textures/T_Concrete_BC", "/Game/Textures/T_Concrete_N", "/Game/Characters/Soldier/SKM_Soldier/Textures/rig_basecolor", "/Game/Characters/Soldier/SKM_Soldier/Textures/rig_normal"):
    tex = unreal.load_asset(t)
    if tex:
        unreal.log("GRAPH tex %s %dx%d flipgreen=%s srgb=%s" % (t, tex.blueprint_get_size_x(), tex.blueprint_get_size_y(), tex.get_editor_property("flip_green_channel"), tex.get_editor_property("srgb")))
sol = unreal.load_asset("/Game/Characters/Soldier/SKM_Soldier/Materials/M_Soldier")
if sol:
    unreal.log("GRAPH soldier shading=%s" % sol.get_editor_property("shading_model"))
    for e in mel.get_material_expressions(sol):
        unreal.log("GRAPH   soldier %s" % e.get_class().get_name())
