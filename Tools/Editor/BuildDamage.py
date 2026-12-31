"""Builds deferred-decal materials for ContactDamage: hole, scorch, and blood puddle.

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

BLOOD = """
// Organic blood blot: multi-lobe silhouette, dark wet core, thinner brighter rim, mottled surface.
float2 p = UV * 2.0 - 1.0;
float ang = atan2(p.y, p.x);
float edge = 0.62
  + 0.14 * sin(ang * 3.0 + 1.1)
  + 0.09 * sin(ang * 5.0 + 0.35)
  + 0.06 * sin(ang * 8.0 + 2.4)
  + 0.04 * sin(ang * 2.0 + 4.2)
  + 0.03 * sin(ang * 11.0 + 0.7);
float d = length(p);
float core = saturate((edge - d) / 0.28);
core = core * core * (3.0 - 2.0 * core);
// Satellite droplets baked into the blot so one decal is not a perfect disc.
float aDrop = 0.0;
{
  float2 q = p - float2(0.42, 0.18);
  float ed = 0.20 + 0.04 * sin(atan2(q.y, q.x) * 4.0);
  aDrop = max(aDrop, saturate((ed - length(q)) / 0.12));
}
{
  float2 q = p - float2(-0.38, 0.32);
  float ed = 0.16 + 0.03 * sin(atan2(q.y, q.x) * 5.0 + 1.0);
  aDrop = max(aDrop, saturate((ed - length(q)) / 0.10) * 0.85);
}
{
  float2 q = p - float2(0.12, -0.48);
  float ed = 0.14 + 0.035 * sin(atan2(q.y, q.x) * 3.0 + 2.0);
  aDrop = max(aDrop, saturate((ed - length(q)) / 0.09) * 0.75);
}
aDrop = aDrop * aDrop * (3.0 - 2.0 * aDrop);
float a = saturate(max(core, aDrop));
float t = saturate(d / max(edge, 0.05));
float3 deep = float3(0.16, 0.008, 0.012);
float3 mid  = float3(0.38, 0.018, 0.025);
float3 rim  = float3(0.52, 0.035, 0.038);
float3 col = lerp(deep, mid, smoothstep(0.0, 0.4, t));
col = lerp(col, rim, smoothstep(0.55, 0.98, t));
float mott = 0.82 + 0.18 * sin(p.x * 17.0 + ang * 2.0) * sin(p.y * 13.0 - ang);
col *= mott;
// Drops are slightly lighter (thinner film).
col = lerp(col, rim * 0.9, saturate(aDrop - core) * 0.5);
return float4(col, a * 0.94);
"""


def build_decal(name, code, roughness_val=0.92):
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
    rough = scalar(mat, "Roughness", roughness_val, -800, 200)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    for prop in ("used_with_deferred_decals",):
        try:
            mat.set_editor_property(prop, True)
        except Exception as e:
            unreal.log_warning("CONTACT: could not set %s: %s" % (prop, e))

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT: built %s" % name)


BLOOD_LINE = """
// Thin continuous wet blood ribbon/trickle along UV.x (UE deferred decals map local Z -> UV.x, local Y -> UV.y).
float y = UV.x;
float x = UV.y * 2.0 - 1.0;
float wobble = 0.08 * sin(y * 12.56637) + 0.04 * sin(y * 25.13274 + 1.3);
float halfW = 0.28 + 0.06 * sin(y * 6.28318 + 0.7);
float d = abs(x - wobble);
float across = saturate((halfW - d) / 0.14);
across = across * across * (3.0 - 2.0 * across);
// Softly taper only at the extreme ends so overlapping segments join into one unbroken line.
float endCap = smoothstep(0.0, 0.10, y) * smoothstep(1.0, 0.90, y);
float a = across * endCap;
float t = saturate(d / max(halfW, 0.05));
float3 deep = float3(0.14, 0.006, 0.010);
float3 mid  = float3(0.36, 0.016, 0.022);
float3 rim  = float3(0.50, 0.030, 0.034);
float3 col = lerp(deep, mid, smoothstep(0.0, 0.5, t));
col = lerp(col, rim, smoothstep(0.6, 1.0, t));
float mott = 0.86 + 0.14 * sin(y * 31.0 + x * 7.0);
return float4(col * mott, a * 0.95);
"""


build_decal("M_ContactDecalHole", HOLE, 0.92)
build_decal("M_ContactDecalScorch", SCORCH, 0.94)
build_decal("M_ContactDecalBlood", BLOOD, 0.14)
build_decal("M_ContactDecalBloodLine", BLOOD_LINE, 0.14)
