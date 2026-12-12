# -*- coding: utf-8 -*-
# =============================================================================
# make_jelly_materials.py
# 日本語: クレイのオブジェクトを「プルン」とゼリーのように揺らすマテリアルを作るスクリプト。
#   - M_SproutJelly : M_Clay_Master をそのまま複製(見た目・パラメータは同じ)し、
#                     頂点を動かす仕組み(ワールド位置オフセット)だけを追加したもの。
#   - Jelly/MI_xxx_Jelly : 55 個のクレイ用マテリアルインスタンスと同じ設定(テクスチャ等)の子。
#   - Content/Sprout/Data/JellyMaterialMap.json : 「元のマテリアル → ゼリー版」の対応表(C++ が読む)。
#   揺れの強さ JellyAmp が 0 のときは頂点は一切動かず、元と全く同じ見た目です。
#   C++ からはオブジェクトごとに JellyTime(きっかけからの秒数) と JellyAmp(強さ) を渡すだけで揺れます。
#   底(一番下)は動かないので、地面に置いた物は浮きません。
#   /Game/Sprout 以外のアセットは読むだけで、変更・保存しません。何度でも再実行できます。
# English: Builds /Game/Sprout/Materials/M_SproutJelly (= M_Clay_Master + jelly World Position Offset),
#   one MI per clay MI under /Game/Sprout/Materials/Jelly (<MIName>_Jelly, same overrides, parent M_SproutJelly)
#   and Content/Sprout/Data/JellyMaterialMap.json {original MI object path: jelly MI object path}.
#   Scalar parameters (group "Jelly"; WPO is exactly 0 while JellyAmp = 0 or JellyTime < 0):
#     JellyTime  -1   seconds since the latest trigger (< 0 = off). Drive it every frame from C++.
#     JellyAmp    0   strength 0..1, relative to the object's height (0.5 = clearly visible wobble)
#     JellyFreq   3.2 Hz
#     JellyDecay  3.5 1/s  (envelope exp(-JellyDecay * JellyTime))
#     JellyDirAngle 0 degrees, sway direction around local Z (0 = local +X)
#     JellyLag    1.6 radians, how far the top lags behind the base
#     JellyBoundsScale 1  set to the component's BoundsScale if C++ changes it (local bounds include it)
#   Motion is computed in object space from the object's local bounds (bottom = min Z, height = max Z - min Z)
#   and converted to world with the object's transform, so it scales with the object.
# Run (PowerShell; build with -nullrhi, compile check with -AllowCommandletRendering -RenderOffscreen):
#   UnrealEditor-Cmd.exe "<project>/PosterSprout.uproject" -run=pythonscript
#       -script="<this file>" -unattended -nullrhi -nosplash -stdout
#   Optional env: JELLY_REPORT=<json path> writes a build report.
# =============================================================================
import unreal, json, os

mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
LOG = []
def log(*a):
    s = " ".join(str(x) for x in a); LOG.append(s); unreal.log_warning("[JELLY] " + s)

# SPROUT_JELLY_VARIANT=bloom builds a separate v3 set (M_SproutBloom, Materials/Bloom, BloomMaterialMap.json) that adds
# the bud-opening curl (BloomOpen 0 = curled inward like a closed bud, 1 = open = no change). The default (v2) set is unchanged.
VARIANT = os.environ.get("SPROUT_JELLY_VARIANT", "")
BLOOM = VARIANT == "bloom"
FOLDER = "/Game/Sprout/Materials"
MI_FOLDER = FOLDER + ("/Bloom" if BLOOM else "/Jelly")
SRC_MASTER = "/Game/Artwork/ClayAssets/Materials/M_Clay_Master"
JELLY = FOLDER + ("/M_SproutBloom" if BLOOM else "/M_SproutJelly")
MI_SUFFIX = "_Bloom" if BLOOM else "_Jelly"
MESH_DIR = "/Game/Artwork/ClayAssets/Meshes/"
MAP_JSON = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), "Sprout", "Data", "BloomMaterialMap.json" if BLOOM else "JellyMaterialMap.json")
REPORT = os.environ.get("JELLY_REPORT", "")
MP = unreal.MaterialProperty
GROUP = "Jelly"

MESHES = """SM_Mic_PinkBlobCell, SM_Mic_Volvox, SM_Mic_OrangeBrain, SM_Mic_BluePompom, SM_Mic_YellowPurpleOrb,
SM_Ngt_PlanetGreenOrange, SM_Ngt_PlanetBlueSmall, SM_GrassClump4_Mic, SM_StemLeafy_Mic, SM_Ngt_GreenSprouts, SM_Ngt_RedWeed,
SM_Ngt_GreenPod, SM_Mic_AmoebaPink, SM_Mic_BlueTentacleTuft, SM_Mic_Coccolith, SM_Mic_CopepodOrange, SM_Mic_FishEgg,
SM_Mic_FuzzyCaterpillar, SM_Mic_Foraminifera, SM_Mic_NudibranchPink, SM_Mic_RingedOrbPink, SM_Mic_Rotifer, SM_Mic_Stentor,
SM_Mic_Tardigrade, SM_Mic_WhiteAnemone, SM_Mic_Vorticella, SM_Mic_HaloOrbCell, SM_Dia_DiamondRhomb, SM_Dia_Triangle,
SM_Dia_EyeDisc, SM_Dia_TriceratiumStar, SM_Dia_PentagonStar, SM_Dia_SpindleIrid, SM_Dia_NaviculaBoat, SM_Dia_SurirellaOval,
SM_Dia_CoscinodiscusIrid, SM_Mic_SunOrb, SM_Mic_RadiolarianStar, SM_Mic_SnowflakeRadiolarian, SM_Mic_SpiralGalaxyCell,
SM_Mic_Ceratium, SM_Mic_Pyrocystis, SM_Ngt_YellowEyeSun, SM_Ngt_RedRingDisc, SM_Ngt_YellowBunny, SM_Ngt_RedImp,
SM_Ngt_TinyAstronaut, SM_Ngt_GemCrystals, SM_Ngt_GreenEyeTadpole, SM_Ngt_YellowFlyingFish, SM_Mic_SeaAngel,
SM_Mic_HydromedusaKnobs, SM_Mic_VeligerSnail, SM_Mic_Bipinnaria, SM_Mic_PteropodBlue"""
MESHES = [m.strip() for m in MESHES.replace("\n", " ").split(",") if m.strip()]
# SPROUT_JELLY_EXTRA="SM_a,SM_b": more meshes whose materials get a jelly/bloom copy (v4: the poster's ground objects)
MESHES += [m.strip() for m in os.environ.get("SPROUT_JELLY_EXTRA", "").split(",") if m.strip() and m.strip() not in MESHES]

# name, default, sort priority   (defaults: jelly off)
PARAMS = [("JellyTime", -1.0, 1), ("JellyAmp", 0.0, 2), ("JellyFreq", 3.2, 3), ("JellyDecay", 3.5, 4),
          ("JellyDirAngle", 0.0, 5), ("JellyLag", 1.6, 6), ("JellyBoundsScale", 1.0, 7)]
if BLOOM:
    PARAMS += [("BloomOpen", 1.0, 8), ("BloomCurl", 3.4, 9), ("BloomTwist", 1.2, 10)]

# ----------------------------------------------------------------- helpers (same as build_sprout_earth.py)
def new_expr(mat, cls, x, y):
    return mel.create_material_expression(mat, cls, x, y)

def scalar(mat, name, val, x, y, prio=0):
    e = new_expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", float(val))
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

CLONE_PROPS = {
    "MaterialExpressionTextureSampleParameter2D": ["parameter_name", "texture", "sampler_type", "group", "sort_priority", "const_coordinate", "mip_value_mode", "const_mip_value"],
    "MaterialExpressionScalarParameter": ["parameter_name", "default_value", "group", "sort_priority"],
    "MaterialExpressionVectorParameter": ["parameter_name", "default_value", "group", "sort_priority"],
    "MaterialExpressionConstant": ["r"],
    "MaterialExpressionMultiply": ["const_a", "const_b"],
    "MaterialExpressionCustom": ["code", "description", "output_type"],
}
def clone_master_graph(src, dst):
    """Copy the expression graph of src (M_Clay_Master) into dst (re-run path, dst already exists)."""
    made = {}
    order = []
    def walk(e):
        if e is None or e.get_name() in made:
            return
        cls = e.get_class().get_name()
        if cls not in CLONE_PROPS:
            log("clone: unknown expression class", cls)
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

# ============================================================ jelly motion (vertex shader, object space)
JELLY_WPO_HLSL = r"""
// SproutJelly: soft pudding wobble in object (local) space. Returns a LOCAL offset (converted to world after this node).
float3 o = float3(0.0, 0.0, 0.0);
float A = max(Amp, 0.0);
if (Time >= 0.0 && A > 0.0)
{
    float t = Time;
    // local bounds (undo the component BoundsScale so the real bottom stays planted)
    float bs = max(BoundsScale, 1e-3);
    float3 bc = 0.5 * (BMin + BMax);
    float3 be = 0.5 * (BMax - BMin) / bs;
    float zmin = bc.z - be.z;
    float H = max(2.0 * be.z, 1e-3);
    float h = saturate((LocalPos.z - zmin) / H);          // 0 = bottom (never moves), 1 = top
    float2 r = LocalPos.xy - bc.xy;                         // horizontal distance from the vertical axis
    float env = A * exp(-max(Decay, 0.0) * t);              // decaying strength
    float w = 6.2831853 * max(Freq, 0.0);
    float ang = radians(DirAngle);
    float2 dir = float2(cos(ang), sin(ang));
    float2 side = float2(-dir.y, dir.x);
    float hh = h * h;
    // 1) sway: the top follows the base with a phase delay (Lag), bend grows with height^2. All terms are 0 at t = 0.
    float sw  = sin(max(w * t - Lag * h, 0.0));
    float sw2 = sin(max(1.37 * w * t - 1.3 * Lag * h, 0.0));
    o.xy += (dir * (0.32 * sw) + side * (0.07 * sw2)) * (hh * H * env);
    // 2) squash & stretch with a volume-keeping feel: s > 0 = shorter and fatter in the middle
    float s = 0.20 * sin(1.12 * w * t) * env;
    float prof = sin(3.14159265 * min(h * 0.85, 1.0));    // 0 at the bottom, widest a bit above the middle
    o.z  += -s * H * h;
    o.xy += r * (0.85 * s * prof);
    // 3) small vertical squash wave running up the body + a soft lobed ripple around it
    o.z  += 0.035 * H * env * sin(3.14159265 * h) * sin(max(2.3 * w * t - 6.2831853 * h, 0.0));
    float th = atan2(r.y, r.x);
    o.xy += r * (0.05 * env * prof * sin(1.9 * w * t) * cos(3.0 * th + 1.7 * h));
}
return o;
"""

BLOOM_HLSL = r"""
// SproutBloom: the object starts curled inward like a closed bud and unfurls as BloomOpen goes 0 -> 1.
// Every vertical column of the object bends toward the middle axis (more at the top), with a slight spiral twist.
float Bo = saturate(BloomOpen);
if (Bo < 0.9995)
{
    float c = 1.0 - Bo;
    c = c * c * (3.0 - 2.0 * c);                              // soft in and out
    float bsb = max(BoundsScale, 1e-3);
    float3 cb = 0.5 * (BMin + BMax);
    float3 eb = 0.5 * (BMax - BMin) / bsb;
    float z0 = cb.z - eb.z;
    float Hb = max(2.0 * eb.z, 1e-3);
    float Rb = max(max(eb.x, eb.y), 1e-3);
    float2 rv = LocalPos.xy - cb.xy;
    float rho = length(rv);
    float2 nr = rho > 1e-4 ? rv / rho : float2(0.0, 0.0);
    float s = max(LocalPos.z - z0, 0.0);                      // height above the bottom = length along the column
    float k = max(Curl, 0.0) * c / Hb;                        // bend (radians per unit of height)
    float ang = k * s;
    float inward = k > 1e-5 ? (1.0 - cos(ang)) / k : 0.0;
    float zN = k > 1e-5 ? sin(ang) / k : s;
    float rhoN = max(rho - inward * saturate(rho / Rb) * 1.3, 0.06 * rho);
    float tw = Twist * c * (s / Hb);
    float2 nT = float2(nr.x * cos(tw) - nr.y * sin(tw), nr.x * sin(tw) + nr.y * cos(tw));
    float pinch = 1.0 - 0.45 * c;                             // folded in tight while closed
    float3 q = float3(cb.xy + nT * rhoN * pinch, z0 + zN);
    o += q - LocalPos;
}
return o;
"""

def build_jelly():
    src = unreal.load_asset(SRC_MASTER)
    if eal.does_asset_exist(JELLY):
        mat = unreal.load_asset(JELLY)
        wipe_graph(mat)
        clone_master_graph(src, mat)
        log("M_SproutJelly existed: graph re-cloned from M_Clay_Master")
    else:
        mat = eal.duplicate_asset(SRC_MASTER, JELLY)
        log("M_SproutJelly duplicated from M_Clay_Master")
    # extra usage flag so instanced meshes do not trigger a recompile/dirty at render time (look unchanged)
    try:
        mat.set_editor_property("used_with_instanced_static_meshes", True)
    except Exception as ex:
        log("usage flag", ex)
    grade = mel.get_material_property_input_node(mat, MP.MP_BASE_COLOR)
    X = grade.get_editor_property("material_expression_editor_x") - 200
    Y = grade.get_editor_property("material_expression_editor_y") + 1400

    ps = {}
    for i, (n, v, prio) in enumerate(PARAMS):
        ps[n] = scalar(mat, n, v, X - 700, Y + i * 90, prio)

    wp = new_expr(mat, unreal.MaterialExpressionWorldPosition, X - 1100, Y + 700)
    wp.set_editor_property("world_position_shader_offset", unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    tp = new_expr(mat, unreal.MaterialExpressionTransformPosition, X - 850, Y + 700)
    tp.set_editor_property("transform_source_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    tp.set_editor_property("transform_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
    link(wp, "", tp, "")
    lb = new_expr(mat, unreal.MaterialExpressionObjectLocalBounds, X - 850, Y + 850)

    pins = ["LocalPos", "BMin", "BMax", "Time", "Amp", "Freq", "Decay", "DirAngle", "Lag", "BoundsScale"]
    code = JELLY_WPO_HLSL
    if BLOOM:
        pins += ["BloomOpen", "Curl", "Twist"]
        code = JELLY_WPO_HLSL.replace("return o;", BLOOM_HLSL.strip().replace("return o;", "") + "\nreturn o;")
    jc = custom(mat, "SproutBloom" if BLOOM else "SproutJelly", code, pins, X, Y + 300)
    link(tp, "", jc, "LocalPos")
    if not link(lb, "Min", jc, "BMin"):
        raise RuntimeError("ObjectLocalBounds output 'Min' not found")
    link(lb, "Max", jc, "BMax")
    for pin, pn in [("Time", "JellyTime"), ("Amp", "JellyAmp"), ("Freq", "JellyFreq"), ("Decay", "JellyDecay"),
                    ("DirAngle", "JellyDirAngle"), ("Lag", "JellyLag"), ("BoundsScale", "JellyBoundsScale")]:
        link(ps[pn], "", jc, pin)
    if BLOOM:
        for pin, pn in [("BloomOpen", "BloomOpen"), ("Curl", "BloomCurl"), ("Twist", "BloomTwist")]:
            link(ps[pn], "", jc, pin)
    tv = new_expr(mat, unreal.MaterialExpressionTransform, X + 400, Y + 300)
    tv.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
    tv.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    link(jc, "", tv, "")
    mel.connect_material_property(tv, "", MP.MP_WORLD_POSITION_OFFSET)

    mel.recompile_material(mat)
    eal.save_asset(JELLY, only_if_is_dirty=False)
    return mat

# ============================================================ material instances
def collect_source_mis():
    master = unreal.load_asset(SRC_MASTER)
    mis, bad = {}, []
    for n in MESHES:
        p = MESH_DIR + n
        if not eal.does_asset_exist(p):
            bad.append((n, "mesh missing")); continue
        sm = unreal.load_asset(p)
        for i, s in enumerate(sm.get_editor_property("static_materials")):
            mi = s.get_editor_property("material_interface")
            par = mi.get_editor_property("parent") if isinstance(mi, unreal.MaterialInstanceConstant) else None
            if mi is None or par != master:
                bad.append((n, i, mi.get_path_name() if mi else None, par.get_path_name() if par else None)); continue
            mis.setdefault(mi.get_path_name(), mi)
    return mis, bad

def make_mi(src, parent):
    name = src.get_name() + MI_SUFFIX
    path = MI_FOLDER + "/" + name
    if eal.does_asset_exist(path):
        mi = unreal.load_asset(path)
        mel.clear_all_material_instance_parameters(mi)
    else:
        mi = tools.create_asset(name, MI_FOLDER, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    names_s = set(str(n) for n in mel.get_scalar_parameter_names(parent))
    names_v = set(str(n) for n in mel.get_vector_parameter_names(parent))
    names_t = set(str(n) for n in mel.get_texture_parameter_names(parent))
    for x in src.get_editor_property("scalar_parameter_values"):
        n = str(x.parameter_info.name)
        if n in names_s:
            mel.set_material_instance_scalar_parameter_value(mi, n, x.parameter_value)
        else:
            log("skip scalar", src.get_name(), n)
    for x in src.get_editor_property("vector_parameter_values"):
        n = str(x.parameter_info.name)
        if n in names_v:
            mel.set_material_instance_vector_parameter_value(mi, n, x.parameter_value)
        else:
            log("skip vector", src.get_name(), n)
    for x in src.get_editor_property("texture_parameter_values"):
        n = str(x.parameter_info.name)
        if n in names_t:
            mel.set_material_instance_texture_parameter_value(mi, n, x.parameter_value)
        else:
            log("skip texture", src.get_name(), n)
    for prop in ["base_property_overrides", "phys_material"]:
        try:
            mi.set_editor_property(prop, src.get_editor_property(prop))
        except Exception as ex:
            log("copy prop", prop, ex)
    mel.update_material_instance(mi)
    eal.save_asset(path, only_if_is_dirty=False)
    return mi

def check_mi(src, mi):
    """Compare every parameter value the original resolves with the jelly MI (must be identical)."""
    diffs = []
    for n in mel.get_scalar_parameter_names(src):
        a = mel.get_material_instance_scalar_parameter_value(src, n); b = mel.get_material_instance_scalar_parameter_value(mi, n)
        if abs(a - b) > 1e-6: diffs.append(("s", str(n), a, b))
    for n in mel.get_vector_parameter_names(src):
        a = mel.get_material_instance_vector_parameter_value(src, n); b = mel.get_material_instance_vector_parameter_value(mi, n)
        if max(abs(a.r - b.r), abs(a.g - b.g), abs(a.b - b.b), abs(a.a - b.a)) > 1e-6: diffs.append(("v", str(n)))
    for n in mel.get_texture_parameter_names(src):
        a = mel.get_material_instance_texture_parameter_value(src, n); b = mel.get_material_instance_texture_parameter_value(mi, n)
        if a != b: diffs.append(("t", str(n), a.get_path_name() if a else None, b.get_path_name() if b else None))
    return diffs

def main():
    res = {}
    try:
        mat = build_jelly()
        res["params"] = {str(n): mel.get_material_default_scalar_parameter_value(mat, n) for n in mel.get_scalar_parameter_names(mat)}
        res["num_expressions"] = {"jelly": mel.get_num_material_expressions(mat),
                                  "master": mel.get_num_material_expressions(unreal.load_asset(SRC_MASTER))}
        res["wpo_node"] = mel.get_material_property_input_node(mat, MP.MP_WORLD_POSITION_OFFSET).get_name()
        mis, bad = collect_source_mis()
        res["not_clay_master"] = bad
        log("source MIs", len(mis), "not M_Clay_Master:", bad)
        mapping, diffs = {}, {}
        for p, src in sorted(mis.items()):
            mi = make_mi(src, mat)
            mapping[p] = mi.get_path_name()
            d = check_mi(src, mi)
            if d: diffs[p] = d
        res["mi_count"] = len(mapping); res["param_diffs"] = diffs
        os.makedirs(os.path.dirname(MAP_JSON), exist_ok=True)
        with open(MAP_JSON, "w", encoding="utf-8") as f:
            json.dump(mapping, f, indent=1, ensure_ascii=False, sort_keys=True)
        log("wrote", MAP_JSON, len(mapping), "entries; param diffs:", len(diffs))
    except Exception:
        import traceback; log("EXCEPTION", traceback.format_exc())
    res["log"] = LOG
    if REPORT:
        json.dump(res, open(REPORT, "w", encoding="utf-8"), ensure_ascii=False, indent=1, default=str)
    log("DONE")

main()
