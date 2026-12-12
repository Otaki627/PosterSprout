"""SPROUT 30 s film: builds the level, the camera, the Level Sequence and the render presets (UE 5.6).

Run headless with the editor closed (from PowerShell):
  & "C:\\Program Files\\Epic Games\\UE_5.6\\Engine\\Binaries\\Win64\\UnrealEditor-Cmd.exe" `
      "<project>\\PosterSprout.uproject" -run=pythonscript -script="<project>\\Tools\\Sprout\\setup_sprout.py" -unattended -nullrhi

Never edits /Game/NewMap, LS_Poster or the existing presets. Everything new lives in /Game/Sprout:
  L_Sprout_Animation       copy of NewMap; the poster objects are recorded into the SPROUT Director and removed
                           from this copy (the Director draws them, sprouting at the right moment)
  LS_Sprout_30s            30 fps, 900 frames: camera, camera cut, TimelineSeconds 0 -> 30, event markers
  MRQ_Sprout_Video         MP4 1080x1920
  MRQ_Sprout_Preview       JPG 540x960, 6 frames per second (quick check)

Environment switches:
  SPROUT_REBUILD=1     recreate the level and the sequence (the presets are always refreshed)
  SPROUT_CAMERA_ONLY=1 keep the level, only rebuild the sequence (after changing timing in the Director)
"""
import math
import os
import unreal

REBUILD = os.environ.get("SPROUT_REBUILD", "") == "1"
CAMERA_ONLY = os.environ.get("SPROUT_CAMERA_ONLY", "") == "1"

SRC_MAP = "/Game/NewMap"
FOLDER = "/Game/Sprout"
LEVEL = FOLDER + "/L_Sprout_Animation"
SEQ_NAME = "LS_Sprout_30s"
SEQ = FOLDER + "/" + SEQ_NAME
SRC_MRQ = "/Game/MRQ_Poster_A2_300ppi"
VIDEO_MRQ = FOLDER + "/MRQ_Sprout_Video"
PREVIEW_MRQ = FOLDER + "/MRQ_Sprout_Preview"
MAT = FOLDER + "/Materials"
MESH_DIR = "/Game/Artwork/ClayAssets/Meshes/"

FPS = 30
SECONDS = 30
FRAMES = FPS * SECONDS
VIDEO_RES = (1080, 1920)
PREVIEW_RES = (540, 960)
PREVIEW_FPS = 6
OUT_DIR = os.path.expanduser("~/Desktop/Poster/Video/SPROUT").replace("\\", "/")
PREVIEW_DIR = OUT_DIR + "/Preview"

# The poster camera (LS_Poster overrides the level camera with these values).
POSTER_CAM_LOC = (-782.31801, 54.60762, 707.6857)
POSTER_CAM_ROT = (-11.6, -4.2)     # pitch, yaw
POSTER_FOCAL = 35.85221
ASPECT_W, ASPECT_H = 9.0, 16.0

GROUND_Z = 290.0
EARTH_LABEL = "SM_EarthRound_Mic"
FLOOR_LABEL = "Plane8"
REMOVE_LABELS = {"Plane6", "LS_Poster"}
KEEP_LABELS = {"Plane2"}

SPROUT_MESHES = [
    "SM_GrassClump4_Mic", "SM_GrassStrip_Mic_len3", "SM_GrassStrip_Mic_len5", "SM_StemLeafy_Mic", "SM_Ngt_GreenSprouts",
    "SM_Ngt_RedWeed", "SM_Ngt_GreenPod", "SM_GrassClump4_Mic", "SM_StemLeafy_Mic", "SM_Ngt_GreenSprouts",
    "SM_Mic_AmoebaPink", "SM_Mic_BluePompom", "SM_Mic_BlueTentacleTuft", "SM_Mic_Coccolith", "SM_Mic_CopepodOrange",
    "SM_Mic_FishEgg", "SM_Mic_FuzzyCaterpillar", "SM_Mic_Foraminifera", "SM_Mic_NudibranchPink", "SM_Mic_OrangeBrain",
    "SM_Mic_PinkBlobCell", "SM_Mic_RingedOrbPink", "SM_Mic_Rotifer", "SM_Mic_Stentor", "SM_Mic_Tardigrade",
    "SM_Mic_WhiteAnemone", "SM_Mic_Vorticella", "SM_Mic_SeedBits", "SM_Mic_PetalBits", "SM_Mic_Volvox",
    "SM_Dia_DiamondRhomb", "SM_Dia_Triangle", "SM_Dia_DottedSquare", "SM_Dia_EyeDisc", "SM_Dia_TriceratiumStar",
    "SM_Dia_LicmophoraFan", "SM_Dia_GomphonemaClub", "SM_Dia_Asterolampra",
]
FALLING_MESHES = [
    "SM_Dia_ArrowCurved", "SM_Dia_PentagonStar", "SM_Dia_ShardPair", "SM_Dia_SpindleIrid", "SM_Dia_NaviculaBoat",
    "SM_Dia_SurirellaOval", "SM_Dia_CampylodiscusSaddle", "SM_Dia_CoscinodiscusIrid", "SM_Dia_AmphoraLens",
    "SM_Mic_SunOrb", "SM_Mic_YellowPurpleOrb", "SM_Mic_HaloOrbCell", "SM_Mic_RadiolarianStar", "SM_Mic_SnowflakeRadiolarian",
    "SM_Mic_SpiralGalaxyCell", "SM_Mic_Ceratium", "SM_Mic_Pyrocystis", "SM_Mic_DotRingSpiral", "SM_Ngt_YellowEyeSun",
    "SM_Ngt_RedRingDisc", "SM_Ngt_FallingDrops",
]
TRANSFORM_MESHES = [
    "SM_Ngt_YellowBunny", "SM_Ngt_RedImp", "SM_Ngt_TinyAstronaut", "SM_Ngt_GemCrystals", "SM_Ngt_GreenEyeTadpole",
    "SM_Ngt_YellowFlyingFish", "SM_Ngt_TealArchTube", "SM_Ngt_ConeBeamLamp", "SM_Mic_WhiteAnemone", "SM_Mic_OrangeBrain",
    "SM_Mic_BluePompom", "SM_Mic_SeaAngel", "SM_Mic_Tardigrade", "SM_Mic_HydromedusaKnobs", "SM_Mic_VeligerSnail",
]
FIRST_SPROUT = "SM_Ngt_GreenSprouts"
PROTO_EARTH = ["SM_Mic_HaloOrbCell", "SM_Mic_Volvox", "SM_Ngt_PlanetBlueSmall"]

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(msg):
    unreal.log("##SPROUT " + msg)


def load_meshes(names):
    out = []
    for n in names:
        m = eal.load_asset(MESH_DIR + n + "." + n)
        if m:
            out.append(m)
        else:
            log("missing mesh " + n)
    return out


# ----------------------------------------------------------------------------- vector helpers
def basis(pitch, yaw):
    p, y = math.radians(pitch), math.radians(yaw)
    fwd = (math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p))
    up = (-math.sin(p) * math.cos(y), -math.sin(p) * math.sin(y), math.cos(p))
    return fwd, up


def add(a, b, s=1.0):
    return (a[0] + b[0] * s, a[1] + b[1] * s, a[2] + b[2] * s)


def lerp3(a, b, u):
    return (a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, a[2] + (b[2] - a[2]) * u)


# ----------------------------------------------------------------------------- level
def actor_mesh_component(actor):
    comps = actor.get_components_by_class(unreal.StaticMeshComponent)
    return comps[0] if comps else None


def record_item(actor, comp, floating):
    item = unreal.SproutPosterItem()
    item.set_editor_property("mesh", comp.static_mesh)
    item.set_editor_property("materials", [comp.get_material(i) for i in range(comp.get_num_materials())])
    item.set_editor_property("transform", comp.get_world_transform())
    item.set_editor_property("floating", floating)
    item.set_editor_property("label", actor.get_actor_label())
    return item


def build_level():
    if eal.does_asset_exist(LEVEL):
        eal.delete_asset(LEVEL)
    if not eal.duplicate_asset(SRC_MAP, LEVEL):
        raise RuntimeError("could not duplicate " + SRC_MAP)
    world = unreal.EditorLoadingAndSavingUtils.load_map(LEVEL)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = eas.get_all_level_actors()

    poster_cam = None
    items, earth_item, floor_item = [], None, None
    remove = []
    void_mat = None
    for a in actors:
        label = a.get_actor_label()
        if isinstance(a, unreal.CineCameraActor):
            poster_cam = a
            continue
        if label in REMOVE_LABELS:
            remove.append(a)
            continue
        if not isinstance(a, unreal.StaticMeshActor) or label in KEEP_LABELS:
            if label == "Plane2":
                comp = actor_mesh_component(a)
                void_mat = comp.get_material(0) if comp else None
            continue
        if a.is_hidden_ed() or a.is_temporarily_hidden_in_editor() or a.get_editor_property("hidden"):
            continue
        comp = actor_mesh_component(a)
        if not comp or not comp.static_mesh or not comp.is_visible():
            continue
        origin, extent = a.get_actor_bounds(False)
        if label == EARTH_LABEL:
            earth_item = record_item(a, comp, False)
        elif label == FLOOR_LABEL:
            floor_item = record_item(a, comp, False)
        else:
            floating = (origin.z - extent.z) > GROUND_Z + 25.0
            items.append(record_item(a, comp, floating))
        remove.append(a)
    if not (poster_cam and earth_item and floor_item):
        raise RuntimeError("missing camera/earth/floor")
    log("recorded %d poster objects (%d floating)" % (len(items), sum(1 for i in items if i.get_editor_property("floating"))))

    # Camera for the film: same lens as the poster, 9:16 filmback, the extra height above the poster's frame.
    src_cc = poster_cam.get_cine_camera_component()
    fb = src_cc.get_editor_property("filmback")
    sw, sh = fb.get_editor_property("sensor_width"), fb.get_editor_property("sensor_height")
    new_h = sw * ASPECT_H / ASPECT_W
    offset = 0.5 * (new_h - sh)
    log("poster filmback %.3f x %.3f -> %.3f x %.3f, vertical offset %.3f" % (sw, sh, sw, new_h, offset))

    for a in remove:
        eas.destroy_actor(a)

    cam = eas.spawn_actor_from_class(unreal.CineCameraActor, unreal.Vector(*POSTER_CAM_LOC),
                                     unreal.Rotator(roll=0.0, pitch=POSTER_CAM_ROT[0], yaw=POSTER_CAM_ROT[1]))
    cam.set_actor_label("SproutCamera")
    cc = cam.get_cine_camera_component()
    nfb = unreal.CameraFilmbackSettings()
    nfb.set_editor_property("sensor_width", sw)
    nfb.set_editor_property("sensor_height", new_h)
    nfb.set_editor_property("sensor_vertical_offset", offset)
    cc.set_editor_property("filmback", nfb)
    cc.set_editor_property("current_focal_length", POSTER_FOCAL)
    for prop in ("post_process_settings", "post_process_blend_weight", "focus_settings", "current_aperture", "lens_settings"):
        try:
            cc.set_editor_property(prop, src_cc.get_editor_property(prop))
        except Exception as ex:
            log("camera copy %s skipped: %s" % (prop, ex))
    # Keep near objects from clipping when the camera is close to the giant Earth.
    try:
        cc.set_editor_property("override_custom_near_clipping_plane", True)
        cc.set_editor_property("custom_near_clipping_plane", 2.0)
    except Exception as ex:
        log("near clip skipped: %s" % ex)

    d = eas.spawn_actor_from_class(unreal.SproutDirector, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    d.set_actor_label("SPROUT_Director")
    d.set_editor_property("poster_items", items)
    d.set_editor_property("earth_item", earth_item)
    d.set_editor_property("floor_item", floor_item)
    d.set_editor_property("final_camera", cam)
    d.set_editor_property("ground_z", GROUND_Z)
    d.set_editor_property("floor_reveal_material", eal.load_asset(MAT + "/MI_SproutRainbowFloor"))
    d.set_editor_property("earth_grow_material", eal.load_asset(MAT + "/MI_SproutEarth"))
    d.set_editor_property("text_material", eal.load_asset(MAT + "/M_SproutText"))
    d.set_editor_property("logo_image_material", eal.load_asset(MAT + "/M_SproutLogoImage"))
    d.set_editor_property("void_material", void_mat)
    d.set_editor_property("sprout_meshes", load_meshes(SPROUT_MESHES))
    d.set_editor_property("falling_meshes", load_meshes(FALLING_MESHES))
    d.set_editor_property("transform_meshes", load_meshes(TRANSFORM_MESHES))
    d.set_editor_property("proto_earth_meshes", load_meshes(PROTO_EARTH))
    first = load_meshes([FIRST_SPROUT])
    if first:
        d.set_editor_property("first_sprout_mesh", first[0])

    info_path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + "Sprout/Data/RainbowDist.json"
    try:
        import json
        with open(info_path, "r", encoding="utf-8") as f:
            info = json.load(f)
        d.set_editor_property("rainbow_dist_max_cm", float(info["dist_max_cm"]))
        d.set_editor_property("rainbow_seed", unreal.Vector2D(info["seed_world"][0], info["seed_world"][1]))
        d.set_editor_property("rainbow_data_res", int(info["res"]))
        log("rainbow data: max %.1f cm, seed %s" % (info["dist_max_cm"], info["seed_world"]))
    except Exception as ex:
        log("rainbow json not read: %s" % ex)

    seq_actor = eas.spawn_actor_from_class(unreal.LevelSequenceActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    seq_actor.set_actor_label(SEQ_NAME)

    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("save_map failed")
    log("saved " + LEVEL)
    return world


def find_level_actors():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    cam = director = seq_actor = None
    for a in eas.get_all_level_actors():
        label = a.get_actor_label()
        if label == "SproutCamera":
            cam = a
        elif isinstance(a, unreal.SproutDirector):
            director = a
        elif label == SEQ_NAME and isinstance(a, unreal.LevelSequenceActor):
            seq_actor = a
    return cam, director, seq_actor


# ----------------------------------------------------------------------------- camera path
def camera_keys(director, cam):
    cc = cam.get_cine_camera_component()
    fb = cc.get_editor_property("filmback")
    sw = fb.get_editor_property("sensor_width")
    off = fb.get_editor_property("sensor_vertical_offset")
    focal = POSTER_FOCAL
    tan_h = 0.5 * sw / focal

    seed = director.get_editor_property("rainbow_seed")
    seed3 = (seed.x, seed.y, GROUND_Z + 15.0)
    floor_c = (290.0, -160.0, GROUND_Z + 30.0)

    def earth(t):
        c, r = director.get_earth_sphere_at(t)
        return (c.x, c.y, c.z), r

    def fill_dist(r, fill):
        return r / math.sin(math.atan(fill * tan_h))

    def place(target, dist, pitch, yaw):
        fwd, up = basis(pitch, yaw)
        ray = add(fwd, up, off / focal)             # the frame centre (the filmback is shifted up)
        n = math.sqrt(sum(v * v for v in ray))
        ray = (ray[0] / n, ray[1] / n, ray[2] / n)
        return add(target, ray, -dist), pitch, yaw

    keys = []
    keys.append((0.0,) + place(seed3, 125, -89.9, -24.0))
    keys.append((1.5,) + place(seed3, 150, -89.9, -22.0))
    keys.append((3.0,) + place(seed3, 230, -89.9, -20.0))
    keys.append((5.5,) + place(lerp3(seed3, floor_c, 0.3), 470, -89.9, -16.0))
    keys.append((8.0,) + place(lerp3(seed3, floor_c, 0.6), 800, -88.0, -12.0))
    keys.append((10.5,) + place(floor_c, 1020, -66.0, -8.0))
    keys.append((13.0,) + place(add(floor_c, (0, 0, 40)), 900, -54.0, -4.2))
    keys.append((15.5,) + place(add(floor_c, (10, 20, 50)), 930, -48.0, -4.2))
    c18, _ = earth(18.0)
    keys.append((18.0,) + place(lerp3(add(floor_c, (10, 20, 50)), c18, 0.55), 880, -38.0, -4.2))
    c19, _ = earth(19.0)
    keys.append((19.0,) + place(c19, 950, -26.0, -4.2))
    c20, _ = earth(20.0)
    keys.append((20.0,) + place(c20, 820, -20.0, -4.2))
    c21, r21 = earth(21.0)
    keys.append((21.0,) + place(c21, max(fill_dist(r21, 0.72), 560), -15.0, -4.2))
    c22, r22 = earth(22.0)
    keys.append((22.0,) + place(c22, fill_dist(r22, 0.95), -12.0, -4.2))
    c235, r235 = earth(23.5)
    keys.append((23.5,) + place(c235, fill_dist(r235, 0.98), -11.8, -4.2))
    c25, r25 = earth(25.0)
    keys.append((25.0,) + place(c25, fill_dist(r25, 1.0), -11.6, -4.2))
    keys.append((27.0, POSTER_CAM_LOC, POSTER_CAM_ROT[0], POSTER_CAM_ROT[1]))
    keys.append((30.0, POSTER_CAM_LOC, POSTER_CAM_ROT[0], POSTER_CAM_ROT[1]))
    for t, r in ((22.0, r22), (25.0, r25)):
        log("earth radius at %.1fs = %.1f cm" % (t, r))
    return keys


# ----------------------------------------------------------------------------- sequence
def key(channel, frame, value, interp):
    channel.add_key(unreal.FrameNumber(int(frame)), float(value), 0.0, unreal.MovieSceneTimeUnit.DISPLAY_RATE, interp)


def build_sequence(cam, director, seq_actor):
    if eal.does_asset_exist(SEQ):
        eal.delete_asset(SEQ)
    seq = tools.create_asset(SEQ_NAME, FOLDER, unreal.LevelSequence, unreal.LevelSequenceFactoryNew())
    seq.set_display_rate(unreal.FrameRate(FPS, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(FRAMES)
    seq.set_work_range_start(0.0)
    seq.set_work_range_end(float(SECONDS))
    seq.set_view_range_start(0.0)
    seq.set_view_range_end(float(SECONDS))

    smart = unreal.MovieSceneKeyInterpolation.SMART_AUTO
    linear = unreal.MovieSceneKeyInterpolation.LINEAR

    # Director: TimelineSeconds 0 -> 30, linear (the whole film follows this one number).
    db = seq.add_possessable(director)
    tt = db.add_track(unreal.MovieSceneFloatTrack)
    tt.set_property_name_and_path("TimelineSeconds", "TimelineSeconds")
    ts = tt.add_section()
    ts.set_range(0, FRAMES)
    ch = ts.get_all_channels()[0]
    key(ch, 0, 0.0, linear)
    key(ch, FRAMES, float(SECONDS), linear)

    # Camera transform
    cb = seq.add_possessable(cam)
    tr = cb.add_track(unreal.MovieScene3DTransformTrack)
    sec = tr.add_section()
    sec.set_range(0, FRAMES)
    chans = {c.get_name(): c for c in sec.get_all_channels()}
    names = sorted(chans.keys())
    log("transform channels: " + ", ".join(names))

    def chan(prefix):
        for n in names:
            if n.startswith(prefix):
                return chans[n]
        raise RuntimeError("channel " + prefix)

    lx, ly, lz = chan("Location.X"), chan("Location.Y"), chan("Location.Z")
    rx, ry, rz = chan("Rotation.X"), chan("Rotation.Y"), chan("Rotation.Z")
    for t, loc, pitch, yaw in camera_keys(director, cam):
        f = round(t * FPS)
        key(lx, f, loc[0], smart)
        key(ly, f, loc[1], smart)
        key(lz, f, loc[2], smart)
        key(rx, f, 0.0, smart)
        key(ry, f, pitch, smart)
        key(rz, f, yaw, smart)
    for c in (chan("Scale.X"), chan("Scale.Y"), chan("Scale.Z")):
        key(c, 0, 1.0, smart)

    # Focal length (one key, editable)
    try:
        comp_binding = seq.add_possessable(cam.get_cine_camera_component())
        ft = comp_binding.add_track(unreal.MovieSceneFloatTrack)
        ft.set_property_name_and_path("Current Focal Length", "CurrentFocalLength")
        fs = ft.add_section()
        fs.set_range(0, FRAMES)
        key(fs.get_all_channels()[0], 0, POSTER_FOCAL, smart)
    except Exception as ex:
        log("focal track skipped: %s" % ex)

    # Camera cut
    cut = seq.add_track(unreal.MovieSceneCameraCutTrack)
    cs = cut.add_section()
    cs.set_range(0, FRAMES)
    bid = None
    for getter in (lambda: seq.get_binding_id(cb), lambda: unreal.MovieSceneSequenceExtensions.get_portable_binding_id(seq, seq, cb),
                   lambda: cb.get_binding_id()):
        try:
            bid = getter()
            if bid is not None:
                break
        except Exception:
            continue
    cs.set_camera_binding_id(bid)

    # Event markers for the sound designer
    tr_ = seq.get_tick_resolution()
    tick = float(tr_.numerator) / float(tr_.denominator)
    times = director.get_key_event_times()
    for label, sec_t in sorted(times.items(), key=lambda kv: kv[1]):
        mf = unreal.MovieSceneMarkedFrame()
        mf.set_editor_property("frame_number", unreal.FrameNumber(int(round(sec_t * tick))))
        mf.set_editor_property("label", "%s (%.2fs)" % (label, sec_t))
        seq.add_marked_frame(mf)
    log("markers: %d" % len(times))

    eal.save_asset(SEQ, only_if_is_dirty=False)
    if seq_actor:
        seq_actor.set_sequence(seq)
    log("created %s (%d frames)" % (SEQ, FRAMES))
    return seq


# ----------------------------------------------------------------------------- MRQ presets
def make_mrq(path, res, out_dir, video):
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    cfg = eal.duplicate_asset(SRC_MRQ, path)
    for cls in (unreal.MoviePipelineImageSequenceOutput_PNG, unreal.MoviePipelineImageSequenceOutput_EXR,
                unreal.MoviePipelineImageSequenceOutput_JPG, unreal.MoviePipelineHighResSetting):
        for s in list(cfg.find_settings_by_class(cls)):
            cfg.remove_setting(s)
    if video:
        mp4 = cfg.find_or_add_setting_by_class(unreal.MoviePipelineMP4EncoderOutput)
        for prop, value in (("average_bitrate_in_mbps", 40.0), ("include_audio", False)):
            try:
                mp4.set_editor_property(prop, value)
            except Exception as ex:
                log("mp4 setting %s skipped: %s" % (prop, ex))
    else:
        cfg.find_or_add_setting_by_class(unreal.MoviePipelineImageSequenceOutput_JPG)

    out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    out.set_editor_property("output_resolution", unreal.IntPoint(res[0], res[1]))
    dpath = unreal.DirectoryPath()
    dpath.set_editor_property("path", out_dir)
    out.set_editor_property("output_directory", dpath)
    out.set_editor_property("file_name_format", "SPROUT_30s" if video else "SPROUT_preview.{frame_number}")
    out.set_editor_property("override_existing_output", True)
    out.set_editor_property("use_custom_playback_range", False)
    if not video:
        out.set_editor_property("use_custom_frame_rate", True)
        out.set_editor_property("output_frame_rate", unreal.FrameRate(PREVIEW_FPS, 1))

    aa = cfg.find_or_add_setting_by_class(unreal.MoviePipelineAntiAliasingSetting)
    aa.set_editor_property("spatial_sample_count", 4 if video else 1)
    aa.set_editor_property("temporal_sample_count", 1)
    aa.set_editor_property("engine_warm_up_count", 8)
    aa.set_editor_property("use_camera_cut_for_warm_up", False)
    eal.save_asset(path, only_if_is_dirty=False)
    log("created %s %dx%d -> %s" % (path, res[0], res[1], out_dir))


def main():
    if not eal.does_directory_exist(FOLDER):
        eal.make_directory(FOLDER)
    if REBUILD or not eal.does_asset_exist(LEVEL):
        if CAMERA_ONLY and eal.does_asset_exist(LEVEL):
            world = unreal.EditorLoadingAndSavingUtils.load_map(LEVEL)
        else:
            world = build_level()
    else:
        world = unreal.EditorLoadingAndSavingUtils.load_map(LEVEL)
    cam, director, seq_actor = find_level_actors()
    if not (cam and director):
        raise RuntimeError("level has no SproutCamera / Director (run with SPROUT_REBUILD=1)")
    director.call_method("RebuildPlan")
    log("plan pieces: %d" % director.get_piece_count())
    if REBUILD or CAMERA_ONLY or not eal.does_asset_exist(SEQ):
        build_sequence(cam, director, seq_actor)
        if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
            raise RuntimeError("save_map failed")
    make_mrq(VIDEO_MRQ, VIDEO_RES, OUT_DIR, True)
    make_mrq(PREVIEW_MRQ, PREVIEW_RES, PREVIEW_DIR, False)
    log("DONE")


main()
