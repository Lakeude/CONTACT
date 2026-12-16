"""Imports the Grab3D rigged soldier (CC0) as a skeletal mesh and builds its material.

Run through the editor commandlet:
    UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=Tools/Editor/ImportSoldier.py

Inputs (made by ExternalAssets/tools/decimate_skinned.mjs + fix_skinned_units.mjs, see Docs/ASSETS.md):
    ExternalAssets/soldier/soldier_50000_cm.glb       the body (50k triangles)
    ExternalAssets/soldier/uniform_mask.png           1 where the cloth takes a country's colour, 0 on skin
Outputs under /Game/Characters/Soldier: SKM_Soldier, SK_Soldier_Skeleton, M_Soldier, T_Soldier_*.
"""
import os
import unreal

PROJECT = unreal.SystemLibrary.get_project_directory()
SRC = os.path.join(PROJECT, "ExternalAssets", "soldier")
DEST = "/Game/Characters/Soldier"
RAW = DEST + "/Raw"
mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("SOLDIERIMPORT " + msg)


def import_file(path, dest):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", path)
    task.set_editor_property("destination_path", dest)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    return [str(p) for p in task.get_editor_property("imported_object_paths")]


if eal.does_directory_exist(DEST):
    eal.delete_directory(DEST)

# ---- the body ------------------------------------------------------------------------------------------------
import_file(os.path.join(SRC, "SKM_Soldier.glb"), DEST)
found = {}
for a in eal.list_assets(DEST, recursive=True, include_folder=False):
    found[a.split("/")[-1].split(".")[0]] = a.split(".")[0]
log("assets: %s" % sorted(found.items()))
mesh_path = found["SKM_Soldier"]
tex_base, tex_orm, tex_nrm = found["rig_basecolor"], found["rig_metallic-rig_roughness"], found["rig_normal"]
# the animations that came with the file are not used (the pose comes from the mannequin's, retargeted at run time)
for n in list(found):
    if n.startswith("SKM_Soldier") and (n.endswith("run") or n.endswith("walk")):
        eal.delete_asset(found[n])

# ---- the cloth mask ------------------------------------------------------------------------------------------
res = import_file(os.path.join(SRC, "T_Soldier_UniformMask.png"), DEST + "/SKM_Soldier/Textures")
mask_path = res[0].split(".")[0]
tex = eal.load_asset(mask_path)
tex.set_editor_property("srgb", False)
tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)

for p, srgb, comp in ((tex_orm, False, unreal.TextureCompressionSettings.TC_MASKS), (tex_nrm, False, unreal.TextureCompressionSettings.TC_NORMALMAP)):
    t = eal.load_asset(p)
    t.set_editor_property("srgb", srgb)
    t.set_editor_property("compression_settings", comp)
# ---- the material --------------------------------------------------------------------------------------------
mat_path = DEST + "/M_Soldier"
mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Soldier", DEST + "/SKM_Soldier/Materials", unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("two_sided", True)
mat.set_editor_property("used_with_skeletal_mesh", True)   # without this a skinned mesh draws the grey default material

def tex_node(path, x, y, normal=False, masks=False):
    n = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
    n.set_editor_property("texture", eal.load_asset(path))
    if normal:
        n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    elif masks:
        n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    else:
        n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    return n

def vec_param(name, color, x, y):
    n = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", color)
    return n

def scalar_param(name, value, x, y):
    n = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", value)
    return n

def op(cls, x, y):
    return mel.create_material_expression(mat, cls, x, y)

base = tex_node(tex_base, -1200, -300)
orm = tex_node(tex_orm, -1200, 100, masks=True)
nrm = tex_node(tex_nrm, -1200, 400, normal=True)
mask = tex_node(mask_path, -1200, 700, masks=True)
tint = vec_param("Tint", unreal.LinearColor(1, 1, 1, 1), -1200, -600)
strength = scalar_param("TintStrength", 0.6, -1200, -450)

# Tint scaled to unit luminance, so a country's colour changes the hue of the camouflage but not its brightness.
luma = op(unreal.MaterialExpressionDotProduct, -950, -600)
mel.connect_material_expressions(tint, "", luma, "A")
lw = op(unreal.MaterialExpressionConstant3Vector, -1100, -520)
lw.set_editor_property("constant", unreal.LinearColor(0.3, 0.59, 0.11, 1))
mel.connect_material_expressions(lw, "", luma, "B")
safe = op(unreal.MaterialExpressionMax, -800, -600)
mel.connect_material_expressions(luma, "", safe, "A")
safe.set_editor_property("const_b", 0.02)
unit = op(unreal.MaterialExpressionDivide, -650, -600)
mel.connect_material_expressions(tint, "", unit, "A")
mel.connect_material_expressions(safe, "", unit, "B")
# amount = TintStrength * mask
amount = op(unreal.MaterialExpressionMultiply, -650, -450)
mel.connect_material_expressions(strength, "", amount, "A")
mel.connect_material_expressions(mask, "R", amount, "B")
factor = op(unreal.MaterialExpressionLinearInterpolate, -450, -520)
one = op(unreal.MaterialExpressionConstant3Vector, -650, -300)
one.set_editor_property("constant", unreal.LinearColor(1, 1, 1, 1))
mel.connect_material_expressions(one, "", factor, "A")
mel.connect_material_expressions(unit, "", factor, "B")
mel.connect_material_expressions(amount, "", factor, "Alpha")
albedo = op(unreal.MaterialExpressionMultiply, -250, -300)
mel.connect_material_expressions(base, "RGB", albedo, "A")
mel.connect_material_expressions(factor, "", albedo, "B")

mel.connect_material_property(albedo, "", unreal.MaterialProperty.MP_BASE_COLOR)
mel.connect_material_property(nrm, "", unreal.MaterialProperty.MP_NORMAL)
mel.connect_material_property(orm, "G", unreal.MaterialProperty.MP_ROUGHNESS)
mel.connect_material_property(orm, "B", unreal.MaterialProperty.MP_METALLIC)
# First-person hands: the same material with an opacity mask that keeps only what is near the two wrists (parameters WristL / WristR, in world
# space, and ClipRadius in cm). The base material is opaque, which ignores the mask; MI_SoldierHands below overrides the blend mode to masked.
wp = op(unreal.MaterialExpressionWorldPosition, -950, 900)
wl = vec_param("WristL", unreal.LinearColor(0, 0, -100000, 1), -950, 1050)
wr = vec_param("WristR", unreal.LinearColor(0, 0, -100000, 1), -950, 1200)
rad = scalar_param("ClipRadius", 100000.0, -950, 1350)
dl = op(unreal.MaterialExpressionDistance, -700, 950)
mel.connect_material_expressions(wp, "", dl, "A")
mel.connect_material_expressions(wl, "", dl, "B")
dr = op(unreal.MaterialExpressionDistance, -700, 1100)
mel.connect_material_expressions(wp, "", dr, "A")
mel.connect_material_expressions(wr, "", dr, "B")
dmin = op(unreal.MaterialExpressionMin, -500, 1000)
mel.connect_material_expressions(dl, "", dmin, "A")
mel.connect_material_expressions(dr, "", dmin, "B")
inside = op(unreal.MaterialExpressionSubtract, -330, 1050)
mel.connect_material_expressions(rad, "", inside, "A")
mel.connect_material_expressions(dmin, "", inside, "B")
gain = op(unreal.MaterialExpressionMultiply, -180, 1050)
mel.connect_material_expressions(inside, "", gain, "A")
gain.set_editor_property("const_b", 2.0)
clipv = op(unreal.MaterialExpressionSaturate, -30, 1050)
mel.connect_material_expressions(gain, "", clipv, "")
mel.connect_material_property(clipv, "", unreal.MaterialProperty.MP_OPACITY_MASK)
mel.recompile_material(mat)
eal.save_loaded_asset(mat)

hands = unreal.AssetToolsHelpers.get_asset_tools().create_asset("MI_SoldierHands", DEST + "/SKM_Soldier/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
hands.set_editor_property("parent", mat)
bpo = hands.get_editor_property("base_property_overrides")
bpo.set_editor_property("override_blend_mode", True)
bpo.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
hands.set_editor_property("base_property_overrides", bpo)
mel.set_material_instance_scalar_parameter_value(hands, "ClipRadius", 30.0)
mel.update_material_instance(hands)
eal.save_loaded_asset(hands)

# ---- put it on the mesh --------------------------------------------------------------------------------------
mesh = eal.load_asset(mesh_path)
slots = mesh.get_editor_property("materials")
for i in range(len(slots)):
    slots[i].set_editor_property("material_interface", mat)
mesh.set_editor_property("materials", slots)
b = mesh.get_bounds()
log("mesh %s bounds origin=%s extent=%s slots=%d" % (mesh_path, b.origin, b.box_extent, len(slots)))
eal.save_loaded_asset(mesh)
if False:
    for a in eal.list_assets(RAW, recursive=True, include_folder=False):
        log("left in Raw: %s" % a)
    eal.delete_directory(RAW)
for a in eal.list_assets(DEST, recursive=True, include_folder=False):
    eal.save_asset(a, only_if_is_dirty=False)
    log("asset %s" % a)



