"""Poster Rain setup for MyProject4 (UE 5.6).

Run headless with the editor closed:
  UnrealEditor-Cmd.exe MyProject4.uproject -run=pythonscript -script=<this file> -unattended -nullrhi

What it does (never edits NewMap, LS_Poster or the existing MRQ presets):
  /Game/NewMap_Rain                       copy of NewMap with BP_PosterManager placed in it
  /Game/PosterRain/BP_FallingObject       Blueprint child of APosterRainItem
  /Game/PosterRain/BP_PosterManager       Blueprint child of APosterRainManager
  /Game/PosterRain/M_Clay_Master_Fade     copy of M_Clay_Master with FadeToWhite / FadeOpacity (masked, dithered)
  /Game/PosterRain/LS_PosterRain          copy of LS_Poster, 60 s at 30 fps
  /Game/PosterRain/MRQ_PosterRain_Video   MP4 1528x2160 preset (output: Desktop/Poster/Video)
  /Game/PosterRain/MRQ_PosterRain_Preview JPG 764x1080 preset for quick checks

Re-running is safe: existing assets are kept unless REBUILD is set below.
"""
import math
import os
import unreal

REBUILD = os.environ.get("POSTER_RAIN_REBUILD", "") == "1"

SRC_MAP = "/Game/NewMap"
RAIN_MAP = "/Game/NewMap_Rain"
FOLDER = "/Game/PosterRain"
SRC_MASTER = "/Game/ClayAssets/Materials/M_Clay_Master"
FADE_MAT = FOLDER + "/M_Clay_Master_Fade"
SRC_SEQ = "/Game/LS_Poster"
RAIN_SEQ = FOLDER + "/LS_PosterRain"
SRC_MRQ = "/Game/MRQ_Poster_A2_300ppi"
VIDEO_MRQ = FOLDER + "/MRQ_PosterRain_Video"
PREVIEW_MRQ = FOLDER + "/MRQ_PosterRain_Preview"

FPS = 30
SECONDS = 60
WARMUP_FRAMES = 32
VIDEO_RES = (1528, 2160)        # same 1:sqrt(2) portrait as the poster camera
PREVIEW_RES = (764, 1080)
VIDEO_DIR = "C:/Users/Otaki445/Desktop/Poster/Video"
PREVIEW_DIR = "C:/Users/Otaki445/Desktop/Poster/Video/Preview"

GLOBE_LABEL = "SM_EarthRound_Mic"
CAMERA_LABEL = "CineCameraActor"
FLOOR_LABEL = "Plane8"
WALK_MARGIN = 25.0
DITHER_FUNC = "/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA.DitherTemporalAA"              # cm kept free inside the floor edge

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(msg):
    unreal.log("##POSTERRAIN " + msg)


def fresh(path):
    """True when the asset must be (re)created."""
    if eal.does_asset_exist(path):
        if not REBUILD:
            log("keep " + path)
            return False
        eal.delete_asset(path)
    return True


# ----------------------------------------------------------------------------- fade material
def connect(src, src_out, dst, dst_in_index=0, dst_in_name=None):
    names = mel.get_material_expression_input_names(dst)
    name = dst_in_name if dst_in_name is not None else (names[dst_in_index] if names else "")
    ok = mel.connect_material_expressions(src, src_out, dst, name)
    if not ok:
        raise RuntimeError("connect failed: %s -> %s.%s (inputs %s)" % (src.get_name(), dst.get_name(), name, list(names)))


def make_fade_material():
    if not fresh(FADE_MAT):
        return eal.load_asset(FADE_MAT)
    mat = eal.duplicate_asset(SRC_MASTER, FADE_MAT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)

    base_node = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
    base_out = mel.get_material_property_input_node_output_name(mat, unreal.MaterialProperty.MP_BASE_COLOR)
    emis_node = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    emis_out = mel.get_material_property_input_node_output_name(mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    x0, y0 = -700, 900
    white_p = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x0, y0)
    white_p.set_editor_property("parameter_name", "FadeToWhite")
    white_p.set_editor_property("default_value", 0.0)
    white_p.set_editor_property("group", "PosterRain")
    op_p = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x0, y0 + 150)
    op_p.set_editor_property("parameter_name", "FadeOpacity")
    op_p.set_editor_property("default_value", 1.0)
    op_p.set_editor_property("group", "PosterRain")

    white = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, x0, y0 - 150)
    white.set_editor_property("constant", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    glow = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, x0, y0 - 300)
    glow.set_editor_property("constant", unreal.LinearColor(0.35, 0.35, 0.35, 1.0))

    # BaseColor -> white
    lerp_b = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, x0 + 400, y0 - 150)
    connect(base_node, base_out, lerp_b, dst_in_name="A")
    connect(white, "", lerp_b, dst_in_name="B")
    connect(white_p, "", lerp_b, dst_in_name="Alpha")
    mel.connect_material_property(lerp_b, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Emissive -> soft white glow, so it reads as "blurring into the white background"
    lerp_e = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, x0 + 400, y0 - 300)
    if emis_node:
        connect(emis_node, emis_out, lerp_e, dst_in_name="A")
    connect(glow, "", lerp_e, dst_in_name="B")
    connect(white_p, "", lerp_e, dst_in_name="Alpha")
    mel.connect_material_property(lerp_e, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # Opacity: edges (fresnel) disappear first -> soft, thinning outline. Dithered so it stays an opaque-style material.
    fres = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, x0, y0 + 300)
    fres.set_editor_property("exponent", 2.0)
    fres.set_editor_property("base_reflect_fraction", 0.0)
    one_minus = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, x0 + 200, y0 + 150)
    connect(op_p, "", one_minus)
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, x0 + 400, y0 + 250)
    connect(fres, "", mul, dst_in_name="A")
    connect(one_minus, "", mul, dst_in_name="B")
    sub = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, x0 + 600, y0 + 200)
    connect(op_p, "", sub, dst_in_name="A")
    connect(mul, "", sub, dst_in_name="B")
    sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, x0 + 800, y0 + 200)
    connect(sub, "", sat)
    dither = mel.create_material_expression(mat, unreal.MaterialExpressionMaterialFunctionCall, x0 + 1000, y0 + 200)
    dither.set_editor_property("material_function", unreal.load_asset(DITHER_FUNC))
    connect(sat, "", dither)
    mel.connect_material_property(dither, "", unreal.MaterialProperty.MP_OPACITY_MASK)

    mel.recompile_material(mat)
    eal.save_asset(FADE_MAT, only_if_is_dirty=False)
    log("created " + FADE_MAT)
    return mat


# ----------------------------------------------------------------------------- blueprints
def make_blueprint(name, parent):
    path = FOLDER + "/" + name
    if not fresh(path):
        return eal.load_asset(path)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent)
    bp = tools.create_asset(name, FOLDER, unreal.Blueprint, factory)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    eal.save_asset(path, only_if_is_dirty=False)
    log("created " + path)
    return bp


# ----------------------------------------------------------------------------- sequence
def make_sequence():
    if not fresh(RAIN_SEQ):
        return eal.load_asset(RAIN_SEQ)
    seq = eal.duplicate_asset(SRC_SEQ, RAIN_SEQ)
    end = FPS * SECONDS
    seq.set_display_rate(unreal.FrameRate(FPS, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(end)
    seq.set_work_range_start(0.0)
    seq.set_work_range_end(float(SECONDS))
    seq.set_view_range_start(0.0)
    seq.set_view_range_end(float(SECONDS))
    for track in seq.get_tracks():
        for section in track.get_sections():
            section.set_range(0, end)
    eal.save_asset(RAIN_SEQ, only_if_is_dirty=False)
    log("created %s (%d frames)" % (RAIN_SEQ, end))
    return seq


# ----------------------------------------------------------------------------- MRQ presets
def make_mrq(path, res, out_dir, video):
    if not fresh(path):
        return eal.load_asset(path)
    cfg = eal.duplicate_asset(SRC_MRQ, path)
    for cls in (unreal.MoviePipelineImageSequenceOutput_PNG, unreal.MoviePipelineImageSequenceOutput_EXR,
                unreal.MoviePipelineImageSequenceOutput_JPG, unreal.MoviePipelineHighResSetting):
        for s in list(cfg.find_settings_by_class(cls)):
            cfg.remove_setting(s)

    if video:
        mp4 = cfg.find_or_add_setting_by_class(unreal.MoviePipelineMP4EncoderOutput)
        log("mp4 props: " + ", ".join(p for p in dir(mp4) if not p.startswith("_") and not callable(getattr(mp4, p, None))))
        for prop, value in (("encoding_rate_control", None), ("average_bitrate_in_mbps", 40.0), ("include_audio", False)):
            try:
                if value is not None:
                    mp4.set_editor_property(prop, value)
            except Exception as ex:  # property names differ between engine versions
                log("mp4 setting %s skipped: %s" % (prop, ex))
    else:
        cfg.find_or_add_setting_by_class(unreal.MoviePipelineImageSequenceOutput_JPG)

    out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    out.set_editor_property("output_resolution", unreal.IntPoint(res[0], res[1]))
    dpath = unreal.DirectoryPath()
    dpath.set_editor_property("path", out_dir)
    out.set_editor_property("output_directory", dpath)
    out.set_editor_property("file_name_format", "{sequence_name}" if video else "{sequence_name}.{frame_number}")
    out.set_editor_property("override_existing_output", True)
    # The poster presets render a single still frame; the video must use the whole sequence.
    out.set_editor_property("use_custom_playback_range", False)

    aa = cfg.find_or_add_setting_by_class(unreal.MoviePipelineAntiAliasingSetting)
    log("AA before: spatial=%s temporal=%s warmup=%s render_warmup=%s" % (
        aa.get_editor_property("spatial_sample_count"), aa.get_editor_property("temporal_sample_count"),
        aa.get_editor_property("engine_warm_up_count"), aa.get_editor_property("render_warm_up_count")))
    aa.set_editor_property("spatial_sample_count", 1)
    aa.set_editor_property("temporal_sample_count", 1)
    aa.set_editor_property("engine_warm_up_count", WARMUP_FRAMES)
    aa.set_editor_property("use_camera_cut_for_warm_up", False)

    eal.save_asset(path, only_if_is_dirty=False)
    log("created %s %dx%d -> %s" % (path, res[0], res[1], out_dir))
    return cfg


# ----------------------------------------------------------------------------- level
def find_actor(actors, label):
    for a in actors:
        if a.get_actor_label() == label:
            return a
    return None


def horizontal_fov(cam_actor):
    cc = cam_actor.get_cine_camera_component()
    fb = cc.filmback
    focal = cc.current_focal_length
    h = 2.0 * math.degrees(math.atan(fb.sensor_width * 0.5 / focal))
    return h, fb.sensor_width / fb.sensor_height


def camera_basis(rot):
    p, y = math.radians(rot.pitch), math.radians(rot.yaw)
    f = (math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p))
    r = (-math.sin(y), math.cos(y), 0.0)
    u = (-math.sin(p) * math.cos(y), -math.sin(p) * math.sin(y), math.cos(p))
    return f, r, u


def visible(cam_loc, cam_rot, tan_h, tan_v, p, margin=0.10):
    f, r, u = camera_basis(cam_rot)
    d = (p.x - cam_loc.x, p.y - cam_loc.y, p.z - cam_loc.z)
    lx = d[0] * f[0] + d[1] * f[1] + d[2] * f[2]
    ly = d[0] * r[0] + d[1] * r[1] + d[2] * r[2]
    lz = d[0] * u[0] + d[1] * u[1] + d[2] * u[2]
    if lx < 10:
        return False
    nx = ly / (lx * tan_h)
    ny = lz / (lx * tan_v)
    lim = 1.0 - 2.0 * margin
    return abs(nx) <= lim and abs(ny) <= lim


def setup_level(manager_bp):
    if eal.does_asset_exist(RAIN_MAP) and not REBUILD:
        log("keep " + RAIN_MAP + " (set POSTER_RAIN_REBUILD=1 to recreate)")
        return
    if eal.does_asset_exist(RAIN_MAP):
        eal.delete_asset(RAIN_MAP)
    if not eal.duplicate_asset(SRC_MAP, RAIN_MAP):
        raise RuntimeError("could not duplicate " + SRC_MAP)
    world = unreal.EditorLoadingAndSavingUtils.load_map(RAIN_MAP)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = eas.get_all_level_actors()

    globe = find_actor(actors, GLOBE_LABEL)
    cam = find_actor(actors, CAMERA_LABEL)
    floor = find_actor(actors, FLOOR_LABEL)
    if not (globe and cam and floor):
        raise RuntimeError("missing actor: globe=%s camera=%s floor=%s" % (globe, cam, floor))

    # Globe must be movable to spin (only in this copy of the map).
    globe_root = globe.get_component_by_class(unreal.StaticMeshComponent)
    globe_root.set_mobility(unreal.ComponentMobility.MOVABLE)

    floor_loc = floor.get_actor_location()
    floor_yaw = floor.get_actor_rotation().yaw
    floor_scale = floor.get_actor_scale3d()
    half = 50.0 * floor_scale.x            # engine Plane is 100x100 cm
    ground_z = floor_loc.z
    walk_half = half - WALK_MARGIN

    # Floor points the camera can see -> spawn box over them, just above the top of the frame.
    cam_loc = cam.get_actor_location()
    cam_rot = cam.get_actor_rotation()
    hfov, aspect = horizontal_fov(cam)
    tan_h = math.tan(math.radians(hfov * 0.5))
    tan_v = tan_h / aspect
    yaw_r = math.radians(cam_rot.yaw)
    fwd = (math.cos(yaw_r), math.sin(yaw_r))
    right = (-math.sin(yaw_r), math.cos(yaw_r))
    fy = math.radians(floor_yaw)
    pts = []
    n = 40
    for i in range(n + 1):
        for j in range(n + 1):
            lx = -walk_half + 2 * walk_half * i / n
            ly = -walk_half + 2 * walk_half * j / n
            wx = floor_loc.x + lx * math.cos(fy) - ly * math.sin(fy)
            wy = floor_loc.y + lx * math.sin(fy) + ly * math.cos(fy)
            p = unreal.Vector(wx, wy, ground_z + 30.0)
            if visible(cam_loc, cam_rot, tan_h, tan_v, p):
                pts.append(p)
    if not pts:
        raise RuntimeError("no visible floor points")
    us = [(p.x - cam_loc.x) * fwd[0] + (p.y - cam_loc.y) * fwd[1] for p in pts]
    vs = [(p.x - cam_loc.x) * right[0] + (p.y - cam_loc.y) * right[1] for p in pts]
    u0, u1, v0, v1 = min(us), max(us), min(vs), max(vs)
    uc, vc = (u0 + u1) * 0.5, (v0 + v1) * 0.5
    cx = cam_loc.x + fwd[0] * uc + right[0] * vc
    cy = cam_loc.y + fwd[1] * uc + right[1] * vc
    # Height of the top edge of the frame above each visible floor point; spawn a bit higher than the highest.
    top_pitch = math.radians(cam_rot.pitch) + math.atan(tan_v)
    tops = []
    for p, u in zip(pts, us):
        dist = math.hypot(p.x - cam_loc.x, p.y - cam_loc.y)
        tops.append(cam_loc.z + dist * math.tan(top_pitch))
    spawn_z = max(tops) + 60.0
    log("camera hfov=%.1f aspect=%.3f visible_pts=%d spawn_z=%.0f box u=[%.0f,%.0f] v=[%.0f,%.0f]" % (
        hfov, aspect, len(pts), spawn_z, u0, u1, v0, v1))

    mgr_loc = unreal.Vector(floor_loc.x, floor_loc.y, ground_z)
    mgr = eas.spawn_actor_from_class(manager_bp.generated_class(), mgr_loc, unreal.Rotator(0, 0, 0))
    mgr.set_actor_label("PosterRainManager")
    mgr.set_editor_property("globe", globe)
    mgr.set_editor_property("fixed_camera", cam)
    mgr.set_editor_property("ground_z", ground_z)
    mgr.set_editor_property("use_fixed_seed", True)
    mgr.set_editor_property("random_seed", 42)
    mgr.set_editor_property("start_delay", WARMUP_FRAMES / float(FPS))

    walk = mgr.get_editor_property("walk_area")
    walk.set_relative_location(unreal.Vector(0, 0, 0), False, False)
    walk.set_relative_rotation(unreal.Rotator(0, 0, floor_yaw), False, False)
    walk.set_box_extent(unreal.Vector(walk_half, walk_half, 5.0), False)

    spawn = mgr.get_editor_property("spawn_area")
    spawn.set_relative_location(unreal.Vector(cx - mgr_loc.x, cy - mgr_loc.y, spawn_z - mgr_loc.z), False, False)
    spawn.set_relative_rotation(unreal.Rotator(0, 0, cam_rot.yaw), False, False)
    spawn.set_box_extent(unreal.Vector((u1 - u0) * 0.5 + 40.0, (v1 - v0) * 0.5 + 40.0, 30.0), False)

    mgr.call_method("CollectModelsFromFolder")
    models = mgr.get_editor_property("models")
    log("manager placed, models=%d ground_z=%.1f walk_half=%.1f" % (len(models), ground_z, walk_half))

    if not unreal.EditorLoadingAndSavingUtils.save_map(world, RAIN_MAP):
        raise RuntimeError("save_map failed")
    log("saved " + RAIN_MAP)


def fix_presets():
    for path in (VIDEO_MRQ, PREVIEW_MRQ):
        if eal.does_asset_exist(path):
            cfg = eal.load_asset(path)
            out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
            out.set_editor_property("use_custom_playback_range", False)
            eal.save_asset(path, only_if_is_dirty=False)
            log("fixed range " + path)


def main():
    if not eal.does_directory_exist(FOLDER):
        eal.make_directory(FOLDER)

    fade = make_fade_material()
    item_bp = make_blueprint("BP_FallingObject", unreal.PosterRainItem)
    mgr_bp = make_blueprint("BP_PosterManager", unreal.PosterRainManager)

    cdo = unreal.get_default_object(mgr_bp.generated_class())
    cdo.set_editor_property("item_class", item_bp.generated_class())
    cdo.set_editor_property("fade_material", fade)
    cdo.set_editor_property("fade_source_master", eal.load_asset(SRC_MASTER))
    unreal.BlueprintEditorLibrary.compile_blueprint(mgr_bp)
    eal.save_asset(FOLDER + "/BP_PosterManager", only_if_is_dirty=False)

    make_sequence()
    make_mrq(VIDEO_MRQ, VIDEO_RES, VIDEO_DIR, True)
    make_mrq(PREVIEW_MRQ, PREVIEW_RES, PREVIEW_DIR, False)
    fix_presets()
    setup_level(mgr_bp)
    log("DONE")


main()
