"""Builds the two particle materials used by ContactFx (dust, smoke, fire, flashes, sparks): M_ContactParticle (alpha blended) and M_ContactParticleAdd (additive).

Run:  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript="Tools/Editor/BuildFx.py"
Re-runnable. Both are unlit, soft-edged sprites coloured per instance: PerInstanceCustomData 0..3 = red, green, blue, opacity.
Scalar parameter "Brightness" scales the colour (the C++ side dims smoke and dust with the daylight so they do not glow at night).
"""
import os
import unreal

here = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(here, "BuildArt.py"), encoding="utf-8").read()
exec(compile(src[:src.index("if not unreal.EditorAssetLibrary.does_directory_exist")], "BuildArt.py", "exec"))

SOFT = """
float2 p = UV * 2.0 - 1.0;
float d = length(p);
float a = saturate(1.0 - d);
a = a * a * (3.0 - 2.0 * a);
float ang = atan2(p.y, p.x) + Rnd * 6.2831853;
float rag = 0.80 + 0.20 * sin(ang * 3.0 + Rnd * 17.0) * sin(ang * 5.0 + Rnd * 5.0);
return saturate(a * rag * 1.12) * Alpha;
"""


def build_particle(name, additive):
    mat = new_material(name)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE if additive else unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    for prop, value in (("used_with_instanced_static_meshes", True),):
        try:
            mat.set_editor_property(prop, value)
        except Exception as e:
            unreal.log_warning("CONTACT: could not set %s: %s" % (prop, e))

    def custom_data(i, y):
        n = mel.create_material_expression(mat, unreal.MaterialExpressionPerInstanceCustomData, -900, y)
        n.set_editor_property("data_index", i)
        return n

    d = [custom_data(i, -300 + i * 100) for i in range(4)]
    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -900, 200)
    rnd = mel.create_material_expression(mat, unreal.MaterialExpressionPerInstanceRandom, -900, 320)
    bright = scalar(mat, "Brightness", 1.0, -900, 440)

    soft = custom(mat, SOFT, ["UV", "Rnd", "Alpha"], -500, 200, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    mel.connect_material_expressions(uv, "", soft, "UV")
    mel.connect_material_expressions(rnd, "", soft, "Rnd")
    mel.connect_material_expressions(d[3], "", soft, "Alpha")

    colour = custom(mat, "return float3(R, G, B) * Bright;", ["R", "G", "B", "Bright"], -500, -100)
    for src_node, nm in ((d[0], "R"), (d[1], "G"), (d[2], "B"), (bright, "Bright")):
        mel.connect_material_expressions(src_node, "", colour, nm)

    if additive:
        # Additive: the colour is multiplied by the soft shape and goes straight to emissive (opacity is not used).
        glow = custom(mat, "return C * S;", ["C", "S"], -200, 0)
        mel.connect_material_expressions(colour, "", glow, "C")
        mel.connect_material_expressions(soft, "", glow, "S")
        mel.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    else:
        mel.connect_material_property(colour, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        mel.connect_material_property(soft, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT: built %s" % name)


build_particle("M_ContactParticle", False)
build_particle("M_ContactParticleAdd", True)
