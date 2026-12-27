"""Builds the visible translucent water material /Game/Materials/M_ContactWater and /Game/Materials/MI_Water.

Run:  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -nopause -NoSplash -ExecutePythonScript="Tools/Editor/BuildWater.py"
"""
import os
import unreal

here = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(here, "BuildArt.py"), encoding="utf-8").read()
exec(compile(src[:src.index("if not unreal.EditorAssetLibrary.does_directory_exist")], "BuildArt.py", "exec"))

RIPPLE_NORMAL = """
// Dual-layer animated procedural water ripples in world space (XY in cm).
float2 p = WorldPos.xy * 0.018;
float t = Time;
float2 p1 = p * 1.0 + float2(t * 0.55, t * 0.31);
float2 p2 = p * 2.35 + float2(-t * 0.42, t * 0.67);
float2 p3 = p * 4.9 + float2(t * 0.28, -t * 0.51);

float dx =
    cos(p1.x * 1.7 + sin(p1.y * 1.3)) * 0.14 +
    cos(p2.x * 2.1 - p2.y * 1.6) * 0.08 +
    cos(p3.x * 3.1 + p3.y * 2.7) * 0.04;
float dy =
    cos(p1.y * 1.5 - cos(p1.x * 1.1)) * 0.14 +
    sin(p2.y * 1.9 + p2.x * 1.4) * 0.08 +
    sin(p3.y * 2.9 - p3.x * 2.3) * 0.04;

float3 n = normalize(float3(-dx, -dy, 1.0));
return n;
"""


def build_water():
    mat = new_material("M_ContactWater")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("tangent_space_normal", False)
    try:
        mat.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    except Exception as e:
        unreal.log_warning("CONTACT: could not set translucency lighting on M_ContactWater: %s" % e)

    shallow = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, -240)
    shallow.set_editor_property("parameter_name", "ShallowColor")
    shallow.set_editor_property("default_value", unreal.LinearColor(0.06, 0.24, 0.28, 1.0))

    deep = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, -60)
    deep.set_editor_property("parameter_name", "DeepColor")
    deep.set_editor_property("default_value", unreal.LinearColor(0.02, 0.09, 0.14, 1.0))

    fresnel = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -600, 140)
    fresnel.set_editor_property("exponent", 3.2)
    fresnel.set_editor_property("base_reflect_fraction", 0.06)

    col_lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -240, -140)
    mel.connect_material_expressions(shallow, "", col_lerp, "A")
    mel.connect_material_expressions(deep, "", col_lerp, "B")
    mel.connect_material_expressions(fresnel, "", col_lerp, "Alpha")

    op_lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -240, 120)
    op_min = scalar(mat, "OpacityMin", 0.62, -600, 260)
    op_max = scalar(mat, "OpacityMax", 0.92, -600, 340)
    mel.connect_material_expressions(op_min, "", op_lerp, "A")
    mel.connect_material_expressions(op_max, "", op_lerp, "B")
    mel.connect_material_expressions(fresnel, "", op_lerp, "Alpha")

    rough = scalar(mat, "Roughness", 0.06, -600, 440)
    spec = scalar(mat, "Specular", 0.85, -600, 520)

    wpos = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -850, 620)
    time_n = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -850, 740)
    nrm_custom = custom(mat, RIPPLE_NORMAL, ["WorldPos", "Time"], -450, 660, unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    mel.connect_material_expressions(wpos, "", nrm_custom, "WorldPos")
    mel.connect_material_expressions(time_n, "", nrm_custom, "Time")

    mel.connect_material_property(col_lerp, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(op_lerp, "", unreal.MaterialProperty.MP_OPACITY)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)
    mel.connect_material_property(nrm_custom, "", unreal.MaterialProperty.MP_NORMAL)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT: built M_ContactWater")

    mi_path = "/Game/Materials/MI_Water"
    if unreal.EditorAssetLibrary.does_asset_exist(mi_path):
        mi = unreal.load_asset(mi_path)
    else:
        mi = tools.create_asset("MI_Water", "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", mat)
    mel.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi)
    unreal.log("CONTACT: built MI_Water")


build_water()
