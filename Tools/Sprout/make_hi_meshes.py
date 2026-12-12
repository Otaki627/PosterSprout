# -*- coding: utf-8 -*-
# =============================================================================
# make_hi_meshes.py  (SPROUT v2)
#
# [日本語]
#   粘土メッシュ 55 個の「なめらか・高ポリ版」を作るスクリプトです。
#   元のメッシュ (/Game/Artwork/ClayAssets/Meshes/SM_xxx) には一切さわらず、
#   コピーを /Game/Sprout/Meshes/Hi/SM_xxx_Hi として作ります。
#   - 形を丸く保ったまま三角形を細かく分割します (PN テッセレーション)。
#     通常は約 4 倍、最初に「プルン」と出てくる主役 SM_Mic_PinkBlobCell は約 16 倍。
#   - マテリアル・UV・原点 (ピボット)・大きさは元と同じです。
#   - Nanite はオフ、コリジョンは箱 1 個だけ (軽い) にしています。
#   何度実行しても大丈夫です (REBUILD=True なら作り直し、False なら既にあるものは飛ばす)。
#   Unreal をヘッドレスで動かして実行します:
#     UnrealEditor-Cmd.exe "<PosterSprout.uproject>" -run=pythonscript
#        -script="<このファイル>" -unattended -nullrhi -stdout
#   必要なプラグイン: GeometryScripting (PosterSprout.uproject で有効化済み)。
#
# [English]
#   Builds smoother, higher-vertex copies of the 55 clay meshes for close-ups and
#   per-vertex jelly deformation. Originals are only read, never modified/saved.
#   Output: /Game/Sprout/Meshes/Hi/SM_<Name>_Hi (same material slots/materials,
#   same UVs, same pivot, same size). Method: Geometry Script PN tessellation
#   (curved PN triangles keep the silhouette round, no shrinking), normals
#   recomputed smooth, UV seams kept. Level 1 = 4x tris, level 2 = 9x, level 3 = 16x.
#   Re-runnable: REBUILD=True deletes and rebuilds existing Hi meshes; False skips them.
#   Needs the engine plugin "GeometryScripting" (enabled in PosterSprout.uproject).
# =============================================================================
import json
import os
import warnings
import unreal

warnings.filterwarnings("ignore", category=DeprecationWarning)

# ---------------- parameters ----------------
SRC_DIR = "/Game/Artwork/ClayAssets/Meshes"
# v2 defaults; SPROUT_HI_DIR / SPROUT_HI_SUFFIX / SPROUT_HI_LEVEL make other sets (v3 "Bloom": denser, for the bud-opening deformation)
DST_DIR = os.environ.get("SPROUT_HI_DIR", "/Game/Sprout/Meshes/Hi")
SUFFIX = os.environ.get("SPROUT_HI_SUFFIX", "_Hi")
DEFAULT_LEVEL = int(os.environ.get("SPROUT_HI_LEVEL", "1"))   # PN level: 1 -> 4x triangles, 2 -> 9x
HERO_LEVELS = {"SM_Mic_PinkBlobCell": 3}   # 3 -> 16x triangles (hero close-up)
REBUILD = False              # True: rebuild existing Hi meshes / False: skip them
COLLISION = "box"            # "box" = one simple box, "none" = no simple shapes
ONLY = [n for n in os.environ.get("SPROUT_HI_ONLY", "").split(",") if n]  # test subset; empty = all
REPORT = os.path.join(os.environ.get("SPROUT_HI_REPORT_DIR", unreal.Paths.project_saved_dir()),
                      "make_hi_meshes_report.json")

NAMES = """SM_Mic_PinkBlobCell SM_Mic_Volvox SM_Mic_OrangeBrain SM_Mic_BluePompom
SM_Mic_YellowPurpleOrb SM_Ngt_PlanetGreenOrange SM_Ngt_PlanetBlueSmall SM_GrassClump4_Mic
SM_StemLeafy_Mic SM_Ngt_GreenSprouts SM_Ngt_RedWeed SM_Ngt_GreenPod SM_Mic_AmoebaPink
SM_Mic_BlueTentacleTuft SM_Mic_Coccolith SM_Mic_CopepodOrange SM_Mic_FishEgg
SM_Mic_FuzzyCaterpillar SM_Mic_Foraminifera SM_Mic_NudibranchPink SM_Mic_RingedOrbPink
SM_Mic_Rotifer SM_Mic_Stentor SM_Mic_Tardigrade SM_Mic_WhiteAnemone SM_Mic_Vorticella
SM_Mic_HaloOrbCell SM_Dia_DiamondRhomb SM_Dia_Triangle SM_Dia_EyeDisc SM_Dia_TriceratiumStar
SM_Dia_PentagonStar SM_Dia_SpindleIrid SM_Dia_NaviculaBoat SM_Dia_SurirellaOval
SM_Dia_CoscinodiscusIrid SM_Mic_SunOrb SM_Mic_RadiolarianStar SM_Mic_SnowflakeRadiolarian
SM_Mic_SpiralGalaxyCell SM_Mic_Ceratium SM_Mic_Pyrocystis SM_Ngt_YellowEyeSun
SM_Ngt_RedRingDisc SM_Ngt_YellowBunny SM_Ngt_RedImp SM_Ngt_TinyAstronaut SM_Ngt_GemCrystals
SM_Ngt_GreenEyeTadpole SM_Ngt_YellowFlyingFish SM_Mic_SeaAngel SM_Mic_HydromedusaKnobs
SM_Mic_VeligerSnail SM_Mic_Bipinnaria SM_Mic_PteropodBlue""".split()

GS = unreal.GeometryScript_AssetUtils
EAL = unreal.EditorAssetLibrary
SML = unreal.EditorStaticMeshLibrary


def log(*a):
    unreal.log("HIMESH " + " ".join(str(x) for x in a))


def read_lod0(sm):
    dm = unreal.DynamicMesh()
    opts = unreal.GeometryScriptCopyMeshFromAssetOptions()
    opts.set_editor_property("apply_build_settings", True)   # same normals as the built mesh
    opts.set_editor_property("request_tangents", False)
    lod = unreal.GeometryScriptMeshReadLOD()
    lod.set_editor_property("lod_type", unreal.GeometryScriptLODType.SOURCE_MODEL)
    lod.set_editor_property("lod_index", 0)
    r = GS.copy_mesh_from_static_mesh_v2(sm, dm, opts, lod, True)
    outcome = r[1] if isinstance(r, tuple) else None
    if outcome is not None and outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError("copy_mesh_from_static_mesh failed: %s" % sm.get_path_name())
    return dm


def _first(v):
    return v[0] if isinstance(v, tuple) else v


def stats(dm):
    bb = unreal.GeometryScript_MeshQueries.get_mesh_bounding_box(dm)
    return {
        "tris": dm.get_triangle_count(),
        "verts": _first(unreal.GeometryScript_MeshQueries.get_vertex_count(dm)),
        "min": [bb.min.x, bb.min.y, bb.min.z],
        "max": [bb.max.x, bb.max.y, bb.max.z],
        "uv_sets": _first(unreal.GeometryScript_MeshQueries.get_num_uv_sets(dm)),
        "uv_islands": _first(unreal.GeometryScript_MeshQueries.get_num_uv_islands(dm, 0)),
    }


def bounds_err(a, b):
    """max |difference| of the bounding box corners, as % of the largest original extent"""
    ext = max(a["max"][i] - a["min"][i] for i in range(3))
    d = max(max(abs(a["min"][i] - b["min"][i]), abs(a["max"][i] - b["max"][i])) for i in range(3))
    return 100.0 * d / max(ext, 1e-6)


def build_one(name):
    src_path = SRC_DIR + "/" + name
    dst_name = name + SUFFIX
    dst_path = DST_DIR + "/" + dst_name
    if EAL.does_asset_exist(dst_path):
        if not REBUILD:
            log("skip (exists)", dst_path)
            return None
        EAL.delete_asset(dst_path)

    src = EAL.load_asset(src_path)
    if src is None:
        raise RuntimeError("missing source " + src_path)
    level = HERO_LEVELS.get(name, DEFAULT_LEVEL)

    dm = read_lod0(src)
    before = stats(dm)

    # --- smooth subdivision: PN triangles (keeps a curved silhouette, no shrink) ---
    pn = unreal.GeometryScriptPNTessellateOptions()
    pn.set_editor_property("recompute_normals", True)
    unreal.GeometryScript_MeshSubdivide.apply_pn_tessellation(dm, pn, level)
    after = stats(dm)

    # --- new asset = duplicate of the original (keeps slots, materials, settings) ---
    hi = EAL.duplicate_asset(src_path, dst_path)
    if hi is None:
        raise RuntimeError("duplicate failed " + dst_path)

    # keep our smooth normals; tangents from MikkTSpace
    bs = SML.get_lod_build_settings(hi, 0)
    bs.set_editor_property("recompute_normals", False)
    bs.set_editor_property("recompute_tangents", True)
    SML.set_lod_build_settings(hi, 0, bs)

    wopts = unreal.GeometryScriptCopyMeshToAssetOptions()
    wopts.set_editor_property("replace_materials", False)
    wopts.set_editor_property("enable_recompute_normals", False)
    wopts.set_editor_property("enable_recompute_tangents", False)
    wopts.set_editor_property("enable_remove_degenerates", False)
    wopts.set_editor_property("emit_transaction", False)
    wopts.set_editor_property("apply_nanite_settings", True)
    ns = wopts.get_editor_property("nanite_settings")
    ns.set_editor_property("enabled", False)
    wopts.set_editor_property("nanite_settings", ns)
    wlod = unreal.GeometryScriptMeshWriteLOD()
    wlod.set_editor_property("lod_index", 0)
    r = GS.copy_mesh_to_static_mesh(dm, hi, wopts, wlod, True)
    outcome = r[1] if isinstance(r, tuple) else None
    if outcome is not None and outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError("copy_mesh_to_static_mesh failed " + dst_path)

    # Nanite off (explicit), collision: simple only
    n2 = hi.get_editor_property("nanite_settings")
    n2.set_editor_property("enabled", False)
    hi.set_editor_property("nanite_settings", n2)
    SML.remove_collisions(hi)
    body = hi.get_editor_property("body_setup")
    if body:
        body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_DEFAULT)
    if COLLISION == "box":
        SML.add_simple_collisions(hi, unreal.ScriptingCollisionShapeType.BOX)

    EAL.save_loaded_asset(hi, False)

    # --- verify: read the saved Hi asset back ---
    check = stats(read_lod0(EAL.load_asset(dst_path)))
    src_mats = [s.material_interface.get_path_name() if s.material_interface else None for s in src.static_materials]
    hi_mats = [s.material_interface.get_path_name() if s.material_interface else None for s in hi.static_materials]
    rec = {
        "src": src_path, "dst": dst_path, "level": level,
        "before": before, "after_tess": after, "saved": check,
        "tri_ratio": check["tris"] / float(max(before["tris"], 1)),
        "bounds_err_pct": bounds_err(before, check),
        "materials_match": src_mats == hi_mats, "materials": hi_mats,
        "slots": [str(s.material_slot_name) for s in hi.static_materials],
        "nanite": hi.get_editor_property("nanite_settings").enabled,
        "simple_collision": SML.get_simple_collision_count(hi),
    }
    log(name, "tris %d -> %d (x%.2f)" % (before["tris"], check["tris"], rec["tri_ratio"]),
        "bounds err %.3f%%" % rec["bounds_err_pct"], "uv islands %d -> %d" % (before["uv_islands"], check["uv_islands"]),
        "mats ok" if rec["materials_match"] else "MATS DIFFER")
    return rec


def main():
    names = ONLY or NAMES
    report = {}
    errors = []
    for n in names:
        try:
            rec = build_one(n)
            if rec:
                report[n] = rec
        except Exception as e:  # keep going, report at the end
            errors.append((n, str(e)))
            log("ERROR", n, e)
    d = os.path.dirname(REPORT)
    if d and not os.path.isdir(d):
        os.makedirs(d)
    with open(REPORT, "w") as f:
        json.dump({"meshes": report, "errors": errors}, f, indent=1)
    log("DONE built=%d errors=%d report=%s" % (len(report), len(errors), REPORT))


main()
