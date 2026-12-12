# SPROUT v5: the ending (6, the main visual) moves like the Poster Rain preview (2026-12-07).
#
# The user's request (2026-12-11): 「最後の動き方このフォルダの動画つくったときと同じにして」 (Desktop/Poster/Video/Preview),
# chosen option: the poster layout first, then the floating objects drop to the floor, bounce, wobble and walk off, and
# new ones rain down, exactly as the Poster Rain preview starts.
#
# So the ending is the real Poster Rain scene: /Game/NewMap_Rain and LS_PosterRain are duplicated (never changed) into
#   /Game/Sprout/V5/L_Sprout_v5_End + LS_Sprout_v5_End
# and rendered through a separate camera at the SPROUT v5 poster pose (9:16). Poster Rain's own camera (CineCameraActor)
# keeps its keys, because the manager reads it at BeginPlay for its screen-space logic; the render camera copies its
# look (post process, colour unify, back blur, exposure) every frame through an overlay-only SproutRoll director, which
# also draws the white fade-out and the title, timed as in L_Sprout_v5.
# Run after setup_sprout_v5.py (it reads L_Sprout_v5's director).
import os
import unreal

FOLDER = "/Game/Sprout/V5"
V5_LEVEL = FOLDER + "/L_Sprout_v5"
SRC_MAP = "/Game/NewMap_Rain"
SRC_SEQ = "/Game/PosterRain/LS_PosterRain"
SRC_MRQ = "/Game/PosterRain/MRQ_PosterRain_Preview"
LEVEL = FOLDER + "/L_Sprout_v5_End"
SEQ = FOLDER + "/LS_Sprout_v5_End"
FPS = 30
SECONDS = 30.0
OUT_DIR = os.path.expanduser("~/Desktop/Poster/Video/SPROUT/v5").replace("\\", "/")
SENSOR_W = 24.0
SENSOR_H = SENSOR_W * 16.0 / 9.0
# The poster layout stays still this long after the cut (the white fades away first), then the floaters drop.
# Negative: they start moving while the white is still clearing, so the layout is never seen standing still (user, 2026-12-11)
HOLD_AFTER_WHITE = -1.1
# The whole poster shot sits this share of the frame higher (user, 2026-12-11: room for Instagram's UI at the bottom)
FRAME_SHIFT = 0.13
AIR_DRAG = 2.5          # the ending's drop: air drag (1/s) so it drifts down instead of a physics-sim fall (user, 2026-12-12)
END_WHITE_GAIN = 1.0      # (was 5 / 3 while the render camera clamped f/0.7: now its lens is copied too)
END_TITLE_GAIN = 1.0
# MRQ engine warm-up: game time runs for these frames before frame 0 (Poster Rain's StartDelay 32/30 covers them)
WARMUP_FRAMES = 32
# As the rest of v5 (user, 2026-12-11 after draft 5): brighter, whiter, haze growing with distance.
FOG_STRENGTH = 0.8
FOG_START = 900.0
SATURATION = 1.05
UNIFY = 0.4

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(msg):
    unreal.log("##SPROUT " + str(msg))


def key(channel, frame, value, interp):
    channel.add_key(unreal.FrameNumber(int(frame)), float(value), 0.0, unreal.MovieSceneTimeUnit.DISPLAY_RATE, interp)


def read_v5():
    unreal.EditorLoadingAndSavingUtils.load_map(V5_LEVEL)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    d = next(a for a in eas.get_all_level_actors() if isinstance(a, unreal.SproutRollDirector))
    cam = next(a for a in eas.get_all_level_actors() if a.get_actor_label() == "SproutCam_v5")
    cut = d.get_editor_property("poster_cut_time")
    loc, rot = d.get_camera_pose_at(cut)
    focal, off = d.get_lens_at(cut + 0.01)
    v = {"cut": cut, "loc": loc, "rot": rot, "focal": focal, "off": off}
    for p in ("white_fade_start", "white_fade_end", "white_out_start", "white_out_seconds", "white_brightness", "logo_start_time",
              "title_texture", "title_brightness", "title_width", "title_y", "overlay_material", "text_material", "logo_texture",
              "poster_focal", "poster_sensor_offset", "poster_cam_location", "poster_cam_rotation", "total_duration", "void_material",
              "logo_fade_in", "logo_fade_out", "title_fade_in"):
        v[p] = d.get_editor_property(p)
    v["near"] = cam.get_cine_camera_component().get_editor_property("custom_near_clipping_plane")
    for p in ("grade_density", "black_lift", "black_tint", "color_unify_count"):     # the v5 grade, given to the manager
        v[p] = d.get_editor_property(p)
    log("v5 poster pose %s %s focal %.2f offset %.2f cut %.2f" % (loc, rot, focal, off, cut))
    return v


def build_level(v):
    if eal.does_asset_exist(LEVEL):
        eal.delete_asset(LEVEL)
    if not eal.duplicate_asset(SRC_MAP, LEVEL):
        raise RuntimeError("could not duplicate " + SRC_MAP)
    world = unreal.EditorLoadingAndSavingUtils.load_map(LEVEL)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = eas.get_all_level_actors()
    mgr = next((a for a in actors if isinstance(a, unreal.PosterRainManager)), None)
    if not mgr:
        raise RuntimeError("no Poster Rain manager in " + SRC_MAP)
    # the poster's extra light for the Earth alone (lighting channel 1 only): off (user, 2026-12-12, draft 10)
    for a in actors:
        for c in a.get_components_by_class(unreal.LightComponent):
            ch = c.get_editor_property("lighting_channels")
            if ch.get_editor_property("channel1") and not ch.get_editor_property("channel0"):
                c.set_editor_property("intensity", 0.0)
                c.set_visibility(False)
                log("earth-only light %s off" % a.get_actor_label())
    fixed = mgr.get_editor_property("fixed_camera")
    log("manager %s, its camera %s" % (mgr.get_actor_label(), fixed.get_actor_label() if fixed else None))

    # Timing: the white over the cut, then a short hold on the poster layout, then the drop (and the rain after it,
    # shifted by the same amount so the preview's order of events is kept).
    white_gone = v["white_out_start"] + v["white_out_seconds"] - v["cut"]
    old_start = mgr.get_editor_property("start_delay")
    delay = WARMUP_FRAMES / float(FPS) + max(0.0, white_gone + HOLD_AFTER_WHITE)      # from BeginPlay
    mgr.set_editor_property("floating_drop_delay", delay)
    mgr.set_editor_property("air_drag", AIR_DRAG)
    mgr.set_editor_property("start_delay", old_start + delay)    # the preview's gap (old_start) between the drop and the rain
    # look
    for prop, value in (("fog_strength", FOG_STRENGTH), ("fog_start_distance", FOG_START), ("grade_saturation", SATURATION),
                        ("color_unify_strength", UNIFY), ("grade_density", v["grade_density"]), ("black_lift", v["black_lift"]),
                        ("black_tint", v["black_tint"]), ("color_unify_count", v["color_unify_count"])):
        log("manager %s %s -> %s" % (prop, mgr.get_editor_property(prop), value))
        mgr.set_editor_property(prop, value)
    log("drop delay %.2f s, rain start %.2f -> %.2f s, fixed seed %s %s" % (delay, old_start, mgr.get_editor_property("start_delay"),
        mgr.get_editor_property("use_fixed_seed"), mgr.get_editor_property("random_seed")))

    # the render camera at the v5 poster pose
    cam = eas.spawn_actor_from_class(unreal.CineCameraActor, v["loc"], v["rot"])
    cam.set_actor_label("SproutEndCam")
    cc = cam.get_cine_camera_component()
    fb = unreal.CameraFilmbackSettings()
    fb.set_editor_property("sensor_width", SENSOR_W)
    fb.set_editor_property("sensor_height", SENSOR_H)
    fb.set_editor_property("sensor_vertical_offset", v["off"] - FRAME_SHIFT * SENSOR_H)
    cc.set_editor_property("filmback", fb)
    cc.set_editor_property("current_focal_length", v["focal"])
    cc.set_editor_property("override_custom_near_clipping_plane", True)
    cc.set_editor_property("custom_near_clipping_plane", v["near"])
    if fixed:
        fcc = fixed.get_cine_camera_component()
        for prop in ("post_process_settings", "post_process_blend_weight", "lens_settings", "current_aperture", "focus_settings"):
            cc.set_editor_property(prop, fcc.get_editor_property(prop))

    # overlay-only director: the white fade-out and the title; nothing else of its own
    d = eas.spawn_actor_from_class(unreal.SproutRollDirector, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    d.set_actor_label("SPROUT_v5_End_Overlay")
    for p in ("white_fade_start", "white_fade_end", "white_out_start", "white_out_seconds", "white_brightness", "logo_start_time",
              "title_texture", "title_brightness", "title_width", "title_y", "overlay_material", "text_material", "logo_texture",
              "poster_focal", "poster_sensor_offset", "poster_cam_location", "poster_cam_rotation", "total_duration", "void_material",
              "logo_fade_in", "logo_fade_out", "title_fade_in"):
        d.set_editor_property(p, v[p])
    d.set_editor_property("poster_cut_time", v["cut"])
    d.set_editor_property("poster_sensor_offset", v["poster_sensor_offset"] - FRAME_SHIFT * SENSOR_H)   # the overlay follows the frame
    d.set_editor_property("title_y", v["title_y"] - FRAME_SHIFT)
    # Poster Rain's camera exposes about 1.4 stops darker than v5's poster shot: brighten the white and the title so
    # they come out as in v5 (white 251, title grey 159 in the draft frames).
    d.set_editor_property("white_brightness", v["white_brightness"] * END_WHITE_GAIN)
    d.set_editor_property("title_brightness", v["title_brightness"] * END_TITLE_GAIN)
    d.set_editor_property("cross_time", 1000.0)
    d.set_editor_property("near_count", 0)
    d.set_editor_property("rain_count", 0)
    d.set_editor_property("overlay_camera", cam)
    d.set_editor_property("post_process_source", fixed)
    d.set_editor_property("bounces", [])
    log("overlay director, camera %s" % cam.get_actor_label())
    return world, cam, d, mgr


def build_sequence(v, cam, d):
    n = int(round((SECONDS - v["cut"]) * FPS))
    if eal.does_asset_exist(SEQ):
        eal.delete_asset(SEQ)
    seq = eal.duplicate_asset(SRC_SEQ, SEQ)
    seq.set_display_rate(unreal.FrameRate(FPS, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(n)
    seq.set_work_range_start(0.0)
    seq.set_work_range_end(n / float(FPS))
    seq.set_view_range_start(0.0)
    seq.set_view_range_end(n / float(FPS))
    for b in seq.get_bindings():
        for t in b.get_tracks():
            for s in t.get_sections():
                s.set_range(0, n)
    for t in list(seq.get_tracks()):
        if isinstance(t, unreal.MovieSceneCameraCutTrack):
            seq.remove_track(t)
    linear = unreal.MovieSceneKeyInterpolation.LINEAR
    db = seq.add_possessable(d)
    tt = db.add_track(unreal.MovieSceneFloatTrack)
    tt.set_property_name_and_path("TimelineSeconds", "TimelineSeconds")
    ts = tt.add_section()
    ts.set_range(0, n)
    ch = ts.get_all_channels()[0]
    key(ch, 0, v["cut"], linear)
    key(ch, n, v["cut"] + n / float(FPS), linear)
    cb = seq.add_possessable(cam)
    cut = seq.add_track(unreal.MovieSceneCameraCutTrack)
    cs = cut.add_section()
    cs.set_range(0, n)
    cs.set_camera_binding_id(seq.get_binding_id(cb))
    eal.save_asset(SEQ, only_if_is_dirty=False)
    log("created %s (%d frames = %.2f s, v5 frames %d..%d)" % (SEQ, n, n / float(FPS), int(round(v["cut"] * FPS)), int(round(v["cut"] * FPS)) + n - 1))
    return seq, n


def make_mrq(path, res, out_dir, jpg):
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    cfg = eal.duplicate_asset(SRC_MRQ, path)       # Poster Rain's own preview preset: same warm-up, frame step 1
    for cls in (unreal.MoviePipelineImageSequenceOutput_PNG, unreal.MoviePipelineImageSequenceOutput_EXR,
                unreal.MoviePipelineImageSequenceOutput_JPG, unreal.MoviePipelineHighResSetting,
                unreal.MoviePipelineMP4EncoderOutput):
        for s in list(cfg.find_settings_by_class(cls)):
            cfg.remove_setting(s)
    cfg.find_or_add_setting_by_class(unreal.MoviePipelineImageSequenceOutput_JPG if jpg else unreal.MoviePipelineImageSequenceOutput_PNG)
    out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    out.set_editor_property("output_resolution", unreal.IntPoint(res[0], res[1]))
    dpath = unreal.DirectoryPath()
    dpath.set_editor_property("path", out_dir)
    out.set_editor_property("output_directory", dpath)
    out.set_editor_property("file_name_format", "SPROUT_v5_End.{frame_number}")
    out.set_editor_property("override_existing_output", True)
    out.set_editor_property("use_custom_playback_range", False)
    aa = cfg.find_or_add_setting_by_class(unreal.MoviePipelineAntiAliasingSetting)
    log("%s warm-up %s, spatial %s" % (path, aa.get_editor_property("engine_warm_up_count"), aa.get_editor_property("spatial_sample_count")))
    if not jpg:
        aa.set_editor_property("spatial_sample_count", 4)
    eal.save_asset(path, only_if_is_dirty=False)
    log("created %s %dx%d -> %s" % (path, res[0], res[1], out_dir))


def main():
    v = read_v5()
    world, cam, d, mgr = build_level(v)
    seq, n = build_sequence(v, cam, d)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.LevelSequenceActor):
            log("sequence actor %s: %s -> %s" % (a.get_actor_label(), a.get_sequence().get_name() if a.get_sequence() else None, SEQ))
            a.set_sequence(seq)
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("save_map failed")
    make_mrq(FOLDER + "/MRQ_Sprout_v5_End_Frames", (1080, 1920), OUT_DIR + "/Frames_End", False)
    make_mrq(FOLDER + "/MRQ_Sprout_v5_End_Draft", (540, 960), OUT_DIR + "/Draft_End", True)
    log("DONE")


main()
