# -*- coding: utf-8 -*-
# SPROUT floor (headless UE 5.6): import the rainbow distance texture and build the reveal material.
# 床の虹ラインを「中心ドットから伸びる」ように見せるための距離テクスチャとマテリアルを作るスクリプト。
#   - /Game/Sprout/Textures/T_SproutRainbowDist  (16-bit grayscale, no mips, clamp)
#   - /Game/Sprout/Materials/M_SproutRainbowFloor (duplicate of /Game/Artwork/Tex/Bitworld3_Mat + reveal/glow/wave nodes)
#   - /Game/Sprout/Materials/MI_SproutRainbowFloor (overrides copied from Bitworld3_Mat_Inst)
# Existing assets are only read, never saved. / 既存アセットは読むだけで保存しない。
# Run: UnrealEditor-Cmd.exe PosterSprout.uproject -run=pythonscript -script="<this file>" -unattended -nullrhi -nosplash -stdout
import unreal, json, os

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
HERE = os.path.join(PROJ, "Tools", "Sprout")
PNG16 = os.path.join(HERE, "floor_src", "T_SproutRainbowDist.png")
META = os.path.join(PROJ, "Content", "Sprout", "Data", "RainbowDist.json")
DIST_MAX = float(json.load(open(META))["dist_max_cm"])

SRC_MAT = "/Game/Artwork/Tex/Bitworld3_Mat"
SRC_MI = "/Game/Artwork/Tex/Bitworld3_Mat_Inst"
TEX = "/Game/Sprout/Textures/T_SproutRainbowDist"
MAT = "/Game/Sprout/Materials/M_SproutRainbowFloor"
MI = "/Game/Sprout/Materials/MI_SproutRainbowFloor"

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
at = unreal.AssetToolsHelpers.get_asset_tools()
REPORT = {}

def log(*a):
    unreal.log("[SPROUT_FLOOR] " + " ".join(str(x) for x in a))

# ---------- 1. texture ----------
task = unreal.AssetImportTask()
task.set_editor_property("filename", PNG16)
task.set_editor_property("destination_path", "/Game/Sprout/Textures")
task.set_editor_property("destination_name", "T_SproutRainbowDist")
task.set_editor_property("automated", True)
task.set_editor_property("replace_existing", True)
task.set_editor_property("save", False)
at.import_asset_tasks([task])
tex = unreal.load_asset(TEX)
tex.set_editor_property("srgb", False)
tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
tex.set_editor_property("filter", unreal.TextureFilter.TF_BILINEAR)
tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
tex.set_editor_property("never_stream", True)
try:
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_16BIT_DATA)
except Exception as e:
    log("lod_group 16bit not set", e)
eal.save_asset(TEX, only_if_is_dirty=False)
REPORT["tex_size"] = [tex.blueprint_get_size_x(), tex.blueprint_get_size_y()]
for p in ["srgb", "compression_settings", "mip_gen_settings", "filter", "address_x", "address_y", "lod_group"]:
    REPORT["tex_" + p] = str(tex.get_editor_property(p))
for fn in ["get_pixel_format"]:
    try:
        REPORT["tex_pixel_format"] = str(getattr(tex, fn)())
    except Exception as e:
        pass
try:
    REPORT["tex_source_format"] = str(tex.get_editor_property("source").get_format())
except Exception:
    pass

# ---------- 2. material: duplicate the original, then add nodes ----------
# Re-run safe: our own MI/M (under /Game/Sprout only) are rebuilt from scratch. / 再実行時は自分のアセットだけ作り直す
for p in (MI, MAT):
    if p.startswith("/Game/Sprout/") and eal.does_asset_exist(p):
        log("rebuild: deleting own asset", p, eal.delete_asset(p))
mat = eal.duplicate_asset(SRC_MAT, MAT)

MP = unreal.MaterialProperty
graded = mel.get_material_property_input_node(mat, MP.MP_BASE_COLOR)       # "Color Grading" custom node
color_tex = mel.get_material_property_input_node(mat, MP.MP_OPACITY_MASK)   # TextureSample of Bitworld3 (alpha)
log("graded", graded.get_name() if graded else None, "alpha", color_tex.get_name() if color_tex else None)
if not isinstance(graded, unreal.MaterialExpressionCustom) or graded.get_editor_property("description") != "Color Grading":
    raise RuntimeError("unexpected graph (already edited?): " + str(graded))

X0, Y0 = 400, 600
def scalar(name, val, y, group="Sprout Reveal"):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, X0 - 400, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", val)
    e.set_editor_property("group", group)
    return e

def vector(name, val, y, group="Sprout Waves"):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, X0 - 400, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", unreal.LinearColor(*val))
    e.set_editor_property("group", group)
    return e

def custom(desc, code, inputs, otype, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, x, y)
    e.set_editor_property("description", desc)
    e.set_editor_property("code", code)
    e.set_editor_property("output_type", otype)
    ins = []
    for n in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    e.set_editor_property("inputs", ins)
    return e

def link(a, aout, b, bin_):
    ok = mel.connect_material_expressions(a, aout, b, bin_)
    if not ok:
        raise RuntimeError("connect failed %s.%s -> %s.%s" % (a.get_name(), aout, b.get_name(), bin_))

dist_ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, X0 - 400, Y0)
dist_ts.set_editor_property("texture", tex)
dist_ts.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)

PARAMS_S = [("DistMaxCm", DIST_MAX), ("RevealDistanceCm", 100000.0), ("RevealSoftCm", 2.0),
            ("FrontGlowWidthCm", 8.0), ("FrontGlowStrength", 0.0),
            ("WaveSpeedCm", 300.0), ("WaveWidthCm", 25.0), ("WaveLifeSeconds", 2.5), ("EmissiveBoost", 1.0)]
PARAMS_V = [("Wave0", (0, 0, 0, 0)), ("Wave1", (0, 0, 0, 0)), ("Wave2", (0, 0, 0, 0)), ("Wave3", (0, 0, 0, 0))]
nodes = {}
y = Y0 + 250
for n, v in PARAMS_S:
    nodes[n] = scalar(n, v, y, "Sprout Waves" if n.startswith("Wave") else "Sprout Reveal"); y += 90
for n, v in PARAMS_V:
    nodes[n] = vector(n, v, y); y += 200

CORE = r"""// SPROUT reveal core. returns (opacityMask, waveSum, glow, reveal)
float dist = DistSample * DistMaxCm;
float soft = max(RevealSoftCm, 0.001);
float reveal = 1.0 - smoothstep(RevealDistanceCm - soft, RevealDistanceCm, dist);
float glow = FrontGlowStrength * saturate(1.0 - abs(dist - RevealDistanceCm) / max(FrontGlowWidthCm, 0.001)) * reveal;
float3 wv[4] = { Wave0.xyz, Wave1.xyz, Wave2.xyz, Wave3.xyz };
float wsum = 0.0;
[unroll] for (int i = 0; i < 4; i++)
{
    if (wv[i].z > 0.0 && wv[i].y >= 0.0)
    {
        float q = (abs(dist - wv[i].x) - WaveSpeedCm * wv[i].y) / max(WaveWidthCm, 0.001);
        wsum += wv[i].z * exp(-q * q) * saturate(1.0 - wv[i].y / max(WaveLifeSeconds, 0.001));
    }
}
return float4(Alpha * reveal, wsum, glow, reveal);"""
core_inputs = ["DistSample", "Alpha", "DistMaxCm", "RevealDistanceCm", "RevealSoftCm", "FrontGlowWidthCm",
               "FrontGlowStrength", "Wave0", "Wave1", "Wave2", "Wave3", "WaveSpeedCm", "WaveWidthCm", "WaveLifeSeconds"]
core = custom("Sprout Reveal Core", CORE, core_inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT4, X0, Y0)
link(dist_ts, "R", core, "DistSample")
link(color_tex, "A", core, "Alpha")
for n in core_inputs[2:]:
    link(nodes[n], "", core, n)

base = custom("Sprout BaseColor", "return Graded * (1.0 + 0.6 * Core.y) + 0.25 * Core.y;",
              ["Graded", "Core"], unreal.CustomMaterialOutputType.CMOT_FLOAT3, X0 + 500, Y0 - 300)
link(graded, "", base, "Graded"); link(core, "", base, "Core")
emis = custom("Sprout Emissive", "return Graded * (Core.z + Core.y) * EmissiveBoost;",
              ["Graded", "Core", "EmissiveBoost"], unreal.CustomMaterialOutputType.CMOT_FLOAT3, X0 + 500, Y0 - 100)
link(graded, "", emis, "Graded"); link(core, "", emis, "Core"); link(nodes["EmissiveBoost"], "", emis, "EmissiveBoost")
mask = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, X0 + 500, Y0 + 100)
for c, v in (("r", True), ("g", False), ("b", False), ("a", False)):
    mask.set_editor_property(c, v)
link(core, "", mask, "")

assert mel.connect_material_property(base, "", MP.MP_BASE_COLOR)
assert mel.connect_material_property(emis, "", MP.MP_EMISSIVE_COLOR)
assert mel.connect_material_property(mask, "", MP.MP_OPACITY_MASK)
mel.recompile_material(mat)
mel.layout_material_expressions(mat)
eal.save_asset(MAT, only_if_is_dirty=False)

REPORT["mat_blend"] = str(mat.get_editor_property("blend_mode"))
REPORT["mat_shading"] = str(mat.get_editor_property("shading_model"))
REPORT["mat_clip"] = mat.get_editor_property("opacity_mask_clip_value")
REPORT["mat_scalar_params"] = {str(n): mel.get_material_default_scalar_parameter_value(mat, n) for n in mel.get_scalar_parameter_names(mat)}
REPORT["mat_vector_params"] = {str(n): str(mel.get_material_default_vector_parameter_value(mat, n)) for n in mel.get_vector_parameter_names(mat)}
try:
    st = mel.get_statistics(mat)
    REPORT["mat_stats"] = {p: st.get_editor_property(p) for p in ["num_vertex_shader_instructions", "num_pixel_shader_instructions", "num_samplers"]}
except Exception as e:
    REPORT["mat_stats_err"] = str(e)

# ---------- 3. material instance ----------
if eal.does_asset_exist(MI):
    mi = unreal.load_asset(MI)
else:
    mi = at.create_asset("MI_SproutRainbowFloor", "/Game/Sprout/Materials", unreal.MaterialInstanceConstant,
                         unreal.MaterialInstanceConstantFactoryNew())
mel.set_material_instance_parent(mi, mat)
src = unreal.load_asset(SRC_MI)
names_s = [str(n) for n in mel.get_scalar_parameter_names(mat)]
names_v = [str(n) for n in mel.get_vector_parameter_names(mat)]
copied = []
for pv in src.get_editor_property("scalar_parameter_values"):
    n = str(pv.parameter_info.name)
    if n in names_s:
        mel.set_material_instance_scalar_parameter_value(mi, n, pv.parameter_value); copied.append((n, pv.parameter_value))
for pv in src.get_editor_property("vector_parameter_values"):
    n = str(pv.parameter_info.name)
    if n in names_v:
        mel.set_material_instance_vector_parameter_value(mi, n, pv.parameter_value); copied.append((n, str(pv.parameter_value)))
for pv in src.get_editor_property("texture_parameter_values"):
    n = str(pv.parameter_info.name)
    mel.set_material_instance_texture_parameter_value(mi, n, pv.parameter_value); copied.append((n, str(pv.parameter_value)))
try:
    mi.set_editor_property("base_property_overrides", src.get_editor_property("base_property_overrides"))
except Exception as e:
    log("base_property_overrides", e)
mel.update_material_instance(mi)
eal.save_asset(MI, only_if_is_dirty=False)
REPORT["mi_copied"] = copied
REPORT["mi_scalar"] = {n: mel.get_material_instance_scalar_parameter_value(mi, n) for n in names_s}

REPORT["exists"] = {p: eal.does_asset_exist(p) for p in (TEX, MAT, MI)}
try:
    REPORT["src_dirty_check"] = [p for p in (SRC_MAT, SRC_MI, "/Game/Artwork/Tex/Bitworld3")
                                 if unreal.load_asset(p).get_outermost().is_dirty()]
except Exception as e:
    REPORT["src_dirty_check"] = "n/a " + str(e)
# texture formats as seen by the renderer (ListTextures prints the pixel format)
unreal.SystemLibrary.execute_console_command(None, "ListTextures")
log("REPORT " + json.dumps(REPORT, default=str))
with open(os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "sprout_floor_ue_report.json"), "w") as f:
    json.dump(REPORT, f, indent=1, default=str)
