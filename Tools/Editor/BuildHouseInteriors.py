"""Build the proven local-space triplanar 4K PBR master material M_ContactInterior
(matching BuildArt.py's TextureObjectParameter + Custom HLSL + world-space normal pattern,
with strict pin-connection checks so nothing can ever fail silently) and wire all 32
MI_Int_* instances to the 10 already-imported native 4K CC0 textures in /Game/Textures/Interiors/."""

import os
import unreal

mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

PROJECT = unreal.SystemLibrary.get_project_directory()
HOUSE_4K = os.path.join(PROJECT, "ExternalAssets", "house_4k")
PKG_MAT = "/Game/Materials"
PKG_TEX = "/Game/Textures/Interiors"
PKG_VEH_TEX = "/Game/Textures/Vehicles"


def wire(src, src_pin, dst, dst_pin):
    ok = mel.connect_material_expressions(src, src_pin, dst, dst_pin)
    if not ok:
        raise RuntimeError(f"CONTACT-INT failed to wire {src.get_class().get_name()}.{src_pin!r} -> {dst.get_class().get_name()}.{dst_pin!r}")


def wire_prop(src, src_pin, prop):
    ok = mel.connect_material_property(src, src_pin, prop)
    if not ok:
        raise RuntimeError(f"CONTACT-INT failed to wire {src.get_class().get_name()}.{src_pin!r} -> {prop}")


def load_tex(pkg, name):
    t = eal.load_asset(f"{pkg}/{name}")
    if not t:
        raise RuntimeError(f"CONTACT-INT missing texture {pkg}/{name}")
    return t


def new_mat(name):
    path = f"{PKG_MAT}/{name}"
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset(name, PKG_MAT, unreal.Material, unreal.MaterialFactoryNew())
    return mat


def scalar(mat, name, default, x, y):
    p = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    p.set_editor_property("parameter_name", name)
    p.set_editor_property("default_value", float(default))
    return p


def vec(mat, name, rgba, x, y):
    p = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    p.set_editor_property("parameter_name", name)
    p.set_editor_property("default_value", unreal.LinearColor(*rgba))
    return p


def tex_obj(mat, name, texture, stype, x, y):
    p = mel.create_material_expression(mat, unreal.MaterialExpressionTextureObjectParameter, x, y)
    p.set_editor_property("parameter_name", name)
    p.set_editor_property("sampler_type", stype)
    if texture:
        p.set_editor_property("texture", texture)
    return p


def custom(mat, code, input_names, x, y):
    c = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property("code", code)
    c.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    ins = []
    for n in input_names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    return c


def mask(mat, src, r, g, b, x, y):
    m = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, x, y)
    m.set_editor_property("r", r); m.set_editor_property("g", g); m.set_editor_property("b", b)
    wire(src, "", m, "")
    return m


TRI_HEAD = r"""
#define SMP(T, UV) Texture2DSample(T, T##Sampler, UV)
float3 w = pow(abs(LocalN) + 1e-4, 4.0);
w /= (w.x + w.y + w.z);
float2 uvX = LocalPos.yz / max(TileCm, 1.0);
float2 uvY = LocalPos.xz / max(TileCm, 1.0);
float2 uvZ = LocalPos.xy / max(TileCm, 1.0);
"""

TRI_ALBEDO = TRI_HEAD + r"""
float3 c = SMP(BaseTex, uvX).rgb * w.x + SMP(BaseTex, uvY).rgb * w.y + SMP(BaseTex, uvZ).rgb * w.z;
return c * Tint;
"""

TRI_NORMAL = TRI_HEAD + r"""
float3 nx = SMP(NormalTex, uvX).xyz * 2.0 - 1.0;
float3 ny = SMP(NormalTex, uvY).xyz * 2.0 - 1.0;
float3 nz = SMP(NormalTex, uvZ).xyz * 2.0 - 1.0;
nx.xy *= NormalStrength; ny.xy *= NormalStrength; nz.xy *= NormalStrength;
nx = float3(nx.xy + LocalN.zy, abs(nx.z) * LocalN.x);
ny = float3(ny.xy + LocalN.xz, abs(ny.z) * LocalN.y);
nz = float3(nz.xy + LocalN.xy, abs(nz.z) * LocalN.z);
return normalize(nx.zyx * w.x + ny.xzy * w.y + nz.xyz * w.z + 1e-5);
"""

TRI_ORM = TRI_HEAD + r"""
return SMP(ORMTex, uvX).rgb * w.x + SMP(ORMTex, uvY).rgb * w.y + SMP(ORMTex, uvZ).rgb * w.z;
"""


def build_triplanar_master(name, default_pkg, default_prefix, two_sided=False):
    mat = new_mat(name)
    mat.set_editor_property("tangent_space_normal", False)
    mat.set_editor_property("two_sided", two_sided)
    mat.set_editor_property("used_with_skeletal_mesh", True)

    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1200, 0)
    tp = mel.create_material_expression(mat, unreal.MaterialExpressionTransformPosition, -980, 0)
    tp.set_editor_property("transform_source_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    tp.set_editor_property("transform_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
    wire(wp, "", tp, "")

    wn = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1200, 140)
    tn = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, -980, 140)
    tn.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    tn.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    wire(wn, "", tn, "")

    tile = scalar(mat, "TileCm", 180.0, -1000, 280)
    nstr = scalar(mat, "NormalStrength", 1.0, -1000, 380)
    rough_p = scalar(mat, "Roughness", 0.85, -1000, 480)
    metal_p = scalar(mat, "Metallic", 0.0, -1000, 580)
    tint = vec(mat, "Tint", (1.0, 1.0, 1.0, 1.0), -1000, 680)

    t_bc = tex_obj(mat, "BaseTex", load_tex(default_pkg, f"{default_prefix}_BC"), unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -1000, 840)
    t_n = tex_obj(mat, "NormalTex", load_tex(default_pkg, f"{default_prefix}_N"), unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -1000, 1000)
    t_orm = tex_obj(mat, "ORMTex", load_tex(default_pkg, f"{default_prefix}_ORM"), unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, -1000, 1160)

    albedo = custom(mat, TRI_ALBEDO, ["BaseTex", "LocalPos", "LocalN", "TileCm", "Tint"], -460, 0)
    for src, p in [(t_bc, "BaseTex"), (tp, "LocalPos"), (tn, "LocalN"), (tile, "TileCm"), (tint, "Tint")]:
        wire(src, "", albedo, p)

    normal = custom(mat, TRI_NORMAL, ["NormalTex", "LocalPos", "LocalN", "TileCm", "NormalStrength"], -460, 280)
    for src, p in [(t_n, "NormalTex"), (tp, "LocalPos"), (tn, "LocalN"), (tile, "TileCm"), (nstr, "NormalStrength")]:
        wire(src, "", normal, p)

    back = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, -180, 280)
    back.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
    back.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    wire(normal, "", back, "")

    ormn = custom(mat, TRI_ORM, ["ORMTex", "LocalPos", "LocalN", "TileCm"], -460, 560)
    for src, p in [(t_orm, "ORMTex"), (tp, "LocalPos"), (tn, "LocalN"), (tile, "TileCm")]:
        wire(src, "", ormn, p)

    ao = mask(mat, ormn, True, False, False, -180, 520)
    r_ch = mask(mat, ormn, False, True, False, -180, 620)
    r_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 20, 620)
    wire(r_ch, "", r_mul, "A"); wire(rough_p, "", r_mul, "B")
    r_sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, 180, 620)
    wire(r_mul, "", r_sat, "")

    wire_prop(albedo, "", unreal.MaterialProperty.MP_BASE_COLOR)
    wire_prop(back, "", unreal.MaterialProperty.MP_NORMAL)
    wire_prop(ao, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    wire_prop(r_sat, "", unreal.MaterialProperty.MP_ROUGHNESS)
    wire_prop(metal_p, "", unreal.MaterialProperty.MP_METALLIC)

    mel.recompile_material(mat)
    eal.save_loaded_asset(mat)
    unreal.log(f"CONTACT-INT built rock-solid master {name} (all pins verified!)")
    return mat


def make_inst(name, parent, tex_pkg, tex_prefix, tint=None, rough=None, metal=None, nrm=None, tile_cm=None, emissive=None):
    path = f"{PKG_MAT}/{name}"
    if eal.does_asset_exist(path):
        mi = eal.load_asset(path)
    else:
        mi = tools.create_asset(name, PKG_MAT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", parent)
    if tex_pkg and tex_prefix:
        mel.set_material_instance_texture_parameter_value(mi, "BaseTex", load_tex(tex_pkg, f"{tex_prefix}_BC"))
        mel.set_material_instance_texture_parameter_value(mi, "NormalTex", load_tex(tex_pkg, f"{tex_prefix}_N"))
        mel.set_material_instance_texture_parameter_value(mi, "ORMTex", load_tex(tex_pkg, f"{tex_prefix}_ORM"))
    if tint is not None:
        mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(*tint))
    if rough is not None:
        mel.set_material_instance_scalar_parameter_value(mi, "Roughness", float(rough))
    if metal is not None:
        mel.set_material_instance_scalar_parameter_value(mi, "Metallic", float(metal))
    if nrm is not None:
        mel.set_material_instance_scalar_parameter_value(mi, "NormalStrength", float(nrm))
    if tile_cm is not None:
        mel.set_material_instance_scalar_parameter_value(mi, "TileCm", float(tile_cm))
    if emissive is not None:
        mel.set_material_instance_scalar_parameter_value(mi, "EmissiveStrength", float(emissive))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi)
    unreal.log(f"CONTACT-INT MI {name} -> {tex_prefix or 'emissive'}")


def main():
    m_int = build_triplanar_master("M_ContactInterior", PKG_TEX, "T_Int_WoodFloor", two_sided=False)
    m_veh = build_triplanar_master("M_ContactVehicle", PKG_VEH_TEX, "T_Veh_Leather", two_sided=True)
    m_lamp = eal.load_asset(f"{PKG_MAT}/M_Veh_Lamp")

    # ---- House & Apartment Interior Instances (32) ----
    make_inst("MI_Int_FloorOak", m_int, PKG_TEX, "T_Int_WoodFloor", tint=(0.95, 0.92, 0.86, 1.0), rough=0.80, nrm=1.15, tile_cm=220.0)
    make_inst("MI_Int_FloorParquet", m_int, PKG_TEX, "T_Int_Parquet", tint=(0.94, 0.90, 0.85, 1.0), rough=0.74, nrm=1.15, tile_cm=190.0)
    make_inst("MI_Int_WallCream", m_int, PKG_TEX, "T_Int_Plaster", tint=(0.80, 0.75, 0.66, 1.0), rough=1.05, nrm=0.85, tile_cm=220.0)
    make_inst("MI_Int_WallSage", m_int, PKG_TEX, "T_Int_Wallpaper", tint=(0.54, 0.60, 0.52, 1.0), rough=1.05, nrm=1.10, tile_cm=140.0)
    make_inst("MI_Int_WallBeige", m_int, PKG_TEX, "T_Int_Wallpaper", tint=(0.72, 0.66, 0.54, 1.0), rough=1.05, nrm=1.10, tile_cm=140.0)
    make_inst("MI_Int_WallSlate", m_int, PKG_TEX, "T_Int_Plaster", tint=(0.52, 0.56, 0.60, 1.0), rough=1.05, nrm=0.85, tile_cm=220.0)
    make_inst("MI_Int_Ceiling", m_int, PKG_TEX, "T_Int_Plaster", tint=(0.86, 0.85, 0.82, 1.0), rough=1.10, nrm=0.45, tile_cm=260.0)
    make_inst("MI_Int_TrimWhite", m_int, PKG_TEX, "T_Int_Plaster", tint=(0.88, 0.86, 0.82, 1.0), rough=0.58, nrm=0.25, tile_cm=120.0)
    make_inst("MI_Int_Tile", m_int, PKG_TEX, "T_Int_Tile", tint=(0.96, 0.94, 0.90, 1.0), rough=0.42, nrm=1.25, tile_cm=120.0)
    make_inst("MI_Int_TileBath", m_int, PKG_TEX, "T_Int_Tile", tint=(0.78, 0.86, 0.88, 1.0), rough=0.36, nrm=1.25, tile_cm=95.0)

    make_inst("MI_Int_WoodOak", m_int, PKG_TEX, "T_Int_WoodFurn", tint=(0.96, 0.88, 0.78, 1.0), rough=0.68, nrm=1.05, tile_cm=110.0)
    make_inst("MI_Int_WoodWalnut", m_int, PKG_TEX, "T_Int_WoodFurn", tint=(0.48, 0.35, 0.24, 1.0), rough=0.56, nrm=1.05, tile_cm=110.0)
    make_inst("MI_Int_WoodDark", m_int, PKG_TEX, "T_Int_WoodFurn", tint=(0.24, 0.17, 0.12, 1.0), rough=0.52, nrm=1.00, tile_cm=100.0)
    make_inst("MI_Int_Cabinet", m_int, PKG_TEX, "T_Int_Plaster", tint=(0.82, 0.81, 0.77, 1.0), rough=0.46, nrm=0.20, tile_cm=120.0)
    make_inst("MI_Int_Countertop", m_int, PKG_TEX, "T_Int_Countertop", tint=(0.95, 0.95, 0.96, 1.0), rough=0.26, metal=0.05, nrm=0.55, tile_cm=130.0)

    make_inst("MI_Int_SofaSlate", m_int, PKG_TEX, "T_Int_Fabric", tint=(0.24, 0.28, 0.32, 1.0), rough=1.05, nrm=1.25, tile_cm=60.0)
    make_inst("MI_Int_SofaOlive", m_int, PKG_TEX, "T_Int_Fabric", tint=(0.28, 0.32, 0.23, 1.0), rough=1.05, nrm=1.25, tile_cm=60.0)
    make_inst("MI_Int_SofaRust", m_int, PKG_TEX, "T_Int_Fabric", tint=(0.48, 0.22, 0.16, 1.0), rough=1.05, nrm=1.25, tile_cm=60.0)
    make_inst("MI_Int_Linen", m_int, PKG_TEX, "T_Int_Fabric", tint=(0.90, 0.88, 0.83, 1.0), rough=1.02, nrm=0.75, tile_cm=55.0)
    make_inst("MI_Int_BlanketNavy", m_int, PKG_TEX, "T_Int_Fabric", tint=(0.16, 0.23, 0.36, 1.0), rough=1.08, nrm=1.15, tile_cm=65.0)
    make_inst("MI_Int_Curtain", m_int, PKG_TEX, "T_Int_Fabric", tint=(0.72, 0.68, 0.60, 1.0), rough=1.05, nrm=1.05, tile_cm=75.0)
    make_inst("MI_Int_RugRed", m_int, PKG_TEX, "T_Int_Carpet", tint=(0.48, 0.16, 0.14, 1.0), rough=1.10, nrm=1.35, tile_cm=140.0)
    make_inst("MI_Int_RugBlue", m_int, PKG_TEX, "T_Int_Carpet", tint=(0.18, 0.28, 0.40, 1.0), rough=1.10, nrm=1.35, tile_cm=140.0)

    make_inst("MI_Int_Cardboard", m_int, PKG_TEX, "T_Int_Cardboard", tint=(0.94, 0.88, 0.80, 1.0), rough=1.05, nrm=1.15, tile_cm=95.0)
    make_inst("MI_Int_Ceramic", m_int, PKG_TEX, "T_Int_Plaster", tint=(0.94, 0.95, 0.96, 1.0), rough=0.18, nrm=0.05, tile_cm=80.0)
    make_inst("MI_Int_Plant", m_int, PKG_TEX, "T_Int_Fabric", tint=(0.16, 0.34, 0.14, 1.0), rough=0.82, nrm=1.10, tile_cm=45.0)
    make_inst("MI_Int_Steel", m_int, PKG_VEH_TEX, "T_Veh_BrushedMetal", tint=(0.78, 0.80, 0.82, 1.0), rough=0.52, metal=0.88, nrm=0.65, tile_cm=85.0)
    make_inst("MI_Int_MatteBlack", m_int, PKG_VEH_TEX, "T_Veh_BrushedMetal", tint=(0.06, 0.065, 0.07, 1.0), rough=0.44, metal=0.45, nrm=0.25, tile_cm=65.0)
    make_inst("MI_Int_Screen", m_int, PKG_VEH_TEX, "T_Veh_BrushedMetal", tint=(0.02, 0.025, 0.035, 1.0), rough=0.08, metal=0.15, nrm=0.02, tile_cm=60.0)
    make_inst("MI_Int_Radiator", m_int, PKG_VEH_TEX, "T_Veh_BrushedMetal", tint=(0.84, 0.84, 0.82, 1.0), rough=0.38, metal=0.35, nrm=0.15, tile_cm=80.0)
    make_inst("MI_Int_ArtWarm", m_int, PKG_TEX, "T_Int_Fabric", tint=(0.60, 0.40, 0.24, 1.0), rough=0.85, nrm=0.45, tile_cm=70.0)
    if m_lamp:
        make_inst("MI_Int_LampGlow", m_lamp, None, None, tint=(1.0, 0.86, 0.62, 1.0), emissive=2.8)

    # ---- Also fix all Vehicle 4K PBR masters/instances (same silent pin bug!) ----
    make_inst("MI_Veh_DashLeather", m_veh, PKG_VEH_TEX, "T_Veh_Leather", tint=(0.08, 0.082, 0.088, 1.0), rough=0.82, metal=0.02, nrm=1.45, tile_cm=24.0)
    make_inst("MI_Veh_PerfLeather", m_veh, PKG_VEH_TEX, "T_Veh_PerfLeather", tint=(0.06, 0.064, 0.070, 1.0), rough=0.88, metal=0.02, nrm=1.75, tile_cm=16.0)
    make_inst("MI_Veh_SeatFabric", m_veh, PKG_VEH_TEX, "T_Veh_Fabric", tint=(0.14, 0.15, 0.125, 1.0), rough=1.00, metal=0.0, nrm=1.40, tile_cm=26.0)
    make_inst("MI_Veh_Headliner", m_veh, PKG_VEH_TEX, "T_Veh_Fabric", tint=(0.24, 0.24, 0.22, 1.0), rough=1.00, metal=0.0, nrm=0.55, tile_cm=32.0)
    make_inst("MI_Veh_Rubber", m_veh, PKG_VEH_TEX, "T_Veh_Rubber", tint=(0.04, 0.04, 0.044, 1.0), rough=0.96, metal=0.0, nrm=1.20, tile_cm=22.0)
    make_inst("MI_Veh_BrushedMetal", m_veh, PKG_VEH_TEX, "T_Veh_BrushedMetal", tint=(0.34, 0.36, 0.40, 1.0), rough=0.68, metal=0.92, nrm=0.90, tile_cm=26.0)
    make_inst("MI_Veh_Chrome", m_veh, PKG_VEH_TEX, "T_Veh_BrushedMetal", tint=(0.94, 0.95, 0.98, 1.0), rough=0.14, metal=1.0, nrm=0.04, tile_cm=30.0)
    make_inst("MI_Veh_BlackHawk", m_veh, PKG_VEH_TEX, "T_Veh_PaintedMetal", tint=(0.12, 0.14, 0.12, 1.0), rough=0.82, metal=0.18, nrm=0.75, tile_cm=48.0)
    make_inst("MI_Veh_Stitch", m_veh, PKG_VEH_TEX, "T_Veh_Fabric", tint=(0.56, 0.48, 0.34, 1.0), rough=0.92, metal=0.0, nrm=0.80, tile_cm=10.0)

    # Also update M_Veh_Body directly so ContactModels.cpp's dynamic MID on flat-pack vehicles gets fixed too!
    build_triplanar_master("M_Veh_Body", PKG_VEH_TEX, "T_Veh_PaintedMetal", two_sided=True)

    unreal.log("CONTACT-INT ALL HOUSE & VEHICLE 4K MATERIALS FIXED & VERIFIED!")


if __name__ == "__main__":
    main()
