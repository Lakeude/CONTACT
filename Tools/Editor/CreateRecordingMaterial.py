"""Builds /Game/Camera/M_ContactRecordingPost: the post-tonemapping stage of the chest-camera recording pipeline.

Stage order (all in one pass, display-referred):
  lens (barrel distortion + chromatic aberration) -> sharpen -> sensor noise (luma-dependent, per-frame) -> vignette
  -> codec model (4:2:0 chroma, 8x8 block smoothing in flat areas / motion, quantisation) -> privacy PIXELATION of masked faces
  (a mosaic of flat blocks wherever the face marker's stencil is visible, i.e. not hidden behind a nearer surface).

Run:  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -ExecutePythonScript="Tools/Editor/CreateRecordingMaterial.py"
"""
import unreal

PACKAGE = "/Game/Camera"
NAME = "M_ContactRecordingPost"

HLSL = r"""
// ---------------------------------------------------------------- inputs (named inputs of this node)
// Distort in viewport UV, then convert per SceneTexture id so stencil/depth stay aligned under DRS / editor padding.
float2 res = View.BufferSizeAndInvSize.xy;
float2 inv = View.BufferSizeAndInvSize.zw;
float2 vuv = GetViewportUV(Parameters);
float aspect = res.x / res.y;

// ---------------------------------------------------------------- lens: barrel distortion keeping the corners fixed
float2 c = vuv * 2.0 - 1.0;
float2 ca = float2(c.x * aspect, c.y);
float r2 = dot(ca, ca);
float rmax2 = aspect * aspect + 1.0;
float2 d = c * (1.0 + Distortion * r2) / (1.0 + Distortion * rmax2);
float2 suv_v = saturate(d * 0.5 + 0.5);

float2 suv = ViewportUVToSceneTextureUV(suv_v, 14);
float2 inv14 = View.BufferSizeAndInvSize.zw;

// chromatic aberration: red and blue are scaled radially in opposite directions
float2 off = d * ChromaShift * inv14;
float3 col;
col.r = SceneTextureLookup(suv + off, 14, true).r;
col.g = SceneTextureLookup(suv,       14, true).g;
col.b = SceneTextureLookup(suv - off, 14, true).b;

// in-camera sharpening (GoPro footage is over-sharpened): unsharp mask from four neighbours
float3 blur = 0.25 * (SceneTextureLookup(suv + float2( inv14.x, 0), 14, false).rgb + SceneTextureLookup(suv + float2(-inv14.x, 0), 14, false).rgb
                    + SceneTextureLookup(suv + float2(0,  inv14.y), 14, false).rgb + SceneTextureLookup(suv + float2(0, -inv14.y), 14, false).rgb);
col += Sharpen * (col - blur);

// ---------------------------------------------------------------- sensor noise: shot-like, stronger in the shadows, new every frame
float2 pix = suv_v * res;
uint2 ip = uint2(pix) + uint2((uint)(Seed * 7919.0), (uint)(Seed * 104729.0));
uint hs = ip.x * 747796405u + ip.y * 2891336453u + 1013904223u;
hs = ((hs >> ((hs >> 28u) + 4u)) ^ hs) * 277803737u; hs = (hs >> 22u) ^ hs;
uint hs2 = hs * 1664525u + 1013904223u; hs2 = ((hs2 >> ((hs2 >> 28u) + 4u)) ^ hs2) * 277803737u; hs2 = (hs2 >> 22u) ^ hs2;
uint hs3 = hs2 * 1664525u + 1013904223u; hs3 = ((hs3 >> ((hs3 >> 28u) + 4u)) ^ hs3) * 277803737u; hs3 = (hs3 >> 22u) ^ hs3;
float n1 = (hs & 0xFFFFFFu) / 16777215.0;
float n2 = (hs2 & 0xFFFFFFu) / 16777215.0;
float n3 = (hs3 & 0xFFFFFFu) / 16777215.0;
float luma0 = dot(col, float3(0.299, 0.587, 0.114));
float sigma = SensorNoise * (0.012 + 0.11 * pow(saturate(1.0 - luma0), 2.5));
float g = (n1 + n2 - 1.0);
col += sigma * (g.xxx + 0.6 * (float3(n2, n3, n1) - 0.5));

// optical vignette
float rr = sqrt(r2 / rmax2);
col *= 1.0 - Vignette * smoothstep(0.35, 1.05, rr);
col = saturate(col);

// ---------------------------------------------------------------- codec model
float2 pxu = suv_v * res;
float3 ycc;
{
    float3 rgb = col;
    ycc.x = dot(rgb, float3(0.299, 0.587, 0.114));
    ycc.y = (rgb.b - ycc.x) * 0.564;
    ycc.z = (rgb.r - ycc.x) * 0.713;
}
float2 cuv_v = (floor(pxu * 0.5) + 0.5) * 2.0 * inv;
float2 cuv = ViewportUVToSceneTextureUV(saturate(cuv_v), 14);
float3 cs = SceneTextureLookup(cuv, 14, false).rgb;
float cy = dot(cs, float3(0.299, 0.587, 0.114));
float2 chroma = lerp(ycc.yz, float2((cs.b - cy) * 0.564, (cs.r - cy) * 0.713), ChromaSub);
float2 bpos = floor(pxu / 8.0);
float2 buv_v = (bpos + 0.5) * 8.0 * inv;
float2 buv = ViewportUVToSceneTextureUV(saturate(buv_v), 14);
float3 bm = 0.25 * (SceneTextureLookup(ViewportUVToSceneTextureUV(saturate(buv_v + float2(-2, -2) * inv), 14), 14, false).rgb
                  + SceneTextureLookup(ViewportUVToSceneTextureUV(saturate(buv_v + float2( 2, -2) * inv), 14), 14, false).rgb
                  + SceneTextureLookup(ViewportUVToSceneTextureUV(saturate(buv_v + float2(-2,  2) * inv), 14), 14, false).rgb
                  + SceneTextureLookup(ViewportUVToSceneTextureUV(saturate(buv_v + float2( 2,  2) * inv), 14), 14, false).rgb);
float detail = abs(ycc.x - dot(bm, float3(0.299, 0.587, 0.114)));
float2 velUV = ViewportUVToSceneTextureUV(suv_v, 28);
float2 vel = SceneTextureLookup(velUV, 28, false).xy;
float motion = saturate(length(vel * res) / 24.0);
float wBlock = saturate(BlockStrength * (1.0 - smoothstep(0.015, 0.09, detail)) * (1.0 + 1.5 * motion));
float yq = lerp(ycc.x, dot(bm, float3(0.299, 0.587, 0.114)), wBlock);
float levels = lerp(255.0, 20.0, Quantize);
yq = floor(yq * levels + 0.5) / levels;
chroma = floor(chroma * levels * 0.5 + 0.5) / (levels * 0.5);
float3 outc;
outc.r = yq + chroma.y / 0.713;
outc.b = yq + chroma.x / 0.564;
outc.g = (yq - 0.299 * outc.r - 0.114 * outc.b) / 0.587;
col = saturate(outc);

// ---------------------------------------------------------------- privacy: faces are blurred last and fully, so nothing downstream can undo it
// Faces are PIXELATED: the face marker sphere (stencil 1) decides where, the picture there is replaced by a mosaic of flat blocks.
// Stencil / custom depth / scene depth each use their own buffer UVs (same distorted viewport point).
if (FaceBlur > 0.5)
{
    float B = max(FaceRadius * 0.3, 3.0);
    float2 pxs = suv_v * res;
    float2 blockId = floor(pxs / B);
    float2 bc_v = (blockId + 0.5) * B * inv;
    float cover = 0.0;
    for (int j = -1; j <= 1; ++j)
    {
        for (int i = -1; i <= 1; ++i)
        {
            float2 s_v = saturate(bc_v + float2(i, j) * (B * 0.5) * inv);
            float st = SceneTextureLookup(ViewportUVToSceneTextureUV(s_v, 25), 25, false).r;
            float cd = SceneTextureLookup(ViewportUVToSceneTextureUV(s_v, 13), 13, false).r;
            float sd = SceneTextureLookup(ViewportUVToSceneTextureUV(s_v, 1), 1, false).r;
            // Fail closed; 25 cm slack once the marker sits on the visible face.
            cover += (st > 0.5 && cd > 1.0 && abs(cd - sd) < 25.0) ? 1.0 : 0.0;
        }
    }
    if (cover > 2.5)
    {
        float3 acc = 0;
        for (int k = 0; k < 4; ++k)
        {
            float2 o = float2((k & 1) ? 0.25 : -0.25, (k >> 1) ? 0.25 : -0.25) * B * inv;
            float2 sample_v = saturate(bc_v + o);
            acc += SceneTextureLookup(ViewportUVToSceneTextureUV(sample_v, 14), 14, true).rgb;
        }
        col = acc * 0.25;
    }
}
return col;
"""

PARAMS = [
    # name, default
    ("Distortion", 0.28), ("ChromaShift", 1.6), ("Sharpen", 0.35), ("SensorNoise", 1.0), ("Seed", 0.0),
    ("Vignette", 0.35), ("ChromaSub", 1.0), ("BlockStrength", 0.55), ("Quantize", 0.25),
    ("FaceBlur", 1.0), ("FaceRadius", 22.0),
]

mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
path = PACKAGE + "/" + NAME
if unreal.EditorAssetLibrary.does_asset_exist(path):
    unreal.EditorAssetLibrary.delete_asset(path)
mat = tools.create_asset(NAME, PACKAGE, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
mat.set_editor_property("blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)

custom = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -200, 0)
custom.set_editor_property("code", HLSL)
custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
custom.set_editor_property("description", "ContactRecordingPipeline")

input_names = [p[0] for p in PARAMS] + ["SceneIn", "StencilIn", "VelIn", "DepthIn", "CustomDepthIn"]
inputs = []
for n in input_names:
    ci = unreal.CustomInput()
    ci.set_editor_property("input_name", n)
    inputs.append(ci)
custom.set_editor_property("inputs", inputs)

y = -900
for name, default in PARAMS:
    p = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -700, y)
    p.set_editor_property("parameter_name", name)
    p.set_editor_property("default_value", default)
    mel.connect_material_expressions(p, "", custom, name)
    y += 120

# The scene textures must exist as real nodes so the renderer binds them for the custom code.
def scene_tex(tex_id, input_name, ypos):
    st = mel.create_material_expression(mat, unreal.MaterialExpressionSceneTexture, -700, ypos)
    st.set_editor_property("scene_texture_id", tex_id)
    st.set_editor_property("filtered", False)
    mel.connect_material_expressions(st, "Color", custom, input_name)

scene_tex(unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0, "SceneIn", y + 100)
scene_tex(unreal.SceneTextureId.PPI_CUSTOM_STENCIL, "StencilIn", y + 300)
scene_tex(unreal.SceneTextureId.PPI_VELOCITY, "VelIn", y + 500)
scene_tex(unreal.SceneTextureId.PPI_SCENE_DEPTH, "DepthIn", y + 700)
scene_tex(unreal.SceneTextureId.PPI_CUSTOM_DEPTH, "CustomDepthIn", y + 900)

mel.connect_material_property(custom, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
mel.recompile_material(mat)
unreal.EditorAssetLibrary.save_loaded_asset(mat)
unreal.log("CONTACT: created " + path)
