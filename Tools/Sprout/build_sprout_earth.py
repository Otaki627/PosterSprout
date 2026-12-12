# -*- coding: utf-8 -*-
# =============================================================================
# build_sprout_earth.py
# 日本語: SPROUT 動画用の「地球が育つ」マテリアルと文字/ロゴ用マテリアルを作るスクリプト。
#   - M_SproutEarth   : M_Clay_Master を複製して、海の色ワイプ・陸の成長・陸の隆起・発光を追加
#   - MI_SproutEarth  : MI_EarthRound_Mic と同じ設定(テクスチャ/色調整)の子マテリアル
#   - M_SproutText    : TextRender 用の青い文字 (Unlit / 半透明)
#   - M_SproutLogoImage : PNG ロゴを板に貼る用 (Unlit / 半透明)
#   既存のアセット(/Game/Sprout 以外)は読むだけで、変更・保存しません。何度でも再実行できます。
# English: Builds the SPROUT Earth-growth material + text/logo materials under /Game/Sprout/Materials.
#   Only reads assets outside /Game/Sprout. Safe to re-run (rebuilds the graphs in place).
# Run (PowerShell):
#   UnrealEditor-Cmd.exe "<project>/PosterSprout.uproject" -run=pythonscript
#       -script="<this file>" -unattended -nullrhi -nosplash -stdout
# =============================================================================
import unreal, json, os

mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
LOG = []
def log(*a):
    s = " ".join(str(x) for x in a); LOG.append(s); unreal.log("[SPROUT_EARTH] " + s)

FOLDER = "/Game/Sprout/Materials"
SRC_MASTER = "/Game/Artwork/ClayAssets/Materials/M_Clay_Master"
SRC_MI = "/Game/Artwork/ClayAssets/Materials/MI_EarthRound_Mic"
EARTH = FOLDER + "/M_SproutEarth"
EARTH_MI = FOLDER + "/MI_SproutEarth"
TEXT = FOLDER + "/M_SproutText"
LOGO = FOLDER + "/M_SproutLogoImage"
REPORT = os.environ.get("SPROUT_EARTH_REPORT", "")

MP = unreal.MaterialProperty
GROUP = "Sprout"

# ----------------------------------------------------------------- helpers
def new_expr(mat, cls, x, y):
    return mel.create_material_expression(mat, cls, x, y)

def scalar(mat, name, val, x, y, prio=0):
    e = new_expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", float(val))
    e.set_editor_property("group", GROUP)
    e.set_editor_property("sort_priority", prio)
    return e

def vector(mat, name, rgba, x, y, prio=0):
    e = new_expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", unreal.LinearColor(*rgba))
    e.set_editor_property("group", GROUP)
    e.set_editor_property("sort_priority", prio)
    return e

def custom(mat, desc, code, input_names, x, y, out=unreal.CustomMaterialOutputType.CMOT_FLOAT3):
    e = new_expr(mat, unreal.MaterialExpressionCustom, x, y)
    e.set_editor_property("description", desc)
    e.set_editor_property("code", code)
    e.set_editor_property("output_type", out)
    ins = []
    for n in input_names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    e.set_editor_property("inputs", ins)
    return e

def link(a, a_out, b, b_in):
    ok = mel.connect_material_expressions(a, a_out, b, b_in)
    if not ok:
        log("LINK FAILED", a.get_name(), repr(a_out), "->", b.get_name(), repr(b_in))
    return ok

def mask_rgb(mat, src, x, y):
    m = new_expr(mat, unreal.MaterialExpressionComponentMask, x, y)
    for c, v in (("r", True), ("g", True), ("b", True), ("a", False)):
        m.set_editor_property(c, v)
    link(src, "", m, "")
    return m

def wipe_graph(mat):
    """delete_all_material_expressions removes only part of the graph per call in UE 5.6 -> repeat until empty."""
    for _ in range(64):
        n = mel.get_num_material_expressions(mat)
        if n == 0:
            break
        mel.delete_all_material_expressions(mat)
        if mel.get_num_material_expressions(mat) >= n:
            log("wipe_graph: could not delete", n, "expressions"); break
    log("wipe_graph left", mel.get_num_material_expressions(mat), "expressions in", mat.get_name())

def ensure_material(path):
    """Create an empty UMaterial at path, or empty an existing one (only our own /Game/Sprout assets)."""
    assert path.startswith("/Game/Sprout/")
    if eal.does_asset_exist(path):
        m = unreal.load_asset(path)
        wipe_graph(m)
        return m
    d, n = path.rsplit("/", 1)
    return tools.create_asset(n, d, unreal.Material, unreal.MaterialFactoryNew())

# ----------------------------------------------------- clone graph (re-run path)
CLONE_PROPS = {
    "MaterialExpressionTextureSampleParameter2D": ["parameter_name", "texture", "sampler_type", "group", "sort_priority", "const_coordinate", "mip_value_mode", "const_mip_value"],
    "MaterialExpressionScalarParameter": ["parameter_name", "default_value", "group", "sort_priority"],
    "MaterialExpressionVectorParameter": ["parameter_name", "default_value", "group", "sort_priority"],
    "MaterialExpressionConstant": ["r"],
    "MaterialExpressionMultiply": ["const_a", "const_b"],
    "MaterialExpressionCustom": ["code", "description", "output_type"],
}
def clone_master_graph(src, dst):
    """Copy the expression graph of src (M_Clay_Master) into dst (used when dst already exists)."""
    made = {}
    order = []
    def walk(e):
        if e is None or e.get_name() in made:
            return
        cls = e.get_class().get_name()
        ne = new_expr(dst, getattr(unreal, cls), e.get_editor_property("material_expression_editor_x"), e.get_editor_property("material_expression_editor_y"))
        for p in CLONE_PROPS.get(cls, []):
            try:
                ne.set_editor_property(p, e.get_editor_property(p))
            except Exception as ex:
                log("clone prop fail", cls, p, ex)
        if cls == "MaterialExpressionCustom":
            ins = []
            for ci in e.get_editor_property("inputs"):
                n = unreal.CustomInput(); n.set_editor_property("input_name", ci.get_editor_property("input_name")); ins.append(n)
            ne.set_editor_property("inputs", ins)
        made[e.get_name()] = ne
        order.append(e)
        for x in mel.get_inputs_for_material_expression(src, e):
            walk(x)
    props = [MP.MP_BASE_COLOR, MP.MP_EMISSIVE_COLOR, MP.MP_ROUGHNESS, MP.MP_METALLIC, MP.MP_NORMAL]
    for p in props:
        walk(mel.get_material_property_input_node(src, p))
    for e in order:
        names = [str(n) for n in mel.get_material_expression_input_names(e)]
        for i, x in enumerate(mel.get_inputs_for_material_expression(src, e)):
            if x is None:
                continue
            out = str(mel.get_input_node_output_name_for_material_expression(e, x))
            link(made[x.get_name()], out, made[e.get_name()], names[i] if i < len(names) else "")
    for p in props:
        n = mel.get_material_property_input_node(src, p)
        if n:
            mel.connect_material_property(made[n.get_name()], str(mel.get_material_property_input_node_output_name(src, p)), p)

# ============================================================ 1. M_SproutEarth
SPROUT_COLOR_HLSL = r"""
// SproutEarthColor: ocean wipe + land growth (runs before the clay colour grading)
float3 c = Color.rgb;
// land mask from the baked BaseColor (linear): green = land, blue/purple = ocean
float lm = saturate((c.g - max(c.r, c.b)) * LandMaskGain);
float3 d = LocalPos.xyz - Center.xyz;
float r = length(d);
float3 p = d / max(r, 1e-4);
float3 wd = WipeDir.xyz / max(length(WipeDir.xyz), 1e-4);
// spherical wipe: 0 = all WhiteClay, 1 = all coloured, spreading from WipeDir
float ws = max(WipeSoftness, 1e-3);
float T = lerp(1.0 + ws + 0.01, -1.0 - ws - 0.01, saturate(Ocean));
float oceanMask = smoothstep(T - ws, T + ws, dot(p, wd));
// land growth field: mountain tops first (local radius) + 2-octave value noise on the sphere
float n = 0.0; float amp = 0.5; float3 q = p * NoiseScale + 17.0;
for (int o = 0; o < 2; o++)
{
    float3 i0 = floor(q); float3 f = frac(q); float3 u = f * f * (3.0 - 2.0 * f);
    float b = dot(i0, float3(127.1, 311.7, 74.7));
    float4 z0 = frac(sin(b + float4(0.0, 127.1, 311.7, 438.8)) * 43758.5453);
    float4 z1 = frac(sin(b + 74.7 + float4(0.0, 127.1, 311.7, 438.8)) * 43758.5453);
    float4 zz = lerp(z0, z1, u.z);
    float2 yy = lerp(zz.xy, zz.zw, u.y);
    n += amp * lerp(yy.x, yy.y, u.x);
    amp *= 0.5; q = q * 2.03 + 5.1;
}
n = saturate(n / 0.75);
float h = saturate((r - GrowMinCm) / max(GrowMaxCm - GrowMinCm, 1e-3));
float g = saturate(lerp(h, n, NoiseAmount));
float ls = max(LandSoftness, 1e-3);
float TL = lerp(1.0 + ls + 0.01, -ls - 0.01, saturate(Land));
float show = smoothstep(TL - ls, TL + ls, g);
float3 col = lerp(c, Hidden.rgb, lm * (1.0 - show));
return lerp(White.rgb, col, oceanMask);
"""

SPROUT_WPO_HLSL = r"""
// SproutLandSink: push land vertices toward the sphere centre (local space, crack-free radial direction)
float lm = saturate((Color.g - max(Color.r, Color.b)) * Gain);
float3 d = LocalPos.xyz - Center.xyz;
float3 dir = d / max(length(d), 1e-4);
return -dir * (Depth * (1.0 - saturate(Rise)) * lm);
"""

def build_earth():
    src = unreal.load_asset(SRC_MASTER)
    if eal.does_asset_exist(EARTH):
        mat = unreal.load_asset(EARTH)
        wipe_graph(mat)
        clone_master_graph(src, mat)
        log("M_SproutEarth existed: graph re-cloned from M_Clay_Master")
    else:
        mat = eal.duplicate_asset(SRC_MASTER, EARTH)
        log("M_SproutEarth duplicated from M_Clay_Master")
    # locate clay nodes
    grade = mel.get_material_property_input_node(mat, MP.MP_BASE_COLOR)          # ClayColorAdjust custom
    emis_mul = mel.get_material_property_input_node(mat, MP.MP_EMISSIVE_COLOR)    # Custom_1 * EmissiveStrength
    tex = mel.get_inputs_for_material_expression(mat, grade)[0]                  # BaseColor texture sample
    assert grade.get_class().get_name() == "MaterialExpressionCustom", grade
    assert tex.get_class().get_name() == "MaterialExpressionTextureSampleParameter2D", tex
    log("grade", grade.get_name(), "tex", tex.get_name(), str(tex.get_editor_property("parameter_name")), "emis", emis_mul.get_name())
    gx = grade.get_editor_property("material_expression_editor_x"); gy = grade.get_editor_property("material_expression_editor_y")
    X = gx - 900; Y = gy - 200

    # parameters (defaults = original Earth look)
    p_ocean = scalar(mat, "SproutOcean", 1.0, X - 400, Y, 1)
    p_land = scalar(mat, "SproutLand", 1.0, X - 400, Y + 80, 2)
    p_rise = scalar(mat, "SproutLandRise", 1.0, X - 400, Y + 160, 3)
    p_glow = scalar(mat, "SproutGlow", 0.0, X - 400, Y + 240, 4)
    p_wipe = vector(mat, "WipeDir", (0.0, 0.0, 1.0, 0.0), X - 400, Y + 320, 10)
    p_ctr = vector(mat, "EarthCenterLocal", (0.0, 0.0, 115.75, 0.0), X - 400, Y + 520, 11)
    p_white = vector(mat, "WhiteClay", (0.93, 0.93, 0.95, 1.0), X - 400, Y + 720, 12)
    p_hidden = vector(mat, "LandHiddenColor", (0.046, 0.231, 0.703, 1.0), X - 400, Y + 920, 13)
    p_wsoft = scalar(mat, "WipeSoftness", 0.15, X - 650, Y, 20)
    p_lsoft = scalar(mat, "LandSoftness", 0.12, X - 650, Y + 80, 21)
    p_gain = scalar(mat, "LandMaskGain", 6.0, X - 650, Y + 160, 22)
    p_gmin = scalar(mat, "LandGrowMinCm", 100.0, X - 650, Y + 240, 23)
    p_gmax = scalar(mat, "LandGrowMaxCm", 120.0, X - 650, Y + 320, 24)
    p_nsc = scalar(mat, "LandNoiseScale", 3.0, X - 650, Y + 400, 25)
    p_namt = scalar(mat, "LandNoiseAmount", 0.35, X - 650, Y + 480, 26)
    p_depth = scalar(mat, "LandDepthCm", 20.0, X - 650, Y + 560, 27)
    p_vgain = scalar(mat, "LandVertexMaskGain", 20.0, X - 650, Y + 640, 28)

    # local position (absolute world position, excluding shader offsets -> local space)
    wp = new_expr(mat, unreal.MaterialExpressionWorldPosition, X - 900, Y + 1100)
    wp.set_editor_property("world_position_shader_offset", unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    tp = new_expr(mat, unreal.MaterialExpressionTransformPosition, X - 650, Y + 1100)
    tp.set_editor_property("transform_source_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    tp.set_editor_property("transform_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
    link(wp, "", tp, "")

    # pixel: SproutEarthColor between the BaseColor texture and the clay grading
    sc = custom(mat, "SproutEarthColor", SPROUT_COLOR_HLSL,
                ["Color", "LocalPos", "Center", "WipeDir", "Ocean", "WipeSoftness", "Land", "LandSoftness",
                 "LandMaskGain", "GrowMinCm", "GrowMaxCm", "NoiseScale", "NoiseAmount", "White", "Hidden"], X, Y)
    for src_e, src_out, pin in [(tex, "RGB", "Color"), (tp, "", "LocalPos"), (p_ctr, "", "Center"), (p_wipe, "", "WipeDir"),
                                (p_ocean, "", "Ocean"), (p_wsoft, "", "WipeSoftness"), (p_land, "", "Land"),
                                (p_lsoft, "", "LandSoftness"), (p_gain, "", "LandMaskGain"), (p_gmin, "", "GrowMinCm"),
                                (p_gmax, "", "GrowMaxCm"), (p_nsc, "", "NoiseScale"), (p_namt, "", "NoiseAmount"),
                                (p_white, "", "White"), (p_hidden, "", "Hidden")]:
        link(src_e, src_out, sc, pin)
    link(sc, "", grade, "Color")   # replaces tex -> grade.Color

    # emissive: original + graded colour * SproutGlow
    gm = new_expr(mat, unreal.MaterialExpressionMultiply, gx + 300, gy + 300)
    link(grade, "", gm, "A"); link(p_glow, "", gm, "B")
    add = new_expr(mat, unreal.MaterialExpressionAdd, gx + 550, gy + 350)
    link(emis_mul, "", add, "A"); link(gm, "", add, "B")
    mel.connect_material_property(add, "", MP.MP_EMISSIVE_COLOR)

    # vertex: BaseColor sampled at explicit mip 4 (128 px; seams agree) -> radial sink
    vt = new_expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, X, Y + 1300)
    vt.set_editor_property("parameter_name", "BaseColor")
    vt.set_editor_property("texture", tex.get_editor_property("texture"))
    vt.set_editor_property("sampler_type", tex.get_editor_property("sampler_type"))
    vt.set_editor_property("group", tex.get_editor_property("group"))
    vt.set_editor_property("mip_value_mode", unreal.TextureMipValueMode.TMVM_MIP_LEVEL)
    vt.set_editor_property("const_mip_value", 4)
    wc = custom(mat, "SproutLandSink", SPROUT_WPO_HLSL, ["Color", "LocalPos", "Center", "Rise", "Depth", "Gain"], X + 400, Y + 1300)
    for src_e, src_out, pin in [(vt, "RGB", "Color"), (tp, "", "LocalPos"), (p_ctr, "", "Center"), (p_rise, "", "Rise"),
                                (p_depth, "", "Depth"), (p_vgain, "", "Gain")]:
        link(src_e, src_out, wc, pin)
    tv = new_expr(mat, unreal.MaterialExpressionTransform, X + 800, Y + 1300)
    tv.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
    tv.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    link(wc, "", tv, "")
    mel.connect_material_property(tv, "", MP.MP_WORLD_POSITION_OFFSET)

    mel.recompile_material(mat)
    eal.save_asset(EARTH, only_if_is_dirty=False)
    return mat

def build_earth_mi(parent):
    src = unreal.load_asset(SRC_MI)
    if eal.does_asset_exist(EARTH_MI):
        mi = unreal.load_asset(EARTH_MI)
        mel.clear_all_material_instance_parameters(mi)
    else:
        d, n = EARTH_MI.rsplit("/", 1)
        mi = tools.create_asset(n, d, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    names_s = set(str(n) for n in mel.get_scalar_parameter_names(parent))
    names_v = set(str(n) for n in mel.get_vector_parameter_names(parent))
    names_t = set(str(n) for n in mel.get_texture_parameter_names(parent))
    for x in src.get_editor_property("scalar_parameter_values"):
        n = str(x.parameter_info.name)
        if n in names_s:
            mel.set_material_instance_scalar_parameter_value(mi, n, x.parameter_value); log("MI scalar", n, x.parameter_value)
        else:
            log("MI scalar skipped (not a parent parameter)", n)
    for x in src.get_editor_property("vector_parameter_values"):
        n = str(x.parameter_info.name)
        if n in names_v:
            mel.set_material_instance_vector_parameter_value(mi, n, x.parameter_value); log("MI vector", n)
    for x in src.get_editor_property("texture_parameter_values"):
        n = str(x.parameter_info.name)
        if n in names_t:
            mel.set_material_instance_texture_parameter_value(mi, n, x.parameter_value); log("MI texture", n, x.parameter_value.get_path_name())
    mel.update_material_instance(mi)
    eal.save_asset(EARTH_MI, only_if_is_dirty=False)
    return mi

# ============================================================ 3. Text + logo
TEXT_OPACITY_HLSL = r"""
// distance-field font edge with screen-space anti-aliasing (same 0.5 threshold as the engine text material)
float a = FontS.r;
float w = max(fwidth(a), 1e-4);
float df = saturate((a - 0.5) / (1.5 * w) + 0.5);
return saturate(lerp(a, df, DistanceField) * Opacity * VCA);
"""

def build_text():
    mat = ensure_material(TEXT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", False)
    col = vector(mat, "TextColor", (0.05, 0.25, 0.95, 1.0), -900, -200, 1)
    op = scalar(mat, "TextOpacity", 1.0, -900, 100, 2)
    dfp = scalar(mat, "FontDistanceField", 1.0, -900, 200, 3)
    vc = new_expr(mat, unreal.MaterialExpressionVertexColor, -900, 0)
    font = new_expr(mat, unreal.MaterialExpressionFontSampleParameter, -900, 320)
    font.set_editor_property("parameter_name", "Font")
    font.set_editor_property("font", unreal.load_asset("/Engine/EngineFonts/RobotoDistanceField"))
    font.set_editor_property("font_texture_page", 0)
    cm = mask_rgb(mat, col, -600, -200)
    vm = mask_rgb(mat, vc, -600, 0)
    mul = new_expr(mat, unreal.MaterialExpressionMultiply, -350, -100)
    link(cm, "", mul, "A"); link(vm, "", mul, "B")
    mel.connect_material_property(mul, "", MP.MP_EMISSIVE_COLOR)
    oc = custom(mat, "SproutTextOpacity", TEXT_OPACITY_HLSL, ["FontS", "DistanceField", "Opacity", "VCA"], -350, 200,
                unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    link(font, "", oc, "FontS"); link(dfp, "", oc, "DistanceField"); link(op, "", oc, "Opacity"); link(vc, "A", oc, "VCA")
    mel.connect_material_property(oc, "", MP.MP_OPACITY)
    mel.recompile_material(mat)
    eal.save_asset(TEXT, only_if_is_dirty=False)
    return mat

def pick_white_texture():
    cands = ["/Engine/EngineResources/WhiteSquareTexture", "/Engine/EngineResources/White",
             "/Engine/EngineMaterials/WhiteSquareTexture", "/Engine/EngineResources/DefaultTexture"]
    best = None
    for p in cands:
        if not eal.does_asset_exist(p):
            continue
        t = unreal.load_asset(p)
        try:
            info = (bool(t.get_editor_property("srgb")), str(t.get_editor_property("compression_settings")))
        except Exception:
            info = None
        log("white candidate", p, info)
        if best is None and info is not None:
            best = (t, info)
    return best

def build_logo():
    mat = ensure_material(LOGO)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", False)
    t, (srgb, comp) = pick_white_texture()
    ts = new_expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, 0)
    ts.set_editor_property("parameter_name", "LogoTexture")
    ts.set_editor_property("texture", t)
    st = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if srgb else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
    ts.set_editor_property("sampler_type", st)
    log("logo default texture", t.get_path_name(), "srgb", srgb, comp, "sampler", st)
    tint = vector(mat, "Tint", (1.0, 1.0, 1.0, 1.0), -900, -300, 1)
    lop = scalar(mat, "LogoOpacity", 1.0, -900, 300, 2)
    tm = mask_rgb(mat, tint, -600, -300)
    mul = new_expr(mat, unreal.MaterialExpressionMultiply, -350, -150)
    link(ts, "RGB", mul, "A"); link(tm, "", mul, "B")
    mel.connect_material_property(mul, "", MP.MP_EMISSIVE_COLOR)
    om = new_expr(mat, unreal.MaterialExpressionMultiply, -350, 150)
    link(ts, "A", om, "A"); link(lop, "", om, "B")
    mel.connect_material_property(om, "", MP.MP_OPACITY)
    mel.recompile_material(mat)
    eal.save_asset(LOGO, only_if_is_dirty=False)
    return mat

# ============================================================ checks
def describe(m):
    r = {"scalars": {}, "vectors": {}, "textures": {}}
    inst = isinstance(m, unreal.MaterialInstance)
    for n in mel.get_scalar_parameter_names(m):
        r["scalars"][str(n)] = (mel.get_material_instance_scalar_parameter_value(m, n) if inst else mel.get_material_default_scalar_parameter_value(m, n))
    for n in mel.get_vector_parameter_names(m):
        v = (mel.get_material_instance_vector_parameter_value(m, n) if inst else mel.get_material_default_vector_parameter_value(m, n))
        r["vectors"][str(n)] = [round(v.r, 4), round(v.g, 4), round(v.b, 4), round(v.a, 4)]
    for n in mel.get_texture_parameter_names(m):
        t = (mel.get_material_instance_texture_parameter_value(m, n) if inst else mel.get_material_default_texture_parameter_value(m, n))
        r["textures"][str(n)] = t.get_path_name() if t else None
    if not inst:
        r["num_expressions"] = mel.get_num_material_expressions(m)
        try:
            st = mel.get_statistics(m)
            r["stats"] = {k: st.get_editor_property(k) for k in ["num_vertex_shader_instructions", "num_pixel_shader_instructions", "num_samplers"]}
        except Exception as ex:
            r["stats"] = "n/a " + str(ex)
        conn = {}
        for p in ["MP_BASE_COLOR", "MP_EMISSIVE_COLOR", "MP_OPACITY", "MP_WORLD_POSITION_OFFSET", "MP_NORMAL", "MP_ROUGHNESS", "MP_METALLIC"]:
            n = mel.get_material_property_input_node(m, getattr(MP, p))
            conn[p] = n.get_name() if n else None
        r["property_inputs"] = conn
        r["blend"] = str(m.get_editor_property("blend_mode")); r["shading"] = str(m.get_editor_property("shading_model"))
    return r

def main():
    res = {}
    try:
        e = build_earth(); res["M_SproutEarth"] = describe(e)
        mi = build_earth_mi(e); res["MI_SproutEarth"] = describe(mi)
        res["MI_EarthRound_Mic(src)"] = describe(unreal.load_asset(SRC_MI))
        t = build_text(); res["M_SproutText"] = describe(t)
        l = build_logo(); res["M_SproutLogoImage"] = describe(l)
    except Exception as ex:
        import traceback; log("EXCEPTION", traceback.format_exc())
    res["exists"] = {p: eal.does_asset_exist(p) for p in [EARTH, EARTH_MI, TEXT, LOGO]}
    res["log"] = LOG
    if REPORT:
        json.dump(res, open(REPORT, "w", encoding="utf-8"), ensure_ascii=False, indent=1, default=str)
    log("DONE", json.dumps(res["exists"]))

main()
