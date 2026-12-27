"""Limits how wide distant rain streaks are drawn in M_ContactPrecip, editing the material in place."""
import unreal

mel = unreal.MaterialEditingLibrary
rain = unreal.load_asset("/Game/Materials/M_ContactPrecip")
changed = 0
for e in mel.get_material_expressions(rain):
    if isinstance(e, unreal.MaterialExpressionCustom):
        c = e.get_editor_property("code")
        if "lerp(2.2, 1.0e6, Flutter)" in c:
            e.set_editor_property("code", c.replace("lerp(2.2, 1.0e6, Flutter)", "lerp(1.15, 1.0e6, Flutter)"))
            changed += 1
if changed:
    mel.recompile_material(rain)
    unreal.EditorAssetLibrary.save_loaded_asset(rain)
unreal.log("CONTACT rain: width expressions changed: %d" % changed)
