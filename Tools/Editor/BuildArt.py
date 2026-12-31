"""Generates every procedural texture asset and builds the master surface / terrain materials.

Run:  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript="Tools/Editor/BuildArt.py"
Re-runnable. Textures come from ContactProcTex (C++), nothing is downloaded.
"""
import unreal

mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
KINDS = ["Grass", "Soil", "Sand", "Gravel", "Concrete", "Asphalt", "Wood", "Metal", "Rock", "Snow", "Mud", "Plaster", "GunMetal", "Polymer", "Fabric", "Rubber"]


def tex(kind, suffix):
    return unreal.load_asset("/Game/Textures/T_%s_%s" % (kind, suffix))


def new_material(name, package="/Game/Materials"):
    path = package + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return tools.create_asset(name, package, unreal.Material, unreal.MaterialFactoryNew())


def scalar(mat, name, default, x, y):
    p = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    p.set_editor_property("parameter_name", name)
    p.set_editor_property("default_value", default)
    return p


def texture_object(mat, name, texture, x, y):
    p = mel.create_material_expression(mat, unreal.MaterialExpressionTextureObjectParameter, x, y)
    p.set_editor_property("parameter_name", name)
    if texture:
        p.set_editor_property("texture", texture)
    return p


def custom(mat, code, input_names, x, y, out=unreal.CustomMaterialOutputType.CMOT_FLOAT3):
    c = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property("code", code)
    c.set_editor_property("output_type", out)
    ins = []
    for n in input_names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    return c


def mask(mat, src, r, g, b, x, y):
    m = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, x, y)
    m.set_editor_property("r", r)
    m.set_editor_property("g", g)
    m.set_editor_property("b", b)
    mel.connect_material_expressions(src, "", m, "")
    return m


SMP = "#define SMP(T, UV) Texture2DSample(T, T##Sampler, UV)\n"

SURFACE_TRI = SMP + r"""
float3 w = pow(abs(WorldN), 4.0); w /= (w.x + w.y + w.z + 1e-4);
float2 uvX = WorldPos.yz / TileCm, uvY = WorldPos.xz / TileCm, uvZ = WorldPos.xy / TileCm;
float2 mX = WorldPos.zy / (TileCm * 5.37) + 0.37, mY = WorldPos.zx / (TileCm * 5.37) + 0.11, mZ = WorldPos.yx / (TileCm * 5.37) + 0.73;
"""

SURFACE_ALBEDO = SURFACE_TRI + r"""
float3 c = SMP(BaseTex, uvX).rgb * w.x + SMP(BaseTex, uvY).rgb * w.y + SMP(BaseTex, uvZ).rgb * w.z;
float3 m = SMP(BaseTex, mX).rgb * w.x + SMP(BaseTex, mY).rgb * w.y + SMP(BaseTex, mZ).rgb * w.z;
c = lerp(c, c * (m / max(dot(m, float3(0.333, 0.333, 0.333)), 0.02)) * 0.55 + c * 0.45, 0.55);
// Very large patches (tens of metres): the same texture sampled enormously stretched shifts hue and brightness, so open ground is not one flat colour.
float2 bigUV = WorldPos.xy / (TileCm * 47.0) + 0.5;
float3 big = SMP(BaseTex, bigUV).rgb * w.z + SMP(BaseTex, WorldPos.xz / (TileCm * 47.0)).rgb * w.y + SMP(BaseTex, WorldPos.yz / (TileCm * 47.0)).rgb * w.x;
float3 big2 = SMP(BaseTex, WorldPos.xy / (TileCm * 13.0) + 0.17).rgb;
float lc = max(dot(c, float3(0.333, 0.333, 0.333)), 0.004);
c = lerp(c, big * (lc / max(dot(big, float3(0.333, 0.333, 0.333)), 0.004)), 0.38 * w.z);
c *= lerp(0.78, 1.18, saturate(dot(big2, float3(0.333, 0.333, 0.333)) / 0.16)) * (1.0 - 0.0 * w.z);
return c * Tint;
"""

SURFACE_NORMAL = SURFACE_TRI + r"""
float3 nx = SMP(NormalTex, uvX).xyz * 2 - 1, ny = SMP(NormalTex, uvY).xyz * 2 - 1, nz = SMP(NormalTex, uvZ).xyz * 2 - 1;
nx.xy *= NormalStrength; ny.xy *= NormalStrength; nz.xy *= NormalStrength;
float3 axis = sign(WorldN);
nx = float3(nx.xy + WorldN.zy, abs(nx.z) * WorldN.x);
ny = float3(ny.xy + WorldN.xz, abs(ny.z) * WorldN.y);
nz = float3(nz.xy + WorldN.xy, abs(nz.z) * WorldN.z);
return normalize(nx.zyx * w.x + ny.xzy * w.y + nz.xyz * w.z);
"""

SURFACE_ORM = SURFACE_TRI + r"""
return SMP(ORMTex, uvX).rgb * w.x + SMP(ORMTex, uvY).rgb * w.y + SMP(ORMTex, uvZ).rgb * w.z;
"""


MPC_PATH = "/Game/Materials/MPC_ContactWeather"


def build_weather_collection():
    """Global weather parameters the materials read (ContactWeather writes Wetness every frame)."""
    name = "MPC_ContactWeather"
    if unreal.EditorAssetLibrary.does_asset_exist(MPC_PATH):
        mpc = unreal.load_asset(MPC_PATH)   # the materials that read it reference it, so it is updated in place rather than deleted
    else:
        mpc = tools.create_asset(name, "/Game/Materials", unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    wet = unreal.CollectionScalarParameter()
    wet.set_editor_property("parameter_name", "Wetness")
    wet.set_editor_property("default_value", 0.0)
    mpc.set_editor_property("scalar_parameters", [wet])
    unreal.EditorAssetLibrary.save_loaded_asset(mpc)
    unreal.log("CONTACT: built " + name)


def wetness(mat, x, y):
    """Returns (albedo_factor, roughness_factor) nodes: wet ground is darker and glossier. 0 wet = 1.0 for both."""
    mpc = unreal.load_asset(MPC_PATH)
    w = mel.create_material_expression(mat, unreal.MaterialExpressionCollectionParameter, x, y)
    w.set_editor_property("collection", mpc)
    w.set_editor_property("parameter_name", "Wetness")
    out = []
    for i, (wet_value, dy) in enumerate(((0.55, 0), (0.35, 120))):
        k = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, x + 200, y + dy)
        k.set_editor_property("const_a", 1.0)
        k.set_editor_property("const_b", wet_value)
        mel.connect_material_expressions(w, "", k, "Alpha")
        out.append(k)
    return out


def times(mat, a, b, x, y):
    m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, x, y)
    mel.connect_material_expressions(a, "", m, "A")
    mel.connect_material_expressions(b, "", m, "B")
    return m


def build_surface(name="M_ContactSurface", local=False):
    """local=True projects the texture in OBJECT space so it sticks to moving things (guns, vehicles, cloth)."""
    mat = new_material(name)
    mat.set_editor_property("tangent_space_normal", False)
    mat.set_editor_property("used_with_skeletal_mesh", local)
    pos = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1100, 0)
    nrm = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1100, 120)
    if local:
        tp = mel.create_material_expression(mat, unreal.MaterialExpressionTransformPosition, -950, 0)
        tp.set_editor_property("transform_source_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
        tp.set_editor_property("transform_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
        mel.connect_material_expressions(pos, "", tp, "")
        pos = tp
        tn = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, -950, 120)
        tn.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
        tn.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
        mel.connect_material_expressions(nrm, "", tn, "")
        nrm = tn
    tile = scalar(mat, "TileCm", 220.0, -1100, 240)
    strength = scalar(mat, "NormalStrength", 1.0, -1100, 340)
    tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1100, 440)
    tint.set_editor_property("parameter_name", "Tint")
    tint.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
    base = texture_object(mat, "BaseTex", tex("Concrete", "BC"), -1100, 560)
    norm = texture_object(mat, "NormalTex", tex("Concrete", "N"), -1100, 700)
    orm = texture_object(mat, "ORMTex", tex("Concrete", "ORM"), -1100, 840)

    def wire(node, pairs):
        for src, name in pairs:
            mel.connect_material_expressions(src, "", node, name)

    albedo = custom(mat, SURFACE_ALBEDO, ["BaseTex", "WorldPos", "WorldN", "TileCm", "Tint"], -500, 0)
    wire(albedo, [(base, "BaseTex"), (pos, "WorldPos"), (nrm, "WorldN"), (tile, "TileCm"), (tint, "Tint")])
    normal = custom(mat, SURFACE_NORMAL, ["NormalTex", "WorldPos", "WorldN", "TileCm", "NormalStrength"], -500, 300)
    wire(normal, [(norm, "NormalTex"), (pos, "WorldPos"), (nrm, "WorldN"), (tile, "TileCm"), (strength, "NormalStrength")])
    ormn = custom(mat, SURFACE_ORM, ["ORMTex", "WorldPos", "WorldN", "TileCm"], -500, 600)
    wire(ormn, [(orm, "ORMTex"), (pos, "WorldPos"), (nrm, "WorldN"), (tile, "TileCm")])

    out_normal = normal
    if local:
        back = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, -300, 300)
        back.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
        back.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        mel.connect_material_expressions(normal, "", back, "")
        out_normal = back
    wet_albedo, wet_rough = wetness(mat, -300, 1000)
    mel.connect_material_property(times(mat, albedo, wet_albedo, -100, 0), "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(out_normal, "", unreal.MaterialProperty.MP_NORMAL)
    mel.connect_material_property(mask(mat, ormn, True, False, False, -150, 560), "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    mel.connect_material_property(times(mat, mask(mat, ormn, False, True, False, -150, 640), wet_rough, 30, 640), "", unreal.MaterialProperty.MP_ROUGHNESS)
    metal_scale = scalar(mat, "MetalScale", 1.0, -300, 900)
    metal_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 30, 720)
    mel.connect_material_expressions(mask(mat, ormn, False, False, True, -150, 720), "", metal_mul, "A")
    mel.connect_material_expressions(metal_scale, "", metal_mul, "B")
    mel.connect_material_property(metal_mul, "", unreal.MaterialProperty.MP_METALLIC)   # MetalScale < 1 turns bare metal into painted metal
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT: built " + name)


TERRAIN_HEAD = SMP + r"""
float3 wt = float3(VColor.r, VColor.g, VColor.b);
wt = max(wt, 0.0001); wt /= (wt.x + wt.y + wt.z);
float2 uvA = WorldPos.xy / 260.0, uvB = WorldPos.xy / 1750.0 + 0.31, uvC = WorldPos.xy / 130.0;
float3 tw = pow(abs(WorldN), 4.0); tw /= (tw.x + tw.y + tw.z + 1e-4);
float2 rX = WorldPos.yz / 320.0, rY = WorldPos.xz / 320.0, rZ = WorldPos.xy / 320.0;
"""

TERRAIN_ALBEDO = TERRAIN_HEAD + r"""
float3 g = lerp(SMP(GrassBC, uvA).rgb, SMP(GrassBC, uvB).rgb, 0.45) * 1.0;
float3 g2 = SMP(GrassBC, uvC).rgb;
g = g * 0.7 + g2 * 0.3;
// Real ground is never one green: large patches of dry, lush and worn grass (value noise at 90 m and 22 m), less saturated than the raw texture.
float2 pm = WorldPos.xy / 9000.0; float2 ipm = floor(pm); float2 fpm = frac(pm); fpm = fpm * fpm * (3.0 - 2.0 * fpm);
float m00 = frac(sin(dot(ipm, float2(127.1, 311.7))) * 43758.5453), m10 = frac(sin(dot(ipm + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
float m01 = frac(sin(dot(ipm + float2(0, 1), float2(127.1, 311.7))) * 43758.5453), m11 = frac(sin(dot(ipm + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
float macroA = lerp(lerp(m00, m10, fpm.x), lerp(m01, m11, fpm.x), fpm.y);
float2 pn = WorldPos.xy / 2200.0 + 7.3; float2 ipn = floor(pn); float2 fpn = frac(pn); fpn = fpn * fpn * (3.0 - 2.0 * fpn);
float n00 = frac(sin(dot(ipn, float2(127.1, 311.7))) * 43758.5453), n10 = frac(sin(dot(ipn + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
float n01 = frac(sin(dot(ipn + float2(0, 1), float2(127.1, 311.7))) * 43758.5453), n11 = frac(sin(dot(ipn + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
float macroB = lerp(lerp(n00, n10, fpn.x), lerp(n01, n11, fpn.x), fpn.y);
float3 dryTint = float3(1.18, 1.02, 0.62), lushTint = float3(0.66, 0.86, 0.64), wornTint = float3(0.95, 0.84, 0.70);
float3 grassTint = lerp(lerp(dryTint, lushTint, smoothstep(0.25, 0.75, macroA)), wornTint, smoothstep(0.55, 0.9, macroB) * 0.6);
float luma = dot(g, float3(0.299, 0.587, 0.114));
g = lerp(float3(luma, luma, luma), g, 0.78) * grassTint * 0.82;
float3 s = lerp(SMP(SoilBC, uvA).rgb, SMP(SoilBC, uvB).rgb, 0.45);
float3 r = SMP(RockBC, rX).rgb * tw.x + SMP(RockBC, rY).rgb * tw.y + SMP(RockBC, rZ).rgb * tw.z;
return g * wt.x + s * wt.y + r * wt.z;
"""

TERRAIN_NORMAL = TERRAIN_HEAD + r"""
float2 g = lerp(SMP(GrassN, uvA).xy, SMP(GrassN, uvC).xy, 0.5) * 2 - 1;
float2 s = SMP(SoilN, uvA).xy * 2 - 1;
float2 rr = (SMP(RockN, rX).xy * tw.x + SMP(RockN, rY).xy * tw.y + SMP(RockN, rZ).xy * tw.z) * 2 - 1;
float2 d = g * wt.x + s * wt.y + rr * wt.z;
float3 n = normalize(WorldN + float3(-d.x, -d.y, 0) * 0.9);
return n;
"""

TERRAIN_ORM = TERRAIN_HEAD + r"""
float3 g = SMP(GrassORM, uvA).rgb, s = SMP(SoilORM, uvA).rgb;
float3 r = SMP(RockORM, rX).rgb * tw.x + SMP(RockORM, rY).rgb * tw.y + SMP(RockORM, rZ).rgb * tw.z;
return g * wt.x + s * wt.y + r * wt.z;
"""


def build_terrain():
    mat = new_material("M_ContactTerrain")
    mat.set_editor_property("tangent_space_normal", False)
    pos = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1200, 0)
    nrm = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1200, 120)
    vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -1200, 240)
    objs = {}
    y = 400
    for layer, kind in (("Grass", "Grass"), ("Soil", "Soil"), ("Rock", "Rock")):
        for suffix, short in (("BC", "BC"), ("N", "N"), ("ORM", "ORM")):
            objs[layer + short] = texture_object(mat, layer + short, tex(kind, suffix), -1200, y)
            y += 130

    def node(code, tex_names, y0):
        names = tex_names + ["WorldPos", "WorldN", "VColor"]
        c = custom(mat, code, names, -500, y0)
        for t in tex_names:
            mel.connect_material_expressions(objs[t], "", c, t)
        mel.connect_material_expressions(pos, "", c, "WorldPos")
        mel.connect_material_expressions(nrm, "", c, "WorldN")
        mel.connect_material_expressions(vc, "", c, "VColor")
        return c

    albedo = node(TERRAIN_ALBEDO, ["GrassBC", "SoilBC", "RockBC"], 0)
    normal = node(TERRAIN_NORMAL, ["GrassN", "SoilN", "RockN"], 300)
    ormn = node(TERRAIN_ORM, ["GrassORM", "SoilORM", "RockORM"], 600)
    wet_albedo, wet_rough = wetness(mat, -300, 1000)
    mel.connect_material_property(times(mat, albedo, wet_albedo, -100, 0), "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL)
    mel.connect_material_property(mask(mat, ormn, True, False, False, -150, 560), "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    mel.connect_material_property(times(mat, mask(mat, ormn, False, True, False, -150, 640), wet_rough, 30, 640), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(mask(mat, ormn, False, False, True, -150, 720), "", unreal.MaterialProperty.MP_METALLIC)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT: built M_ContactTerrain")


def instances():
    """One material instance per surface kind (what gameplay code picks)."""
    master = unreal.load_asset("/Game/Materials/M_ContactSurface")
    tints = {"Grass": (0.66, 0.60, 0.36)}
    for kind in KINDS:
        name = "MI_" + kind
        path = "/Game/Materials/" + name
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            unreal.EditorAssetLibrary.delete_asset(path)
        mi = tools.create_asset(name, "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mi.set_editor_property("parent", master)
        mel.set_material_instance_texture_parameter_value(mi, "BaseTex", tex(kind, "BC"))
        mel.set_material_instance_texture_parameter_value(mi, "NormalTex", tex(kind, "N"))
        mel.set_material_instance_texture_parameter_value(mi, "ORMTex", tex(kind, "ORM"))
        tile = {"Gravel": 120.0, "Sand": 160.0, "Wood": 180.0, "Metal": 160.0, "Fabric": 40.0, "Polymer": 30.0, "GunMetal": 30.0, "Rubber": 40.0}.get(kind, 220.0)
        mel.set_material_instance_scalar_parameter_value(mi, "TileCm", tile)
        tn = tints.get(kind, (1, 1, 1))
        mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(tn[0], tn[1], tn[2], 1))
        mel.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi)
    unreal.log("CONTACT: built %d material instances" % len(KINDS))


PRECIP_WPO = r"""
// Each instance's rest position is stored as custom data. It falls, drifts with the wind, and wraps around the camera so the
// pool of instances always fills the box around the viewer. Nothing is updated on the CPU.
float3 L = float3(D0, D1, D2);
float R = HalfBox;
float3 vel = float3(Drift.x, Drift.y, -Fall);
float3 flut = Flutter * 38.0 * float3(sin(Tm * 1.7 + L.y * 0.013), cos(Tm * 1.3 + L.x * 0.011), 0.0);
float3 p = L + vel * Tm + flut;
float3 rel = frac((p - Cam) / (2.0 * R) + 0.5) * 2.0 * R - R;
float3 local = VtxWorld - (Cam + L);
// A drop is a fraction of a pixel wide at a few metres, so the rasteriser would lose most of it. Widen it with distance so it is always
// about 1.5 pixels across (rain widens sideways only; snow flakes grow evenly).
float dist = length(rel);
float s = max(lerp(1.0, 0.0, Flutter), min(dist * 0.0042 / max(MeshW, 0.01), lerp(1.15, 1.0e6, Flutter)));   // distant rain stays a thin streak instead of widening into a bar; snow keeps its sizing   // flakes (Flutter=1) also shrink: their mesh is oversized so the renderer does not cull it as sub-pixel
local *= lerp(float3(s, s, 1.0), float3(s, s, s), Flutter);
local.xy -= Drift.xy / max(Fall, 1.0) * local.z;   // streaks lean along the fall direction
return (Cam + rel + local) - VtxWorld;
"""

PRECIP_OPACITY = r"""
float3 L = float3(D0, D1, D2);
float R = HalfBox;
float3 vel = float3(Drift.x, Drift.y, -Fall);
float3 flut = Flutter * 38.0 * float3(sin(Tm * 1.7 + L.y * 0.013), cos(Tm * 1.3 + L.x * 0.011), 0.0);
float3 p = L + vel * Tm + flut;
float3 rel = frac((p - Cam) / (2.0 * R) + 0.5) * 2.0 * R - R;
float3 a = abs(rel) / R;
float edge = 1.0 - smoothstep(0.72, 1.0, max(a.x, max(a.y, a.z)));
float nearFade = smoothstep(150.0, 600.0, length(rel));       // nothing right in front of the lens
float keep = step(Rnd, Intensity);                            // density follows the precipitation rate
return edge * nearFade * keep * Alpha;
"""


def build_precip():
    """Rain streaks and snow flakes: unlit, translucent, moved entirely in the vertex shader (see ContactPrecipitation)."""
    mat = new_material("M_ContactPrecip")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    for prop in ("used_with_instanced_static_meshes",):
        try:
            mat.set_editor_property(prop, True)
        except Exception as e:  # property name differs between engine versions; ISM works through the usage check otherwise
            unreal.log_warning("CONTACT: could not set %s: %s" % (prop, e))

    # The instances are moved far from where the renderer thinks they are: tell it, or it culls them by their rest position.
    for prop, value in (("always_evaluate_world_position_offset", True), ("max_world_position_offset_displacement", 5000.0)):
        try:
            mat.set_editor_property(prop, value)
        except Exception as e:
            unreal.log_warning("CONTACT: could not set %s: %s" % (prop, e))

    def custom_data(i, y):
        n = mel.create_material_expression(mat, unreal.MaterialExpressionPerInstanceCustomData, -900, y)
        n.set_editor_property("data_index", i)
        return n

    d = [custom_data(i, -400 + i * 100) for i in range(3)]
    cam = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -900, 0)
    cam.set_editor_property("parameter_name", "CameraPos")
    drift = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -900, 120)
    drift.set_editor_property("parameter_name", "DriftCmS")
    half = scalar(mat, "HalfBoxCm", 1200.0, -900, 240)
    fall = scalar(mat, "FallCmS", 900.0, -900, 340)
    flutter = scalar(mat, "Flutter", 0.0, -900, 440)
    intensity = scalar(mat, "Intensity", 0.0, -900, 540)
    bright = scalar(mat, "Brightness", 3.0, -900, 640)
    alpha = scalar(mat, "Alpha", 0.35, -900, 740)
    tm = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -900, 840)
    rnd = mel.create_material_expression(mat, unreal.MaterialExpressionPerInstanceRandom, -900, 940)
    vtx = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -900, 1040)

    def node(code, names, out, x, y):
        c = custom(mat, code, names, x, y, out)
        return c

    common = ["D0", "D1", "D2", "Cam", "Drift", "HalfBox", "Fall", "Flutter", "Tm"]
    wpo_code = PRECIP_WPO
    import os as _os
    _m = _os.environ.get("CONTACT_PRECIP_DEBUG", "")
    if _m == "5":
        wpo_code = wpo_code.replace("return (Cam + rel + local) - VtxWorld;", "return (Cam + L + local) - VtxWorld;")
    elif _m == "7":
        wpo_code = wpo_code.replace("return (Cam + rel + local) - VtxWorld;", "return (Cam + L + local) - VtxWorld + (rel - L) * 0.0 + float3(0, 0, 500);")
    elif _m == "8":
        wpo_code = wpo_code.replace("return (Cam + rel + local) - VtxWorld;", "return (Cam + rel + local) - VtxWorld + float3(0, 0, 0.0 * Tm);").replace("float s = max(lerp(1.0, 0.0, Flutter), min(dist * 0.0042 / max(MeshW, 0.01), lerp(1.15, 1.0e6, Flutter)));   // distant rain stays a thin streak instead of widening into a bar; snow keeps its sizing   // flakes (Flutter=1) also shrink: their mesh is oversized so the renderer does not cull it as sub-pixel", "float s = 12.0;")
    elif _m == "6":
        wpo_code = wpo_code.replace("return (Cam + rel + local) - VtxWorld;", "return (Cam + rel + (VtxWorld - (Cam + L))) - VtxWorld;")
    wpo = node(wpo_code, common + ["VtxWorld", "MeshW"], unreal.CustomMaterialOutputType.CMOT_FLOAT3, -300, 0)
    op = node(PRECIP_OPACITY, common + ["Intensity", "Rnd", "Alpha"], unreal.CustomMaterialOutputType.CMOT_FLOAT1, -300, 500)
    for target in (wpo, op):
        for src, name in ((d[0], "D0"), (d[1], "D1"), (d[2], "D2"), (cam, "Cam"), (drift, "Drift"), (half, "HalfBox"), (fall, "Fall"), (flutter, "Flutter"), (tm, "Tm")):
            mel.connect_material_expressions(src, "", target, name)
    mel.connect_material_expressions(vtx, "", wpo, "VtxWorld")
    mel.connect_material_expressions(scalar(mat, "MeshWidthCm", 0.6, -900, 1140), "", wpo, "MeshW")
    mel.connect_material_expressions(intensity, "", op, "Intensity")
    mel.connect_material_expressions(rnd, "", op, "Rnd")
    mel.connect_material_expressions(alpha, "", op, "Alpha")

    tint = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -300, 800)
    tint.set_editor_property("constant", unreal.LinearColor(0.72, 0.8, 0.95, 1.0))
    emissive = times(mat, tint, bright, -100, 800)
    import os
    dbg = os.environ.get("CONTACT_PRECIP_DEBUG", "")
    if dbg != "1":
        mel.connect_material_property(wpo, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    if dbg == "2":
        one = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -100, 500)
        one.set_editor_property("r", 1.0)
        mel.connect_material_property(one, "", unreal.MaterialProperty.MP_OPACITY)
    else:
        mel.connect_material_property(op, "", unreal.MaterialProperty.MP_OPACITY)
    mel.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT: built M_ContactPrecip")


def build_face_mask():
    """Opaque unlit marker material. Colour-hidden by FaceMarker.bRenderInMainPass=false (custom depth only).
    UE 5.8 Python does not expose allow_custom_depth_writes, so translucent opacity-0 is not used."""
    mat = new_material("M_FaceMask")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    zero = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 0)
    zero.set_editor_property("r", 0.0)
    mel.connect_material_property(zero, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT: built M_FaceMask (opaque; colour-hidden by bRenderInMainPass=false)")


def build_obj_glass():
    """See-through glass for scope lenses and vehicle windows. Opaque MI_Obj_Glass (Polymer) blocked ADS."""
    mat = new_material("M_Obj_Glass")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", True)
    try:
        mat.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    except Exception as e:
        unreal.log_warning("CONTACT: could not set translucency lighting: %s" % e)

    tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -400, 0)
    tint.set_editor_property("parameter_name", "Tint")
    tint.set_editor_property("default_value", unreal.LinearColor(0.55, 0.68, 0.78, 1.0))
    opacity = scalar(mat, "Opacity", 0.03, -400, 120)
    rough = scalar(mat, "Roughness", 0.08, -400, 220)
    metal = scalar(mat, "Metallic", 0.0, -400, 320)
    spec = scalar(mat, "Specular", 0.65, -400, 420)

    mel.connect_material_property(tint, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    mel.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)

    path = "/Game/Materials/MI_Obj_Glass"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    mi = tools.create_asset("MI_Obj_Glass", "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", mat)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(0.55, 0.68, 0.78, 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Opacity", 0.03)
    mel.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi)
    unreal.log("CONTACT: built translucent M_Obj_Glass / MI_Obj_Glass")


def object_instances():
    """Object-space variants for things that move: weapons, vehicles, cloth, debris."""
    master = unreal.load_asset("/Game/Materials/M_ContactObject")
    specs = [
        ("Obj_GunMetal", "GunMetal", 28.0, (1, 1, 1)),
        ("Obj_Polymer", "Polymer", 24.0, (1, 1, 1)),
        ("Obj_Paint", "Metal", 90.0, (0.16, 0.2, 0.09)),      # olive-drab painted steel
        ("Obj_Rubber", "Rubber", 40.0, (1, 1, 1)),
        ("Obj_Fabric", "Fabric", 60.0, (1, 1, 1)),
        ("Obj_Flag", "Fabric", 400.0, (0.8, 0.05, 0.04)),
        ("Obj_Brick", "Plaster", 90.0, (0.85, 0.42, 0.30)),
        # Obj_Glass is built by build_obj_glass() as a real translucent master — not an opaque Polymer tint.
        ("Obj_Bark", "Wood", 70.0, (0.16, 0.14, 0.12)),
        ("Obj_Foliage", "Grass", 55.0, (0.40, 0.50, 0.26)),
        ("Obj_Conifer", "Grass", 45.0, (0.14, 0.21, 0.14)),
        ("Obj_Rock", "Rock", 160.0, (0.9, 0.88, 0.84)),
    ]
    for name, kind, tile, tint in specs:
        path = "/Game/Materials/MI_" + name
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            unreal.EditorAssetLibrary.delete_asset(path)
        mi = tools.create_asset("MI_" + name, "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mi.set_editor_property("parent", master)
        mel.set_material_instance_texture_parameter_value(mi, "BaseTex", tex(kind, "BC"))
        mel.set_material_instance_texture_parameter_value(mi, "NormalTex", tex(kind, "N"))
        mel.set_material_instance_texture_parameter_value(mi, "ORMTex", tex(kind, "ORM"))
        mel.set_material_instance_scalar_parameter_value(mi, "TileCm", tile)
        mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(tint[0], tint[1], tint[2], 1))
        if name in ("Obj_Paint",):
            mel.set_material_instance_scalar_parameter_value(mi, "MetalScale", 0.05)   # painted steel is a dielectric: no bare-metal mirror
        mel.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi)
    unreal.log("CONTACT: built object material instances")


def build_uniform():
    """Fatigues for the skinned mannequin. The mannequin's UVs are not a usable unwrap, so this is the object-space cloth material
    (component-local projection: fine weave detail, tiny swim under limb motion) tinted olive."""
    master = unreal.load_asset("/Game/Materials/M_ContactObject")
    for name, rgb in (("MI_Uniform_Body", (0.40, 0.44, 0.26)), ("MI_Uniform_Torso", (0.36, 0.40, 0.23))):
        path = "/Game/Materials/" + name
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            unreal.EditorAssetLibrary.delete_asset(path)
        mi = tools.create_asset(name, "/Game/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mi.set_editor_property("parent", master)
        mel.set_material_instance_texture_parameter_value(mi, "BaseTex", tex("Fabric", "BC"))
        mel.set_material_instance_texture_parameter_value(mi, "NormalTex", tex("Fabric", "N"))
        mel.set_material_instance_texture_parameter_value(mi, "ORMTex", tex("Fabric", "ORM"))
        mel.set_material_instance_scalar_parameter_value(mi, "TileCm", 14.0)
        mel.set_material_instance_scalar_parameter_value(mi, "MetalScale", 0.0)
        mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1))
        mel.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi)
    unreal.log("CONTACT: built uniform material instances")

if not unreal.EditorAssetLibrary.does_directory_exist("/Game/Textures"):
    unreal.EditorAssetLibrary.make_directory("/Game/Textures")
if not unreal.EditorAssetLibrary.does_directory_exist("/Game/Materials"):
    unreal.EditorAssetLibrary.make_directory("/Game/Materials")

if not unreal.EditorAssetLibrary.does_asset_exist("/Game/Textures/T_Grass_BC"):
    n = unreal.ContactProcTexLibrary.generate_all_texture_assets(1024)
    unreal.log("CONTACT: generated %d texture assets" % n)
else:
    unreal.log("CONTACT: textures already exist, skipping generation (delete /Game/Textures to regenerate)")

build_weather_collection()
build_surface()
build_surface("M_ContactObject", True)
build_terrain()
instances()
object_instances()
build_obj_glass()
build_face_mask()
build_uniform()
build_precip()
