"""Builds deferred-decal materials for ContactDamage: M_ContactDecalHole (bullet) and M_ContactDecalScorch (blast).

Run:  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript="Tools/Editor/BuildDamage.py"
"""
import os
import unreal

here = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(here, "BuildArt.py"), encoding="utf-8").read()
exec(compile(src[:src.index("if not unreal.EditorAssetLibrary.does_directory_exist")], "BuildArt.py", "exec"))

HOLE = """
float2 p = UV * 2.0 - 1.0;
float d = length(p);
float rim = saturate(1.0 - abs(d - 0.55) * 6.0);
float core = saturate(1.0 - d * 1.35);
core = core * core;
float a = saturate(core * 0.95 + rim * 0.55);
float ang = atan2(p.y, p.x);
float ragged = 0.82 + 0.18 * sin(ang * 5.0 + 1.7) * sin(ang * 3.0);
a *= saturate((0.92 - d) / 0.92) * ragged;
float3 col = lerp(float3(0.02, 0.02, 0.02), float3(0.12, 0.08, 0.05), rim * 0.5);
return float4(col, a);
"""

SCORCH = """
float2 p = UV * 2.0 - 1.0;
float d = length(p);
float a = saturate(1.0 - d);
a = a * a * (3.0 - 2.0 * a);
float ang = atan2(p.y, p.x);
float rag = 0.75 + 0.25 * sin(ang * 4.0) * sin(ang * 7.0 + 2.1);
a *= rag;
float3 col = lerp(float3(0.04, 0.035, 0.03), float3(0.18, 0.09, 0.03), saturate(1.0 - d * 1.4));
col = lerp(col, float3(0.01, 0.01, 0.01), saturate(1.0 - d * 2.2));
return float4(col, a * 0.92);
"""


def build_decal(name, code):
    mat = new_material(name)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -800, 0)
    custom_n = custom(mat, code, ["UV"], -400, 0, unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    mel.connect_material_expressions(uv, "", custom_n, "UV")

    mask_rgb = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -100, -80)
    mask_rgb.set_editor_property("r", True)
    mask_rgb.set_editor_property("g", True)
    mask_rgb.set_editor_property("b", True)
    mask_rgb.set_editor_property("a", False)
    mel.connect_material_expressions(custom_n, "", mask_rgb, "")

    mask_a = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -100, 80)
    mask_a.set_editor_property("r", False)
    mask_a.set_editor_property("g", False)
    mask_a.set_editor_property("b", False)
    mask_a.set_editor_property("a", True)
    mel.connect_material_expressions(custom_n, "", mask_a, "")

    mel.connect_material_property(mask_rgb, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(mask_a, "", unreal.MaterialProperty.MP_OPACITY)
    # Darken roughness so holes look burnt into the surface.
    rough = scalar(mat, "Roughness", 0.92, -800, 200)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    for prop in ("used_with_deferred_decals",):
        try:
            mat.set_editor_property(prop, True)
        except Exception as e:
            unreal.log_warning("CONTACT: could not set %s: %s" % (prop, e))

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT: built %s" % name)


build_decal("M_ContactDecalHole", HOLE)
build_decal("M_ContactDecalScorch", SCORCH)
