"""Updates the chest-camera post material and the rain material in place.

M_ContactRecordingPost gains the soft edges of a wide action-camera lens.
M_ContactPrecip keeps distant rain streaks thin.
Existing assets are edited rather than recreated so references stay valid.

Run (editor closed):
  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=<absolute path>/Tools/Editor/UpgradeCameraAndRain.py
"""
import unreal

mel = unreal.MaterialEditingLibrary


def custom_by_description(mat, description):
    for e in mel.get_material_expressions(mat):
        if isinstance(e, unreal.MaterialExpressionCustom):
            if str(e.get_editor_property("description")) == description:
                return e
    return None


post = unreal.load_asset("/Game/Camera/M_ContactRecordingPost")
node = custom_by_description(post, "ContactRecordingPipeline")
code = node.get_editor_property("code")
marker = "// optical vignette"
soft = r"""// lens edge softness: a wide action-camera lens is slightly softer toward the corners of the frame
{
    float edge = smoothstep(0.45, 1.0, rr) * EdgeSoftness;
    if (edge > 0.001)
    {
        float2 r = inv14 * (1.0 + 2.5 * edge);
        float3 soft3 = 0.25 * (SceneTextureLookup(suv + float2( r.x,  r.y), 14, true).rgb + SceneTextureLookup(suv + float2(-r.x,  r.y), 14, true).rgb
                             + SceneTextureLookup(suv + float2( r.x, -r.y), 14, true).rgb + SceneTextureLookup(suv + float2(-r.x, -r.y), 14, true).rgb);
        col = lerp(col, soft3, edge * 0.55);
    }
}

"""
if "EdgeSoftness" not in code:
    # rr is computed by the vignette block, so place the softness after the vignette calculation of rr.
    vig = "float rr = sqrt(r2 / rmax2);\ncol *= 1.0 - Vignette * smoothstep(0.35, 1.05, rr);"
    if vig not in code:
        raise RuntimeError("vignette block not found")
    code = code.replace(vig, vig + "\n\n" + soft)
    inputs = list(node.get_editor_property("inputs"))
    ci = unreal.CustomInput()
    ci.set_editor_property("input_name", "EdgeSoftness")
    inputs.append(ci)
    node.set_editor_property("inputs", inputs)
    p = mel.create_material_expression(post, unreal.MaterialExpressionScalarParameter, -700, -1020)
    p.set_editor_property("parameter_name", "EdgeSoftness")
    p.set_editor_property("default_value", 0.6)
    mel.connect_material_expressions(p, "", node, "EdgeSoftness")
    node.set_editor_property("code", code)
    mel.recompile_material(post)
    unreal.EditorAssetLibrary.save_loaded_asset(post)
    unreal.log("CONTACT camera: edge softness added to M_ContactRecordingPost")
else:
    unreal.log("CONTACT camera: edge softness already present")

rain = unreal.load_asset("/Game/Materials/M_ContactPrecip")
changed = 0
for e in mel.get_material_expressions(rain):
    if isinstance(e, unreal.MaterialExpressionCustom):
        c = e.get_editor_property("code")
        old = "float s = max(lerp(1.0, 0.0, Flutter), dist * 0.0042 / max(MeshW, 0.01));"
        new = "float s = max(lerp(1.0, 0.0, Flutter), min(dist * 0.0042 / max(MeshW, 0.01), lerp(2.2, 1.0e6, Flutter)));"
        if old in c:
            e.set_editor_property("code", c.replace(old, new))
            changed += 1
if changed:
    mel.recompile_material(rain)
    unreal.EditorAssetLibrary.save_loaded_asset(rain)
unreal.log("CONTACT camera: rain width expressions changed: %d" % changed)
