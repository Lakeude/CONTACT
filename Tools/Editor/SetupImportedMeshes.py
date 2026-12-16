"""Per-import collision and Nanite policy for the imported CC0 models (see Docs/ASSETS.md).

Policy (applied by slug group, idempotent):
  trees, shrubs : Nanite on; trunk gets a capsule, everything else (needles, leaves, branches, stems) is non-colliding
  rocks         : Nanite on; NDOP26 simple collision
  structures    : Nanite on; complex-as-simple so bullets and players meet the real walls (buildings, bunkers, barricades, containers, tower)
  props         : simple box collision
  weapons, vehicles, aircraft : untouched (weapons never collide; vehicles get their own physics bodies at spawn)
Logs one 'CONTACT-SETUP' line per mesh and one warning for every material that is not opaque/masked (Nanite cannot draw those).
"""
import unreal

TREES = ["scots-pine", "norway-spruce", "silver-birch", "european-beech", "aspen", "young-spruce", "dead-spruce"]
SHRUBS = ["hazel-shrub", "juniper-shrub", "bracken-fern", "grass-clump"]
ROCKS = ["granite-boulder", "limestone-boulder-medium", "half-buried-boulder"]
STRUCTURES = ["military-guard-tower", "timber-sandbag-bunker", "sandbag-wall-straight", "sandbag-wall-corner", "sandbag-firing-position",
              "concrete-block-barricade", "road-barrier", "shipping-container-40ft", "village-house", "warehouse", "school-building",
              "hospital-building", "apartment-block", "factory-hall", "camouflage-net-on-poles"]
PROPS = ["ammo-can", "first-aid-kit", "pine-supply-crate", "hiking-backpack", "outdoor-back-stretcher", "camping-tent", "radio-mast-camp", "towed-howitzer"]


def pascal(name):
    return "".join(p.capitalize() for p in name.replace("_", "-").split("-"))


def set_nanite(mesh, on=True):
    s = mesh.get_editor_property("nanite_settings")
    s.set_editor_property("enabled", on)
    mesh.set_editor_property("nanite_settings", s)


def set_trace_flag(mesh, flag):
    bs = mesh.get_editor_property("body_setup")
    if bs:
        bs.set_editor_property("collision_trace_flag", flag)


def clear_collision(mesh):
    unreal.EditorStaticMeshLibrary.remove_collisions(mesh)


def has_translucent_material(mesh):
    """True when any section uses a translucent material (glass, lenses, beacons): Nanite cannot draw those."""
    for i in range(mesh.get_num_sections(0)):
        mat = mesh.get_material(i)
        if mat is None:
            continue
        try:
            if isinstance(mat, unreal.MaterialInstanceConstant):
                ovr = mat.get_editor_property("base_property_overrides")
                mode = ovr.get_editor_property("blend_mode") if ovr.get_editor_property("override_blend_mode") else unreal.BlendMode.BLEND_OPAQUE
            else:
                mode = mat.get_editor_property("blend_mode")
        except Exception:
            continue
        if mode not in (unreal.BlendMode.BLEND_OPAQUE, unreal.BlendMode.BLEND_MASKED):
            return True
    return False


def check_materials(mesh, tag):
    if has_translucent_material(mesh):
        set_nanite(mesh, False)
        unreal.log("CONTACT-SETUP %s has translucent sections: Nanite off for this mesh" % tag)


def process(slug, kind):
    base = "/Game/Imported/%s/%s/StaticMeshes" % (pascal(slug), slug)
    if not unreal.EditorAssetLibrary.does_directory_exist(base):
        unreal.log_warning("CONTACT-SETUP missing %s" % base)
        return
    for path in unreal.EditorAssetLibrary.list_assets(base, recursive=False):
        mesh = unreal.EditorAssetLibrary.load_asset(path)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        name = mesh.get_name()
        action = kind
        clear_collision(mesh)
        if kind in ("tree", "shrub"):
            set_nanite(mesh, True)
            if kind == "tree" and name == "trunk":
                unreal.EditorStaticMeshLibrary.add_simple_collisions(mesh, unreal.ScriptingCollisionShapeType.CAPSULE)
                set_trace_flag(mesh, unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
                action = "tree-trunk:capsule"
        elif kind == "rock":
            set_nanite(mesh, True)
            unreal.EditorStaticMeshLibrary.add_simple_collisions(mesh, unreal.ScriptingCollisionShapeType.NDOP26)
            set_trace_flag(mesh, unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
        elif kind == "structure":
            set_nanite(mesh, True)
            set_trace_flag(mesh, unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        elif kind == "prop":
            unreal.EditorStaticMeshLibrary.add_simple_collisions(mesh, unreal.ScriptingCollisionShapeType.BOX)
            set_trace_flag(mesh, unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
        if kind in ("tree", "shrub", "rock", "structure"):
            check_materials(mesh, slug + "/" + name)
        unreal.EditorAssetLibrary.save_loaded_asset(mesh)
        unreal.log("CONTACT-SETUP %s %s -> %s" % (slug, name, action))


def ensure_foliage_master():
    """M_ImportedFoliage: masked, two-sided, lit. The Interchange glTF master does not wire the texture alpha into a mask
    when the blend mode is overridden to Masked (the cards render as opaque black quads), so foliage gets this master instead."""
    path = "/Game/Materials/M_ImportedFoliage"
    mel = unreal.MaterialEditingLibrary
    flat_normal = unreal.EditorAssetLibrary.load_asset("/Engine/EngineMaterials/DefaultNormal")
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mat = unreal.EditorAssetLibrary.load_asset(path)
        node = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_NORMAL)
        if node is not None and node.get_editor_property("texture") != flat_normal:
            node.set_editor_property("texture", flat_normal)   # a Normal-typed sampler needs a normal default or the material will not compile
            mel.recompile_material(mat)
            unreal.EditorAssetLibrary.save_loaded_asset(mat)
            unreal.log("CONTACT-SETUP patched M_ImportedFoliage default normal")
        return mat
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_ImportedFoliage", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("opacity_mask_clip_value", 0.45)
    for flag in ("used_with_instanced_static_meshes", "used_with_nanite", "used_with_static_lighting"):
        try:
            mat.set_editor_property(flag, True if flag != "used_with_static_lighting" else False)
        except Exception:
            pass
    col = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -700, -150)
    col.set_editor_property("parameter_name", "BaseColorTexture")
    nrm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -700, 150)
    nrm.set_editor_property("parameter_name", "NormalTexture")
    nrm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    nrm.set_editor_property("texture", flat_normal)
    rough = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -700, 400)
    rough.set_editor_property("parameter_name", "RoughnessFactor")
    rough.set_editor_property("default_value", 0.7)
    mel.connect_material_property(col, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(col, "A", unreal.MaterialProperty.MP_OPACITY_MASK)
    mel.connect_material_property(nrm, "RGB", unreal.MaterialProperty.MP_NORMAL)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT-SETUP created M_ImportedFoliage")
    return mat


def fix_alpha_masked_materials():
    """glTF alphaMode=MASK (leaves, needles, fences, decals) arrives as a translucent material. Re-parent it to the masked
    two-sided foliage master, which is what it is, renders correctly lit, and lets Nanite draw it."""
    fixed = 0
    master = ensure_foliage_master()
    for p in unreal.EditorAssetLibrary.list_assets("/Game/Imported", recursive=True):
        a = unreal.EditorAssetLibrary.load_asset(p)
        if not isinstance(a, unreal.MaterialInstanceConstant):
            continue
        mask = False
        for t in a.get_editor_property("scalar_parameter_values"):
            if str(t.get_editor_property("parameter_info").get_editor_property("name")) == "AlphaMode" and abs(t.get_editor_property("parameter_value") - 1.0) < 0.01:
                mask = True
        if not mask:
            continue
        ovr = a.get_editor_property("base_property_overrides")
        ovr.set_editor_property("override_blend_mode", True)
        ovr.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        ovr.set_editor_property("override_two_sided", True) if hasattr(ovr, "override_two_sided") else None
        try:
            ovr.set_editor_property("two_sided", True)
        except Exception:
            pass
        a.set_editor_property("base_property_overrides", ovr)
        a.set_editor_property("parent", master)
        unreal.MaterialEditingLibrary.update_material_instance(a)
        unreal.EditorAssetLibrary.save_loaded_asset(a)
        fixed += 1
        unreal.log("CONTACT-SETUP masked+two-sided %s" % a.get_name())
    unreal.log("CONTACT-SETUP %d alpha-masked materials fixed" % fixed)


fix_alpha_masked_materials()
for group, kind in ((TREES, "tree"), (SHRUBS, "shrub"), (ROCKS, "rock"), (STRUCTURES, "structure"), (PROPS, "prop")):
    for s in group:
        process(s, kind)
unreal.log("CONTACT-SETUP done")
