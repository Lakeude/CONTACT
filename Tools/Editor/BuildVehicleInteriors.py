"""Import 4K vehicle PBR & dashboard UI textures, upgrade imported vehicle textures to 4K,
and build object-space (local-space) triplanar 4K PBR materials for vehicle exteriors and
realistic vehicle interiors (zero swimming while driving, zero UV stretching)."""

import os
import unreal

mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

PROJECT = unreal.SystemLibrary.get_project_directory()
VEH_4K = os.path.join(PROJECT, "ExternalAssets", "veh_4k")
PKG_MAT = "/Game/Materials"
PKG_TEX = "/Game/Textures/Vehicles"


def import_tex(src_file, dest_pkg, asset_name, srgb=True, is_normal=False, max_size=4096, never_stream=True):
    if not os.path.exists(src_file):
        unreal.log_warning(f"CONTACT-VEH missing texture {src_file}")
        return None
    full_path = f"{dest_pkg}/{asset_name}"
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", src_file)
    task.set_editor_property("destination_path", dest_pkg)
    task.set_editor_property("destination_name", asset_name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("replace_existing_settings", False)
    task.set_editor_property("save", False)
    tools.import_asset_tasks([task])
    tex = eal.load_asset(full_path)
    if tex and isinstance(tex, unreal.Texture2D):
        tex.set_editor_property("srgb", bool(srgb))
        if is_normal:
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property("max_texture_size", int(max_size))
        tex.set_editor_property("lod_bias", 0)
        tex.set_editor_property("never_stream", bool(never_stream))
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SHARPEN1 if srgb else unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP)
        eal.save_loaded_asset(tex)
        unreal.log(f"CONTACT-VEH tex {asset_name} -> {tex.blueprint_get_size_x()}x{tex.blueprint_get_size_y()} (sRGB={srgb}, N={is_normal})")
    return tex


def new_mat(name):
    path = f"{PKG_MAT}/{name}"
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset(name, PKG_MAT, unreal.Material, unreal.MaterialFactoryNew())
    return mat


def vec_param(mat, name, rgba, x, y):
    n = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", unreal.LinearColor(*rgba))
    return n


def scalar_param(mat, name, val, x, y):
    n = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", float(val))
    return n


def const1(mat, val, x, y):
    n = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x, y)
    n.set_editor_property("r", float(val))
    return n


def tex_sample(mat, tex, uv_node, sampler_type, x, y):
    s = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
    s.set_editor_property("texture", tex)
    s.set_editor_property("sampler_type", sampler_type)
    mel.connect_material_expressions(uv_node, "", s, "Coordinates")
    return s


def tex_obj(mat, tex, sampler_type, x, y):
    o = mel.create_material_expression(mat, unreal.MaterialExpressionTextureObjectParameter, x, y)
    o.set_editor_property("texture", tex)
    o.set_editor_property("sampler_type", sampler_type)
    return o


def build_triplanar_pbr_master(name, tex_bc, tex_n, tex_orm, default_tint, default_rough, default_metal, default_nrm, default_tile_cm, two_sided=True):
    """Build an object-space (local-space) triplanar 4K PBR master material.
    Uses LocalPosition (World -> Local) & LocalNormal so textures NEVER swim while driving/flying
    and NEVER stretch on procedural boxes/cylinders/profiles."""
    mat = new_mat(name)
    mat.set_editor_property("two_sided", two_sided)

    tint = vec_param(mat, "Tint", default_tint, -900, -420)
    rough_p = scalar_param(mat, "Roughness", default_rough, -900, -200)
    metal_p = scalar_param(mat, "Metallic", default_metal, -900, -100)
    nstr_p = scalar_param(mat, "NormalStrength", default_nrm, -900, 0)
    tile_p = scalar_param(mat, "TileCm", default_tile_cm, -1350, 260)

    # Local-space position (in cm) / TileCm -> UV coordinates
    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1620, 120)
    lp = mel.create_material_expression(mat, unreal.MaterialExpressionTransformPosition, -1380, 120)
    lp.set_editor_property("transform_source_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    lp.set_editor_property("transform_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
    mel.connect_material_expressions(wp, "", lp, "Input")

    lpos_div = mel.create_material_expression(mat, unreal.MaterialExpressionDivide, -1120, 140)
    mel.connect_material_expressions(lp, "", lpos_div, "A")
    mel.connect_material_expressions(tile_p, "", lpos_div, "B")

    # Local-space vertex normal -> abs^4 triplanar blend weights
    wn = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1620, 420)
    ln = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, -1380, 420)
    ln.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    ln.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    mel.connect_material_expressions(wn, "", ln, "Input")

    # Mask XY, XZ, YZ UVs
    uv_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -880, 120)
    uv_xy.set_editor_property("r", True); uv_xy.set_editor_property("g", True); uv_xy.set_editor_property("b", False)
    mel.connect_material_expressions(lpos_div, "", uv_xy, "Input")

    uv_xz = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -880, 220)
    uv_xz.set_editor_property("r", True); uv_xz.set_editor_property("g", False); uv_xz.set_editor_property("b", True)
    mel.connect_material_expressions(lpos_div, "", uv_xz, "Input")

    uv_yz = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -880, 320)
    uv_yz.set_editor_property("r", False); uv_yz.set_editor_property("g", True); uv_yz.set_editor_property("b", True)
    mel.connect_material_expressions(lpos_div, "", uv_yz, "Input")

    # Compute normalized weights via tiny Custom node: w = pow(abs(N), 4); return w / (w.x+w.y+w.z+1e-4);
    w_node = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -1120, 420)
    w_node.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    w_node.set_editor_property("code", "float3 w = pow(abs(N) + 1e-4, 4.0); return w / (w.x + w.y + w.z);")
    inp_n = unreal.CustomInput(); inp_n.set_editor_property("input_name", "N")
    w_node.set_editor_property("inputs", [inp_n])
    mel.connect_material_expressions(ln, "", w_node, "N")

    wx = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -880, 420)
    wx.set_editor_property("r", True); wx.set_editor_property("g", False); wx.set_editor_property("b", False)
    mel.connect_material_expressions(w_node, "", wx, "Input")
    wy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -880, 500)
    wy.set_editor_property("r", False); wy.set_editor_property("g", True); wy.set_editor_property("b", False)
    mel.connect_material_expressions(w_node, "", wy, "Input")
    wz = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -880, 580)
    wz.set_editor_property("r", False); wz.set_editor_property("g", False); wz.set_editor_property("b", True)
    mel.connect_material_expressions(w_node, "", wz, "Input")

    def tri_blend(tex, stype, y0):
        # X-facing uses YZ, Y-facing uses XZ, Z-facing uses XY
        sx = tex_sample(mat, tex, uv_yz, stype, -580, y0)
        sy = tex_sample(mat, tex, uv_xz, stype, -580, y0 + 180)
        sz = tex_sample(mat, tex, uv_xy, stype, -580, y0 + 360)
        mx = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -340, y0)
        mel.connect_material_expressions(sx, "RGB", mx, "A"); mel.connect_material_expressions(wx, "", mx, "B")
        my = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -340, y0 + 180)
        mel.connect_material_expressions(sy, "RGB", my, "A"); mel.connect_material_expressions(wy, "", my, "B")
        mz = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -340, y0 + 360)
        mel.connect_material_expressions(sz, "RGB", mz, "A"); mel.connect_material_expressions(wz, "", mz, "B")
        a1 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -160, y0 + 80)
        mel.connect_material_expressions(mx, "", a1, "A"); mel.connect_material_expressions(my, "", a1, "B")
        a2 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -20, y0 + 180)
        mel.connect_material_expressions(a1, "", a2, "A"); mel.connect_material_expressions(mz, "", a2, "B")
        return a2

    bc_tri = tri_blend(tex_bc, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -620)
    orm_tri = tri_blend(tex_orm, unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, 0)
    n_tri = tri_blend(tex_n, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 620)

    # BaseColor = bc_tri * Tint
    base = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 200, -420)
    mel.connect_material_expressions(bc_tri, "", base, "A")
    mel.connect_material_expressions(tint, "RGB", base, "B")

    # ORM: R=AO, G=Roughness, B=Metallic
    ao_m = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, 160, 0)
    ao_m.set_editor_property("r", True); ao_m.set_editor_property("g", False); ao_m.set_editor_property("b", False)
    mel.connect_material_expressions(orm_tri, "", ao_m, "Input")

    r_m = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, 160, 100)
    r_m.set_editor_property("r", False); r_m.set_editor_property("g", True); r_m.set_editor_property("b", False)
    mel.connect_material_expressions(orm_tri, "", r_m, "Input")
    r_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 320, 100)
    mel.connect_material_expressions(r_m, "", r_mul, "A"); mel.connect_material_expressions(rough_p, "", r_mul, "B")
    r_sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, 480, 100)
    mel.connect_material_expressions(r_mul, "", r_sat, "Input")

    # Metallic = Roughness/Metal parameter (allow MI_Veh_Chrome=1.0, leather=0.02, paint=0.2..0.4)
    m_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 320, -100)
    mel.connect_material_expressions(metal_p, "", m_mul, "A")
    m_lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 160, -140)
    m_lerp.set_editor_property("const_a", 0.85); m_lerp.set_editor_property("const_b", 1.15)
    mel.connect_material_expressions(ao_m, "", m_lerp, "Alpha")
    mel.connect_material_expressions(m_lerp, "", m_mul, "B")
    m_sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, 480, -100)
    mel.connect_material_expressions(m_mul, "", m_sat, "Input")

    # Scale normal XY by NormalStrength & normalize
    n_custom = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, 240, 720)
    n_custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    n_custom.set_editor_property("code", "return normalize(float3(N.xy * S, max(0.25, N.z)));")
    in1 = unreal.CustomInput(); in1.set_editor_property("input_name", "N")
    in2 = unreal.CustomInput(); in2.set_editor_property("input_name", "S")
    n_custom.set_editor_property("inputs", [in1, in2])
    mel.connect_material_expressions(n_tri, "", n_custom, "N")
    mel.connect_material_expressions(nstr_p, "", n_custom, "S")

    mel.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(m_sat, "", unreal.MaterialProperty.MP_METALLIC)
    mel.connect_material_property(r_sat, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(ao_m, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    mel.connect_material_property(n_custom, "", unreal.MaterialProperty.MP_NORMAL)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat)
    unreal.log(f"CONTACT-VEH built 4K triplanar master {name}")
    return mat


def make_inst(name, parent, tint=None, rough=None, metal=None, nrm=None, tile_cm=None):
    path = f"{PKG_MAT}/{name}"
    if eal.does_asset_exist(path):
        mi = eal.load_asset(path)
    else:
        mi = tools.create_asset(name, PKG_MAT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", parent)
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
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi)
    unreal.log(f"CONTACT-VEH built MI {name}")


def build_lamp_master():
    mat = new_mat("M_Veh_Lamp")
    mat.set_editor_property("two_sided", True)
    tint = vec_param(mat, "Tint", (1.0, 0.92, 0.72, 1.0), -420, -80)
    em = scalar_param(mat, "EmissiveStrength", 3.5, -420, 80)
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -180, 0)
    mel.connect_material_expressions(tint, "RGB", mul, "A")
    mel.connect_material_expressions(em, "", mul, "B")
    mel.connect_material_property(tint, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(const1(mat, 0.12, -180, -140), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat)
    unreal.log("CONTACT-VEH built M_Veh_Lamp")


def build_display_mat(name, tex, emissive_boost=1.45):
    """Build a crisp backlit 4K automotive display material (Gauges / MFD / Climate).
    Swaps UV.yx & flips V so FContactMeshSection::AddBox's -X face (U=+Z, V=+Y) renders upright."""
    mat = new_mat(name)
    mat.set_editor_property("two_sided", True)
    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -640, 0)
    fix_uv = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -420, 0)
    fix_uv.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    fix_uv.set_editor_property("code", "return float2(UV.y, 1.0 - UV.x);")
    inp = unreal.CustomInput(); inp.set_editor_property("input_name", "UV")
    fix_uv.set_editor_property("inputs", [inp])
    mel.connect_material_expressions(uv, "", fix_uv, "UV")

    samp = tex_sample(mat, tex, fix_uv, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -180, 0)
    em = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 80, 40)
    mel.connect_material_expressions(samp, "RGB", em, "A")
    mel.connect_material_expressions(const1(mat, emissive_boost, -80, 140), "", em, "B")

    mel.connect_material_property(samp, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(const1(mat, 0.08, 80, -120), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(const1(mat, 0.85, 80, -40), "", unreal.MaterialProperty.MP_SPECULAR)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat)
    unreal.log(f"CONTACT-VEH built 4K display {name}")


def upgrade_imported_vehicle_textures():
    # 1. Re-import upscaled 4K Mint.gg truck textures directly over existing .uasset slots
    for folder, slug in [("MilitaryUtilityVehicle", "military-utility-vehicle"), ("PickupTruck", "pickup-truck")]:
        dest = f"/Game/Imported/{folder}/{slug}/Textures"
        src_dir = os.path.join(VEH_4K, "imported", slug)
        for name, srgb, is_n in [("diffuse", True, False), ("normal", False, True), ("orm", False, False)]:
            import_tex(os.path.join(src_dir, f"{name}.png"), dest, name, srgb=srgb, is_normal=is_n, max_size=4096, never_stream=True)

    # 2. Re-import upscaled UH-60 textures directly over Image_0_png..Image_30_png
    uh_dest = "/Game/Imported/UtilityHelicopter/utility-helicopter/Textures"
    uh_src = os.path.join(VEH_4K, "imported", "utility-helicopter")
    if os.path.isdir(uh_src):
        for i in range(31):
            src = os.path.join(uh_src, f"texture-{i}-v4.png")
            if os.path.exists(src):
                # Keep main 4K hull/rotor/interior textures non-streamed or crisp 4K cap
                import_tex(src, uh_dest, f"Image_{i}_png", srgb=True, is_normal=False, max_size=4096, never_stream=False)

    # 3. Ensure EVERY texture across all 10 imported vehicles has max_texture_size=4096 & lod_bias=0
    for folder in [
        "UtilityHelicopter", "MilitaryUtilityVehicle", "PickupTruck",
        "LightHelicopter", "Offroad4x4", "Ambulance", "SemiTruck",
        "MainBattleTank", "TrackedInfantryFightingVehicle", "VintagePropFighter",
    ]:
        pkg = f"/Game/Imported/{folder}"
        if not eal.does_directory_exist(pkg):
            continue
        for asset_path in eal.list_assets(pkg, recursive=True, include_folder=False):
            if "/Textures/" not in asset_path:
                continue
            tex = eal.load_asset(asset_path)
            if tex and isinstance(tex, unreal.Texture2D):
                tex.set_editor_property("max_texture_size", 4096)
                tex.set_editor_property("lod_bias", 0)
                eal.save_loaded_asset(tex)


def main():
    # Import shared 4K PBR surface sets
    sets = {}
    for prefix in ["T_Veh_PaintedMetal", "T_Veh_Leather", "T_Veh_PerfLeather", "T_Veh_Fabric", "T_Veh_Rubber", "T_Veh_BrushedMetal"]:
        bc = import_tex(os.path.join(VEH_4K, f"{prefix}_BC.png"), PKG_TEX, f"{prefix}_BC", srgb=True, is_normal=False)
        n = import_tex(os.path.join(VEH_4K, f"{prefix}_N.png"), PKG_TEX, f"{prefix}_N", srgb=False, is_normal=True)
        orm = import_tex(os.path.join(VEH_4K, f"{prefix}_ORM.png"), PKG_TEX, f"{prefix}_ORM", srgb=False, is_normal=False)
        sets[prefix] = (bc, n, orm)

    # Import 4K dashboard displays
    t_gauges = import_tex(os.path.join(VEH_4K, "T_Veh_Gauges_4K.png"), PKG_TEX, "T_Veh_Gauges_4K", srgb=True, is_normal=False)
    t_mfd = import_tex(os.path.join(VEH_4K, "T_Veh_MFD_4K.png"), PKG_TEX, "T_Veh_MFD_4K", srgb=True, is_normal=False)
    t_clim = import_tex(os.path.join(VEH_4K, "T_Veh_Climate_4K.png"), PKG_TEX, "T_Veh_Climate_4K", srgb=True, is_normal=False)

    # Build 4K local-space triplanar PBR masters
    m_body = build_triplanar_pbr_master("M_Veh_Body", *sets["T_Veh_PaintedMetal"], (0.14, 0.17, 0.10, 1.0), 0.72, 0.24, 0.85, 38.0, two_sided=True)
    m_leather = build_triplanar_pbr_master("M_Veh_Leather", *sets["T_Veh_Leather"], (0.045, 0.046, 0.049, 1.0), 0.86, 0.02, 1.5, 16.0, two_sided=True)
    m_perf = build_triplanar_pbr_master("M_Veh_PerfLeather", *sets["T_Veh_PerfLeather"], (0.038, 0.040, 0.044, 1.0), 0.90, 0.02, 1.8, 12.0, two_sided=True)
    m_fabric = build_triplanar_pbr_master("M_Veh_Fabric", *sets["T_Veh_Fabric"], (0.095, 0.105, 0.088, 1.0), 1.0, 0.0, 1.4, 22.0, two_sided=True)
    m_rubber = build_triplanar_pbr_master("M_Veh_Rubber", *sets["T_Veh_Rubber"], (0.026, 0.026, 0.028, 1.0), 1.0, 0.0, 1.2, 20.0, two_sided=True)
    m_metal = build_triplanar_pbr_master("M_Veh_Metal", *sets["T_Veh_BrushedMetal"], (0.24, 0.25, 0.28, 1.0), 0.75, 0.90, 0.95, 22.0, two_sided=True)

    make_inst("MI_Veh_DashLeather", m_leather, tint=(0.042, 0.044, 0.048, 1.0), rough=0.82, metal=0.02, nrm=1.55, tile_cm=16.0)
    make_inst("MI_Veh_PerfLeather", m_perf, tint=(0.036, 0.038, 0.042, 1.0), rough=0.88, metal=0.02, nrm=1.85, tile_cm=12.0)
    make_inst("MI_Veh_SeatFabric", m_fabric, tint=(0.11, 0.12, 0.098, 1.0), rough=1.0, metal=0.0, nrm=1.5, tile_cm=22.0)
    make_inst("MI_Veh_Headliner", m_fabric, tint=(0.20, 0.20, 0.18, 1.0), rough=1.0, metal=0.0, nrm=0.55, tile_cm=28.0)
    make_inst("MI_Veh_Rubber", m_rubber, tint=(0.024, 0.024, 0.026, 1.0), rough=0.96, metal=0.0, nrm=1.25, tile_cm=20.0)
    make_inst("MI_Veh_BrushedMetal", m_metal, tint=(0.28, 0.30, 0.33, 1.0), rough=0.68, metal=0.92, nrm=0.95, tile_cm=22.0)
    make_inst("MI_Veh_Chrome", m_metal, tint=(0.92, 0.93, 0.96, 1.0), rough=0.14, metal=1.0, nrm=0.04, tile_cm=28.0)
    make_inst("MI_Veh_BlackHawk", m_body, tint=(0.095, 0.11, 0.095, 1.0), rough=0.82, metal=0.18, nrm=0.75, tile_cm=44.0)
    make_inst("MI_Veh_Stitch", m_fabric, tint=(0.48, 0.42, 0.30, 1.0), rough=0.92, metal=0.0, nrm=0.8, tile_cm=8.0)

    build_lamp_master()
    if t_gauges:
        build_display_mat("MI_Veh_Gauges", t_gauges, emissive_boost=1.45)
    if t_mfd:
        build_display_mat("MI_Veh_MFD", t_mfd, emissive_boost=1.55)
    if t_clim:
        build_display_mat("MI_Veh_Climate", t_clim, emissive_boost=1.35)

    upgrade_imported_vehicle_textures()
    unreal.log("CONTACT-VEH ALL 4K MATERIALS & TEXTURES COMPLETE!")


if __name__ == "__main__":
    main()
