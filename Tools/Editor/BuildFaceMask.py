"""Rebuilds /Game/Materials/M_FaceMask — the privacy face marker's material.

Opaque unlit (any colour) + FaceMarker.bRenderInMainPass=false → custom depth/stencil only, never a black
sphere in the colour picture. UE 5.8 Python does not expose allow_custom_depth_writes, so translucent
opacity-0 cannot be relied on for stencil writes.

Run:  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript="<abs>/Tools/Editor/BuildFaceMask.py"
"""
import unreal

mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
path = "/Game/Materials/M_FaceMask"

if unreal.EditorAssetLibrary.does_asset_exist(path):
    unreal.EditorAssetLibrary.delete_asset(path)

mat = tools.create_asset("M_FaceMask", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("two_sided", True)

zero = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 0)
zero.set_editor_property("r", 0.0)
mel.connect_material_property(zero, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

mel.recompile_material(mat)
unreal.EditorAssetLibrary.save_loaded_asset(mat)
unreal.log("CONTACT: built M_FaceMask (opaque; colour-hidden by bRenderInMainPass=false)")
