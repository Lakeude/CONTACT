"""Makes imported foliage react to light like real leaves and grass.

- M_ImportedFoliage switches to the Two Sided Foliage shading model, so sunlight passes through thin leaves and
  blades and lights them from behind, the way real foliage glows when it is backlit.
- The grass blade patches get their own material, M_ImportedGrassBlades. Their shading normals lean toward the
  sky, so blades are lit like the ground they grow from instead of turning into black slivers on the side facing
  away from the sun. Their colour is lifted a little so they match the grass texture underneath.
- The colour of the blades is spread into the transparent texels around them by Tools/Assets/BuildGrassBlades.py, so
  filtering does not darken the blade edges.
"""
import unreal

mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary

FOLIAGE = "/Game/Materials/M_ImportedFoliage"
BLADES = "/Game/Materials/M_ImportedGrassBlades"
BLADE_DIRS = ["/Game/Imported/GrassBladesA", "/Game/Imported/GrassBladesB", "/Game/Imported/GrassBladesC"]


def find_texture_param(mat, name):
    for e in mel.get_material_expressions(mat):
        if isinstance(e, unreal.MaterialExpressionTextureSampleParameter2D):
            if str(e.get_editor_property("parameter_name")) == name:
                return e
    return None


def delete_tagged(mat, tag):
    for e in list(mel.get_material_expressions(mat)):
        try:
            if e.get_editor_property("desc") == tag:
                mel.delete_material_expression(mat, e)
        except Exception:
            pass


def add_transmission(mat, strength):
    tag = "ContactFoliageTransmission"
    delete_tagged(mat, tag)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    col = find_texture_param(mat, "BaseColorTexture")
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -350, -450)
    mul.set_editor_property("desc", tag)
    tint = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -600, -520)
    tint.set_editor_property("desc", tag)
    # Light passing through a leaf comes out a little warmer and more yellow than the light reflected off it.
    tint.set_editor_property("constant", unreal.LinearColor(strength * 1.05, strength * 1.0, strength * 0.55, 1.0))
    mel.connect_material_expressions(col, "RGB", mul, "A")
    mel.connect_material_expressions(tint, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
    thick = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -350, -300)
    thick.set_editor_property("desc", tag)
    thick.set_editor_property("r", 0.6)
    mel.connect_material_property(thick, "", unreal.MaterialProperty.MP_OPACITY)


def upgrade_foliage():
    mat = eal.load_asset(FOLIAGE)
    add_transmission(mat, 0.75)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat)
    unreal.log("CONTACT-FOLIAGE upgraded " + FOLIAGE)


def upgrade_blades():
    if not eal.does_asset_exist(BLADES):
        eal.duplicate_asset(FOLIAGE, BLADES)
    mat = eal.load_asset(BLADES)
    add_transmission(mat, 0.9)
    tag = "ContactBladeShading"
    delete_tagged(mat, tag)

    # Shading normal: mostly straight up in world space, with a share of the blade's own normal for shape.
    up = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -1100, 700)
    up.set_editor_property("desc", tag)
    up.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
    to_tangent = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, -900, 700)
    to_tangent.set_editor_property("desc", tag)
    to_tangent.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    to_tangent.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    mel.connect_material_expressions(up, "", to_tangent, "")
    sign = mel.create_material_expression(mat, unreal.MaterialExpressionTwoSidedSign, -900, 860)
    sign.set_editor_property("desc", tag)
    signed = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -720, 720)
    signed.set_editor_property("desc", tag)
    mel.connect_material_expressions(to_tangent, "", signed, "A")
    mel.connect_material_expressions(sign, "", signed, "B")

    nrm = find_texture_param(mat, "NormalTexture")
    nrm_signed = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -720, 900)
    nrm_signed.set_editor_property("desc", tag)
    mel.connect_material_expressions(nrm, "RGB", nrm_signed, "A")
    mel.connect_material_expressions(sign, "", nrm_signed, "B")

    blend = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -500, 780)
    blend.set_editor_property("desc", tag)
    blend.set_editor_property("const_alpha", 0.8)
    mel.connect_material_expressions(nrm_signed, "", blend, "A")
    mel.connect_material_expressions(signed, "", blend, "B")
    norm = mel.create_material_expression(mat, unreal.MaterialExpressionNormalize, -320, 780)
    norm.set_editor_property("desc", tag)
    mel.connect_material_expressions(blend, "", norm, "")
    mel.connect_material_property(norm, "", unreal.MaterialProperty.MP_NORMAL)

    # Colour: lift the dark scanned blades toward the brightness of sunlit grass.
    col = find_texture_param(mat, "BaseColorTexture")
    lift = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -350, -150)
    lift.set_editor_property("desc", tag)
    lift_c = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -600, -60)
    lift_c.set_editor_property("desc", tag)
    lift_c.set_editor_property("constant", unreal.LinearColor(1.45, 1.5, 1.25, 1.0))
    mel.connect_material_expressions(col, "RGB", lift, "A")
    mel.connect_material_expressions(lift_c, "", lift, "B")
    mel.connect_material_property(lift, "", unreal.MaterialProperty.MP_BASE_COLOR)

    mel.recompile_material(mat)
    eal.save_loaded_asset(mat)
    unreal.log("CONTACT-FOLIAGE upgraded " + BLADES)

    for root in BLADE_DIRS:
        for p in eal.list_assets(root, recursive=True):
            a = eal.load_asset(p)
            if isinstance(a, unreal.MaterialInstanceConstant):
                a.set_editor_property("parent", mat)
                mel.update_material_instance(a)
                eal.save_loaded_asset(a)
                unreal.log("CONTACT-FOLIAGE %s -> %s" % (p, BLADES))
            elif isinstance(a, unreal.Texture2D) and "diff_alpha" in a.get_name():
                # Coverage scaling pushed the alpha of the lower mips up until whole cards passed the mask and drew as
                # solid polygons, so it stays off.
                a.set_editor_property("do_scale_mips_for_alpha_coverage", False)
                a.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP)
                eal.save_loaded_asset(a)
                unreal.log("CONTACT-FOLIAGE alpha coverage scaling off on %s" % p)


upgrade_foliage()
upgrade_blades()
unreal.log("CONTACT-FOLIAGE done")
