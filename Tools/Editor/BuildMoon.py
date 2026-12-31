"""Imports NASA's 4096 x 2048 LROC moon colour map and builds the unlit moon material.

Source: NASA Scientific Visualization Studio, CGI Moon Kit (https://svs.gsfc.nasa.gov/4720), public domain.
Run (editor closed):
  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=Tools/Editor/BuildMoon.py
"""
import os
import unreal

project = unreal.Paths.project_dir()
src = os.path.join(project, "ExternalAssets", "Moon", "T_Moon_4K.png")
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary

task = unreal.AssetImportTask()
task.set_editor_property("filename", src.replace("\\", "/"))
task.set_editor_property("destination_path", "/Game/Textures")
task.set_editor_property("destination_name", "T_Moon_4K")
task.set_editor_property("replace_existing", True)
task.set_editor_property("automated", True)
task.set_editor_property("save", True)
tools.import_asset_tasks([task])

tex = unreal.load_asset("/Game/Textures/T_Moon_4K")
tex.set_editor_property("srgb", True)
tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_SKYBOX)
tex.set_editor_property("never_stream", True)
eal.save_loaded_asset(tex)
print("MOON texture", tex.blueprint_get_size_x(), "x", tex.blueprint_get_size_y())

path = "/Game/Materials/M_ContactMoon"
if eal.does_asset_exist(path):
    mat = eal.load_asset(path)
    mel.delete_all_material_expressions(mat)
else:
    mat = tools.create_asset("M_ContactMoon", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())

mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("two_sided", False)

sample = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -700, 0)
sample.set_editor_property("texture", tex)
sample.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

bright = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -700, 250)
bright.set_editor_property("parameter_name", "Brightness")
bright.set_editor_property("default_value", 1.0)

# Phase: the side of the disc facing the sun is lit. SunDir points from the moon toward the sun.
normal = mel.create_material_expression(mat, unreal.MaterialExpressionPixelNormalWS, -700, 420)
sun = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -700, 560)
sun.set_editor_property("parameter_name", "SunDir")
sun.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 1.0, 0.0))

dot = mel.create_material_expression(mat, unreal.MaterialExpressionDotProduct, -450, 480)
mel.connect_material_expressions(normal, "", dot, "A")
mel.connect_material_expressions(sun, "", dot, "B")

lit = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -280, 480)
lit.set_editor_property("const_min", -0.06)
lit.set_editor_property("const_max", 0.12)
mel.connect_material_expressions(dot, "", lit, "Value")

# A little earthshine keeps the dark part of the disc faintly visible.
earth = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -280, 650)
earth.set_editor_property("r", 0.025)
phase = mel.create_material_expression(mat, unreal.MaterialExpressionMax, -120, 520)
mel.connect_material_expressions(lit, "", phase, "A")
mel.connect_material_expressions(earth, "", phase, "B")

# Stretch the contrast of the lunar map so the maria and craters stay visible after night exposure.
contrast = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -700, 120)
contrast.set_editor_property("r", 1.8)
half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -700, 180)
half.set_editor_property("r", 0.42)
sub = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -560, 40)
mel.connect_material_expressions(sample, "RGB", sub, "A")
mel.connect_material_expressions(half, "", sub, "B")
mulc = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -460, 40)
mel.connect_material_expressions(sub, "", mulc, "A")
mel.connect_material_expressions(contrast, "", mulc, "B")
addc = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -380, 40)
mel.connect_material_expressions(mulc, "", addc, "A")
mel.connect_material_expressions(half, "", addc, "B")
sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -320, 40)
mel.connect_material_expressions(addc, "", sat, "")

m1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -250, 80)
mel.connect_material_expressions(sat, "", m1, "A")
mel.connect_material_expressions(bright, "", m1, "B")

m2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -40, 150)
mel.connect_material_expressions(m1, "", m2, "A")
mel.connect_material_expressions(phase, "", m2, "B")

# The moon is drawn as a full moon, so the whole face shows the lunar map.
mel.connect_material_property(m1, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
mat.set_editor_property("two_sided", True)
mel.recompile_material(mat)
eal.save_loaded_asset(mat)
print("MOON material ready")
