"""Adds parallax occlusion mapping, height-driven puddles and micro-detail to the existing surface masters, in place.

Edits /Game/Materials/M_ContactSurface, M_ContactObject and M_ContactTerrain without deleting them, so every reference
from meshes, code and instances stays intact. Re-runnable: nodes it created earlier are replaced.

Run (editor closed):
  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=<absolute path>/Tools/Editor/UpgradeSurfaceMaterials.py
"""
import unreal

mel = unreal.MaterialEditingLibrary
MPC_PATH = "/Game/Materials/MPC_ContactWeather"
TAG = "ContactPhotoreal"

SMP = "#define SMP(T, UV) Texture2DSampleLevel(T, T##Sampler, UV, Mip)\n"

# Parallax occlusion mapping on one planar projection. UV is shifted along the view ray until the ray meets the height field.
# The march uses a fixed mip so the loop has no derivative problems, and it is skipped beyond ParallaxFadeCm.
POM = r"""
#define POM(T, UV, VXY, VN, AMT, OUT) \
{ \
    OUT = UV; \
    float pomAmt = (AMT) * PomFade; \
    if (pomAmt > 1e-5) { \
        const int Steps = 10; \
        float layer = 1.0 / Steps; \
        float2 duv = (VXY) / max(abs(VN), 0.30) * pomAmt * layer; \
        float2 cuv = UV; \
        float rayDepth = 0.0; \
        float surf = 1.0 - Texture2DSampleLevel(T, T##Sampler, cuv, Mip).r; \
        float prevSurf = surf; \
        float prevDepth = 0.0; \
        float2 prevUV = cuv; \
        [loop] for (int i = 0; i < Steps; ++i) { \
            if (rayDepth >= surf) break; \
            prevUV = cuv; prevSurf = surf; prevDepth = rayDepth; \
            cuv -= duv; \
            rayDepth += layer; \
            surf = 1.0 - Texture2DSampleLevel(T, T##Sampler, cuv, Mip).r; \
        } \
        float after = surf - rayDepth; \
        float before = prevSurf - prevDepth; \
        float wgt = saturate(after / min(after - before, -1e-4)); \
        OUT = lerp(cuv, prevUV, wgt); \
    } \
}
"""

# Shared setup for the triplanar surface: projection weights, parallax-shifted UVs and the distance fade.
SURFACE_SETUP = SMP + POM + r"""
float3 w = pow(abs(WorldN), 4.0); w /= (w.x + w.y + w.z + 1e-4);
float Mip = clamp(log2(max(CamDist, 1.0) / max(TileCm, 1.0) * 0.004 * 4096.0 / 1024.0), 0.0, 8.0);
float PomFade = Parallax * (1.0 - smoothstep(ParallaxFadeCm * 0.45, ParallaxFadeCm, CamDist));
float2 uvX = WorldPos.yz / TileCm, uvY = WorldPos.xz / TileCm, uvZ = WorldPos.xy / TileCm;
float amt = ParallaxDepthCm / max(TileCm, 1.0);
float2 pX, pY, pZ;
POM(HeightTex, uvX, ViewDir.yz, ViewDir.x, amt, pX)
POM(HeightTex, uvY, ViewDir.xz, ViewDir.y, amt, pY)
POM(HeightTex, uvZ, ViewDir.xy, ViewDir.z, amt, pZ)
uvX = pX; uvY = pY; uvZ = pZ;
float2 mX = WorldPos.zy / (TileCm * 5.37) + 0.37, mY = WorldPos.zx / (TileCm * 5.37) + 0.11, mZ = WorldPos.yx / (TileCm * 5.37) + 0.73;
float hgt = SMP(HeightTex, uvX).r * w.x + SMP(HeightTex, uvY).r * w.y + SMP(HeightTex, uvZ).r * w.z;
// Water collects in the low parts of the height field on surfaces that face up, in patches rather than everywhere.
float up = smoothstep(0.94, 0.995, WorldN.z);
float2 pq = WorldPos.xy / 190.0;
float patch = 0.5 + 0.25 * sin(pq.x * 1.7 + sin(pq.y * 1.3)) + 0.25 * sin(pq.y * 2.1 + pq.x * 0.6 + 1.7);
float puddleLevel = lerp(0.15, 0.62, saturate(Wetness)) * smoothstep(0.25, 0.75, patch);
float puddle = 0.55 * saturate(Wetness * 1.4) * up * (1.0 - smoothstep(puddleLevel - 0.06, puddleLevel + 0.04, hgt)) * step(0.02, Wetness) * PuddleAmount;
float damp = saturate(Wetness);
"""

SURFACE_ALBEDO = SURFACE_SETUP + r"""
float3 c = SMP(BaseTex, uvX).rgb * w.x + SMP(BaseTex, uvY).rgb * w.y + SMP(BaseTex, uvZ).rgb * w.z;
float3 m = SMP(BaseTex, mX).rgb * w.x + SMP(BaseTex, mY).rgb * w.y + SMP(BaseTex, mZ).rgb * w.z;
c = lerp(c, c * (m / max(dot(m, float3(0.333, 0.333, 0.333)), 0.02)) * 0.55 + c * 0.45, 0.55);
float2 bigUV = WorldPos.xy / (TileCm * 47.0) + 0.5;
float3 big = SMP(BaseTex, bigUV).rgb * w.z + SMP(BaseTex, WorldPos.xz / (TileCm * 47.0)).rgb * w.y + SMP(BaseTex, WorldPos.yz / (TileCm * 47.0)).rgb * w.x;
float3 big2 = SMP(BaseTex, WorldPos.xy / (TileCm * 13.0) + 0.17).rgb;
float lc = max(dot(c, float3(0.333, 0.333, 0.333)), 0.004);
c = lerp(c, big * (lc / max(dot(big, float3(0.333, 0.333, 0.333)), 0.004)), 0.38 * w.z);
c *= lerp(0.78, 1.18, saturate(dot(big2, float3(0.333, 0.333, 0.333)) / 0.16));
// Fine grain close to the lens: the same scan sampled at a much smaller scale adds pores and fibres the 4K map cannot hold at this tiling.
float2 dX = uvX * 7.3 + 0.21, dY = uvY * 7.3 + 0.47, dZ = uvZ * 7.3 + 0.13;
float3 det = SMP(BaseTex, dX).rgb * w.x + SMP(BaseTex, dY).rgb * w.y + SMP(BaseTex, dZ).rgb * w.z;
float dl = dot(det, float3(0.333, 0.333, 0.333)) / max(dot(c, float3(0.333, 0.333, 0.333)), 0.01);
float near = 1.0 - smoothstep(150.0, 900.0, CamDist);
c *= lerp(1.0, clamp(dl, 0.6, 1.4), 0.35 * near * DetailAmount);
// Damp surfaces darken; standing water darkens them further.
c *= lerp(1.0, 0.62, damp);
c *= lerp(1.0, 0.55, puddle);
return c * Tint;
"""

SURFACE_NORMAL = SURFACE_SETUP + r"""
float3 nx = SMP(NormalTex, uvX).xyz * 2 - 1, ny = SMP(NormalTex, uvY).xyz * 2 - 1, nz = SMP(NormalTex, uvZ).xyz * 2 - 1;
float near = 1.0 - smoothstep(150.0, 900.0, CamDist);
float3 dx = SMP(NormalTex, uvX * 7.3 + 0.21).xyz * 2 - 1, dy = SMP(NormalTex, uvY * 7.3 + 0.47).xyz * 2 - 1, dz = SMP(NormalTex, uvZ * 7.3 + 0.13).xyz * 2 - 1;
float dk = 0.45 * near * DetailAmount;
nx.xy += dx.xy * dk; ny.xy += dy.xy * dk; nz.xy += dz.xy * dk;
nx.xy *= NormalStrength; ny.xy *= NormalStrength; nz.xy *= NormalStrength;
float3 axis = sign(WorldN);
nx = float3(nx.xy + WorldN.zy, abs(nx.z) * WorldN.x);
ny = float3(ny.xy + WorldN.xz, abs(ny.z) * WorldN.y);
nz = float3(nz.xy + WorldN.xy, abs(nz.z) * WorldN.z);
float3 n = normalize(nx.zyx * w.x + ny.xzy * w.y + nz.xyz * w.z);
// A puddle is a flat water surface.
return normalize(lerp(n, normalize(WorldN), puddle * 0.92));
"""

SURFACE_ORM = SURFACE_SETUP + r"""
float3 o = SMP(ORMTex, uvX).rgb * w.x + SMP(ORMTex, uvY).rgb * w.y + SMP(ORMTex, uvZ).rgb * w.z;
// Wet pores fill with water and become smoother; puddles are almost mirrors with the roughness of rippled water.
o.g *= lerp(1.0, 0.45, damp);
o.g = lerp(o.g, 0.14, puddle);
o.r = lerp(o.r, 1.0, puddle * 0.5);
return float4(o, puddle);
"""

TERRAIN_HEAD = SMP + POM + r"""
float3 wt = float3(VColor.r, VColor.g, VColor.b);
wt = max(wt, 0.0001); wt /= (wt.x + wt.y + wt.z);
float Mip = clamp(log2(max(CamDist, 1.0) / 260.0 * 0.004 * 4096.0 / 1024.0), 0.0, 8.0);
float PomFade = Parallax * (1.0 - smoothstep(700.0, 1600.0, CamDist));
float2 uvA = WorldPos.xy / 260.0, uvB = WorldPos.xy / 1750.0 + 0.31, uvC = WorldPos.xy / 130.0;
float2 pA, pC;
POM(GrassH, uvA, ViewDir.xy, ViewDir.z, 1.6 / 260.0 * wt.x + 3.0 / 260.0 * wt.y, pA)
POM(GrassH, uvC, ViewDir.xy, ViewDir.z, 1.2 / 130.0, pC)
uvA = lerp(WorldPos.xy / 260.0, pA, saturate(wt.x + wt.y));
uvC = pC;
float3 tw = pow(abs(WorldN), 4.0); tw /= (tw.x + tw.y + tw.z + 1e-4);
float2 rX = WorldPos.yz / 320.0, rY = WorldPos.xz / 320.0, rZ = WorldPos.xy / 320.0;
float hgt = SMP(GrassH, uvA).r * wt.x + SMP(SoilH, uvA).r * wt.y + SMP(RockH, rZ).r * wt.z;
float up = smoothstep(0.94, 0.995, WorldN.z);
float2 pq = WorldPos.xy / 230.0;
float patch = 0.5 + 0.25 * sin(pq.x * 1.7 + sin(pq.y * 1.3)) + 0.25 * sin(pq.y * 2.1 + pq.x * 0.6 + 1.7);
float puddleLevel = lerp(0.12, 0.58, saturate(Wetness)) * smoothstep(0.25, 0.75, patch);
// Grass holds water in its blades rather than as open pools, so puddles favour soil and rock.
float puddle = 0.4 * saturate(Wetness * 1.4) * up * (1.0 - smoothstep(puddleLevel - 0.06, puddleLevel + 0.04, hgt)) * step(0.02, Wetness) * lerp(0.15, 1.0, saturate(wt.y + wt.z));
float damp = saturate(Wetness);
"""

TERRAIN_ALBEDO = TERRAIN_HEAD + r"""
// The 17.5 m sample only breaks up repetition; a heavy share of it smeared the photographed detail of the ground.
float3 g = lerp(SMP(GrassBC, uvA).rgb, SMP(GrassBC, uvB).rgb, 0.15) * 1.0;
float3 g2 = SMP(GrassBC, uvC).rgb;
g = g * 0.7 + g2 * 0.3;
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
float3 s = lerp(SMP(SoilBC, uvA).rgb, SMP(SoilBC, uvB).rgb, 0.15);
float3 r = SMP(RockBC, rX).rgb * tw.x + SMP(RockBC, rY).rgb * tw.y + SMP(RockBC, rZ).rgb * tw.z;
float3 c = g * wt.x + s * wt.y + r * wt.z;
float near = 1.0 - smoothstep(150.0, 900.0, CamDist);
float3 det = SMP(GrassBC, uvA * 6.1 + 0.2).rgb * wt.x + SMP(SoilBC, uvA * 6.1 + 0.2).rgb * wt.y + SMP(RockBC, rZ * 6.1 + 0.2).rgb * wt.z;
float dl = dot(det, float3(0.333, 0.333, 0.333)) / max(dot(c, float3(0.333, 0.333, 0.333)), 0.01);
c *= lerp(1.0, clamp(dl, 0.6, 1.4), 0.35 * near);
c *= lerp(1.0, 0.62, damp);
c *= lerp(1.0, 0.55, puddle);
return c;
"""

TERRAIN_NORMAL = TERRAIN_HEAD + r"""
float2 g = lerp(SMP(GrassN, uvA).xy, SMP(GrassN, uvC).xy, 0.5) * 2 - 1;
float2 s = SMP(SoilN, uvA).xy * 2 - 1;
float2 rr = (SMP(RockN, rX).xy * tw.x + SMP(RockN, rY).xy * tw.y + SMP(RockN, rZ).xy * tw.z) * 2 - 1;
float2 d = g * wt.x + s * wt.y + rr * wt.z;
float near = 1.0 - smoothstep(150.0, 900.0, CamDist);
float2 dn = (SMP(GrassN, uvA * 6.1 + 0.2).xy * wt.x + SMP(SoilN, uvA * 6.1 + 0.2).xy * wt.y + SMP(RockN, rZ * 6.1 + 0.2).xy * wt.z) * 2 - 1;
d += dn * 0.4 * near;
float3 n = normalize(WorldN + float3(-d.x, -d.y, 0) * 0.9);
return normalize(lerp(n, float3(0, 0, 1), puddle * 0.92));
"""

TERRAIN_ORM = TERRAIN_HEAD + r"""
float3 g = SMP(GrassORM, uvA).rgb, s = SMP(SoilORM, uvA).rgb;
float3 r = SMP(RockORM, rX).rgb * tw.x + SMP(RockORM, rY).rgb * tw.y + SMP(RockORM, rZ).rgb * tw.z;
float3 o = g * wt.x + s * wt.y + r * wt.z;
o.g *= lerp(1.0, 0.5, damp);
o.g = lerp(o.g, 0.14, puddle);
return o;
"""


def collection_param(mat, name, x, y):
    mpc = unreal.load_asset(MPC_PATH)
    n = mel.create_material_expression(mat, unreal.MaterialExpressionCollectionParameter, x, y)
    n.set_editor_property("collection", mpc)
    n.set_editor_property("parameter_name", name)
    return n


def scalar(mat, name, default, x, y):
    p = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    p.set_editor_property("parameter_name", name)
    p.set_editor_property("default_value", default)
    p.set_editor_property("desc", TAG)
    return p


def texture_object(mat, name, texture, x, y):
    p = mel.create_material_expression(mat, unreal.MaterialExpressionTextureObjectParameter, x, y)
    p.set_editor_property("parameter_name", name)
    p.set_editor_property("desc", TAG)
    if texture:
        p.set_editor_property("texture", texture)
    return p


def find_param(mat, name):
    for e in mel.get_material_expressions(mat):
        try:
            if str(e.get_editor_property("parameter_name")) == name:
                return e
        except Exception:
            pass
    return None


def remove_previous(mat):
    for e in list(mel.get_material_expressions(mat)):
        try:
            if e.get_editor_property("desc") == TAG:
                mel.delete_material_expression(mat, e)
        except Exception:
            pass


def set_inputs(node, names):
    ins = []
    for n in names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    node.set_editor_property("inputs", ins)


def custom_nodes(mat):
    return [e for e in mel.get_material_expressions(mat) if isinstance(e, unreal.MaterialExpressionCustom)]


def ensure_collection():
    mpc = unreal.load_asset(MPC_PATH)
    params = list(mpc.get_editor_property("scalar_parameters"))
    names = [str(p.get_editor_property("parameter_name")) for p in params]
    if "Parallax" not in names:
        p = unreal.CollectionScalarParameter()
        p.set_editor_property("parameter_name", "Parallax")
        p.set_editor_property("default_value", 1.0)
        params.append(p)
        mpc.set_editor_property("scalar_parameters", params)
        unreal.EditorAssetLibrary.save_loaded_asset(mpc)
    return mpc


def add_common_inputs(mat, local):
    view = mel.create_material_expression(mat, unreal.MaterialExpressionCameraVectorWS, -1500, 1150)
    view.set_editor_property("desc", TAG)
    if local:
        tv = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, -1350, 1150)
        tv.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
        tv.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
        tv.set_editor_property("desc", TAG)
        mel.connect_material_expressions(view, "", tv, "")
        view = tv
    depth = mel.create_material_expression(mat, unreal.MaterialExpressionPixelDepth, -1500, 1260)
    depth.set_editor_property("desc", TAG)
    parallax = collection_param(mat, "Parallax", -1500, 1360)
    parallax.set_editor_property("desc", TAG)
    wet = find_param(mat, "Wetness")
    return view, depth, parallax, wet


def upgrade_surface(path, local):
    mat = unreal.load_asset(path)
    remove_previous(mat)
    nodes = custom_nodes(mat)
    by_output = {}
    for prop, key in ((unreal.MaterialProperty.MP_BASE_COLOR, "albedo"), (unreal.MaterialProperty.MP_NORMAL, "normal"),
                      (unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, "orm"), (unreal.MaterialProperty.MP_ROUGHNESS, "orm"),
                      (unreal.MaterialProperty.MP_METALLIC, "orm")):
        n = mel.get_material_property_input_node(mat, prop)
        # Walk back through multiply/mask/transform nodes to the custom node.
        seen = 0
        while n is not None and not isinstance(n, unreal.MaterialExpressionCustom) and seen < 6:
            inputs = mel.get_inputs_for_material_expression(mat, n)
            n = next((i for i in inputs if i is not None), None)
            seen += 1
        if isinstance(n, unreal.MaterialExpressionCustom):
            by_output[key] = n
    unreal.log("CONTACT upgrade %s: found %s of %d custom nodes" % (path, sorted(by_output), len(nodes)))
    if len(by_output) < 3:
        raise RuntimeError("could not identify surface custom nodes in " + path)

    view, depth, parallax, wet = add_common_inputs(mat, local)
    height = texture_object(mat, "HeightTex", unreal.load_asset("/Game/Textures/T_Concrete_H"), -1500, 1460)
    pdepth = scalar(mat, "ParallaxDepthCm", 1.5, -1500, 1560)
    pfade = scalar(mat, "ParallaxFadeCm", 1400.0, -1500, 1660)
    detail = scalar(mat, "DetailAmount", 1.0, -1500, 1760)
    puddle_amt = scalar(mat, "PuddleAmount", 1.0, -1500, 1860)

    pos = find_param(mat, "TileCm")
    base_inputs = {
        "HeightTex": height, "ViewDir": view, "CamDist": depth, "Parallax": parallax, "Wetness": wet,
        "ParallaxDepthCm": pdepth, "ParallaxFadeCm": pfade, "DetailAmount": detail, "PuddleAmount": puddle_amt,
    }
    codes = {"albedo": (SURFACE_ALBEDO, "BaseTex"), "normal": (SURFACE_NORMAL, "NormalTex"), "orm": (SURFACE_ORM, "ORMTex")}
    for key, node in by_output.items():
        code, tex_name = codes[key]
        old_inputs = [str(i.get_editor_property("input_name")) for i in node.get_editor_property("inputs")]
        old_sources = mel.get_inputs_for_material_expression(mat, node)
        sources = dict(zip(old_inputs, old_sources))
        names = old_inputs + [n for n in base_inputs if n not in old_inputs]
        set_inputs(node, names)
        for n, src in sources.items():
            if src is not None:
                mel.connect_material_expressions(src, "", node, n)
        for n, src in base_inputs.items():
            if src is not None:
                mel.connect_material_expressions(src, "", node, n)
        node.set_editor_property("code", code)
    orm = by_output["orm"]
    orm.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT upgrade: saved " + path)


def upgrade_terrain():
    path = "/Game/Materials/M_ContactTerrain"
    mat = unreal.load_asset(path)
    remove_previous(mat)
    by_output = {}
    for prop, key in ((unreal.MaterialProperty.MP_BASE_COLOR, "albedo"), (unreal.MaterialProperty.MP_NORMAL, "normal"),
                      (unreal.MaterialProperty.MP_ROUGHNESS, "orm")):
        n = mel.get_material_property_input_node(mat, prop)
        seen = 0
        while n is not None and not isinstance(n, unreal.MaterialExpressionCustom) and seen < 6:
            inputs = mel.get_inputs_for_material_expression(mat, n)
            n = next((i for i in inputs if i is not None), None)
            seen += 1
        if isinstance(n, unreal.MaterialExpressionCustom):
            by_output[key] = n
    if len(by_output) < 3:
        raise RuntimeError("could not identify terrain custom nodes: %s" % sorted(by_output))
    view, depth, parallax, wet = add_common_inputs(mat, False)
    heights = {
        "GrassH": texture_object(mat, "GrassH", unreal.load_asset("/Game/Textures/T_Grass_H"), -1500, 1460),
        "SoilH": texture_object(mat, "SoilH", unreal.load_asset("/Game/Textures/T_Soil_H"), -1500, 1560),
        "RockH": texture_object(mat, "RockH", unreal.load_asset("/Game/Textures/T_Rock_H"), -1500, 1660),
    }
    extra = dict(heights)
    extra.update({"ViewDir": view, "CamDist": depth, "Parallax": parallax, "Wetness": wet})
    codes = {"albedo": TERRAIN_ALBEDO, "normal": TERRAIN_NORMAL, "orm": TERRAIN_ORM}
    for key, node in by_output.items():
        old_inputs = [str(i.get_editor_property("input_name")) for i in node.get_editor_property("inputs")]
        old_sources = mel.get_inputs_for_material_expression(mat, node)
        sources = dict(zip(old_inputs, old_sources))
        set_inputs(node, old_inputs + [n for n in extra if n not in old_inputs])
        for n, src in sources.items():
            if src is not None:
                mel.connect_material_expressions(src, "", node, n)
        for n, src in extra.items():
            mel.connect_material_expressions(src, "", node, n)
        node.set_editor_property("code", codes[key])
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT upgrade: saved " + path)


def upgrade_glass():
    path = "/Game/Materials/M_Obj_Glass"
    mat = unreal.load_asset(path)
    if not mat:
        return
    remove_previous(mat)
    try:
        mat.set_editor_property("refraction_method", unreal.RefractionMode.RM_INDEX_OF_REFRACTION)
    except Exception as e:
        unreal.log_warning("CONTACT upgrade: refraction method: %s" % e)
    ior = scalar(mat, "Refraction", 1.52, -400, 560)
    mel.connect_material_property(ior, "", unreal.MaterialProperty.MP_REFRACTION)
    try:
        mat.set_editor_property("screen_space_reflections", True)
    except Exception as e:
        unreal.log_warning("CONTACT upgrade: glass ssr: %s" % e)
    # Faint smudges and dust change the roughness across the pane so the reflection is not perfectly uniform.
    rough = find_param(mat, "Roughness")
    dirt = texture_object(mat, "SmudgeTex", unreal.load_asset("/Game/Textures/T_Plaster_ORM"), -900, 700)
    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -900, 820)
    uv.set_editor_property("desc", TAG)
    smudge = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -600, 700)
    smudge.set_editor_property("desc", TAG)
    smudge.set_editor_property("description", "ContactGlassSmudge")
    smudge.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    set_inputs(smudge, ["SmudgeTex", "UV", "Roughness"])
    smudge.set_editor_property("code", "float s = Texture2DSample(SmudgeTex, SmudgeTexSampler, UV * 1.7).g;\nreturn saturate(Roughness + (s - 0.5) * 0.10);")
    mel.connect_material_expressions(dirt, "", smudge, "SmudgeTex")
    mel.connect_material_expressions(uv, "", smudge, "UV")
    if rough:
        mel.connect_material_expressions(rough, "", smudge, "Roughness")
    mel.connect_material_property(smudge, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("CONTACT upgrade: saved " + path)


def assign_instances():
    depths = {
        "Grass": 1.2, "Soil": 2.5, "Sand": 1.0, "Gravel": 4.0, "Concrete": 0.8, "Asphalt": 0.8, "Wood": 1.0,
        "Metal": 0.4, "Rock": 5.0, "Snow": 1.5, "Mud": 2.5, "Plaster": 0.5, "GunMetal": 0.15, "Polymer": 0.15,
        "Fabric": 0.2, "Rubber": 0.3,
    }
    kind_for = {
        "MI_Obj_GunMetal": "GunMetal", "MI_Obj_Polymer": "Polymer", "MI_Obj_Paint": "Metal", "MI_Obj_Rubber": "Rubber",
        "MI_Obj_Fabric": "Fabric", "MI_Obj_Flag": "Fabric", "MI_Obj_Brick": "Plaster", "MI_Obj_Bark": "Wood",
        "MI_Obj_Foliage": "Grass", "MI_Obj_Conifer": "Grass", "MI_Obj_Rock": "Rock",
        "MI_Uniform_Body": "Fabric", "MI_Uniform_Torso": "Fabric",
    }
    names = ["MI_" + k for k in depths] + list(kind_for)
    puddle_off = {"GunMetal", "Polymer", "Fabric", "Rubber"}
    for name in names:
        mi = unreal.load_asset("/Game/Materials/" + name)
        if not mi:
            unreal.log_warning("CONTACT upgrade: missing " + name)
            continue
        kind = kind_for.get(name, name[3:])
        for param, suffix in (("BaseTex", "BC"), ("NormalTex", "N"), ("ORMTex", "ORM"), ("HeightTex", "H")):
            tex = unreal.load_asset("/Game/Textures/T_%s_%s" % (kind, suffix))
            if tex:
                mel.set_material_instance_texture_parameter_value(mi, param, tex)
        depth = depths[kind]
        if name.startswith("MI_Obj_") or name.startswith("MI_Uniform_"):
            depth *= 0.5
        mel.set_material_instance_scalar_parameter_value(mi, "ParallaxDepthCm", depth)
        if kind in puddle_off or name.startswith("MI_Obj_") or name.startswith("MI_Uniform_"):
            mel.set_material_instance_scalar_parameter_value(mi, "PuddleAmount", 0.0)
        if kind in ("Fabric",):
            mel.set_material_instance_scalar_parameter_value(mi, "MetalScale", 0.0)
        mel.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi)
    unreal.log("CONTACT upgrade: instances updated")


ensure_collection()
upgrade_surface("/Game/Materials/M_ContactSurface", False)
upgrade_surface("/Game/Materials/M_ContactObject", True)
upgrade_terrain()
upgrade_glass()
assign_instances()
unreal.log("CONTACT upgrade: done")
