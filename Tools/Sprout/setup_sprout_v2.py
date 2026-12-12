"""SPROUT v2 (two cuts): builds the level, the camera, the Level Sequence and the render presets (UE 5.6).

日本語:
  v2 の映像（カット1 24 秒＋カット2 6 秒）用のレベル・カメラ・シーケンス・書き出し設定を作ります。
  v1（/Game/Sprout/L_Sprout_Animation, LS_Sprout_30s）と /Game/NewMap には一切さわりません。
  新しい物は全部 /Game/Sprout/V2 に入ります。
    L_Sprout_v2              NewMap のコピー。ポスターの物は Director に記録してからこのコピーから消します
    LS_Sprout_v2_30s         30 fps 900 フレーム：TimelineSeconds 0→30、カメラ、カメラカット、目印
    MRQ_Sprout_v2_Video      MP4 1080x1920
    MRQ_Sprout_v2_Preview    JPG 540x960、1 秒 6 枚（確認用）
  カメラは 1 台です。24 秒ちょうど（画面が真っ白の瞬間）にポスターの構図へ切り替わります（カット 2）。
  1 台にしているのは、書き出し（Movie Render Queue）がカメラカットごとに別ファイルに分けないようにするためです。

Run headless with the editor closed (PowerShell):
  & "C:\\Program Files\\Epic Games\\UE_5.6\\Engine\\Binaries\\Win64\\UnrealEditor-Cmd.exe" `
      "<project>\\PosterSprout.uproject" -run=pythonscript -script="<project>\\Tools\\Sprout\\setup_sprout_v2.py" -unattended -nullrhi

Environment switches:
  SPROUT_REBUILD=1      recreate the level and the sequence
  SPROUT_CAMERA_ONLY=1  keep the level, rebuild only the sequence (after changing timing in the Director)
"""
import json
import math
import os
import unreal

REBUILD = os.environ.get("SPROUT_REBUILD", "") == "1"
CAMERA_ONLY = os.environ.get("SPROUT_CAMERA_ONLY", "") == "1"

SRC_MAP = "/Game/NewMap"
FOLDER = "/Game/Sprout/V2"
LEVEL = FOLDER + "/L_Sprout_v2"
SEQ_NAME = "LS_Sprout_v2_30s"
SEQ = FOLDER + "/" + SEQ_NAME
SRC_MRQ = "/Game/MRQ_Poster_A2_300ppi"
VIDEO_MRQ = FOLDER + "/MRQ_Sprout_v2_Video"
PREVIEW_MRQ = FOLDER + "/MRQ_Sprout_v2_Preview"
FRAMES_MRQ = FOLDER + "/MRQ_Sprout_v2_Frames"
MAT = "/Game/Sprout/Materials"
MESH_DIR = "/Game/Artwork/ClayAssets/Meshes/"
HI_DIR = "/Game/Sprout/Meshes/Hi/"

FPS = 30
SECONDS = 30
FRAMES = FPS * SECONDS
VIDEO_RES = (1080, 1920)
PREVIEW_RES = (540, 960)
PREVIEW_FPS = 6
OUT_DIR = os.path.expanduser("~/Desktop/Poster/Video/SPROUT/v2").replace("\\", "/")
PREVIEW_DIR = OUT_DIR + "/Preview"
FRAMES_DIR = OUT_DIR + "/Frames"

POSTER_CAM_LOC = (-782.31801, 54.60762, 707.6857)
POSTER_CAM_ROT = (-11.6, -4.2)     # pitch, yaw
POSTER_FOCAL = 35.85221
ASPECT_W, ASPECT_H = 9.0, 16.0

GROUND_Z = 290.0
EARTH_LABEL = "SM_EarthRound_Mic"
FLOOR_LABEL = "Plane8"
REMOVE_LABELS = {"Plane6", "LS_Poster"}
KEEP_LABELS = {"Plane2"}

HERO = "SM_Mic_PinkBlobCell"
SPROUT_MESHES = [
    "SM_GrassClump4_Mic", "SM_StemLeafy_Mic", "SM_Ngt_GreenSprouts", "SM_Ngt_RedWeed", "SM_Ngt_GreenPod",
    "SM_Mic_AmoebaPink", "SM_Mic_BluePompom", "SM_Mic_BlueTentacleTuft", "SM_Mic_Coccolith", "SM_Mic_CopepodOrange",
    "SM_Mic_FishEgg", "SM_Mic_FuzzyCaterpillar", "SM_Mic_Foraminifera", "SM_Mic_NudibranchPink", "SM_Mic_RingedOrbPink",
    "SM_Mic_Rotifer", "SM_Mic_Stentor", "SM_Mic_Vorticella", "SM_Dia_DiamondRhomb", "SM_Dia_Triangle",
    "SM_Dia_EyeDisc", "SM_Dia_TriceratiumStar",
]
FALLING_MESHES = [
    "SM_Dia_PentagonStar", "SM_Dia_SpindleIrid", "SM_Dia_NaviculaBoat", "SM_Dia_SurirellaOval", "SM_Dia_CoscinodiscusIrid",
    "SM_Mic_SunOrb", "SM_Mic_YellowPurpleOrb", "SM_Mic_HaloOrbCell", "SM_Mic_RadiolarianStar", "SM_Mic_SnowflakeRadiolarian",
    "SM_Mic_SpiralGalaxyCell", "SM_Mic_Ceratium", "SM_Mic_Pyrocystis", "SM_Ngt_YellowEyeSun", "SM_Ngt_RedRingDisc",
]
MERGE_MESHES = [
    "SM_Ngt_YellowBunny", "SM_Ngt_RedImp", "SM_Ngt_TinyAstronaut", "SM_Ngt_GemCrystals", "SM_Ngt_GreenEyeTadpole",
    "SM_Ngt_YellowFlyingFish", "SM_Mic_SeaAngel", "SM_Mic_HydromedusaKnobs", "SM_Mic_VeligerSnail", "SM_Mic_Bipinnaria",
    "SM_Mic_PteropodBlue", "SM_Mic_OrangeBrain", "SM_Mic_WhiteAnemone", "SM_Mic_Tardigrade", "SM_Mic_BluePompom",
]
LARGE_MERGE_MESHES = [
    "SM_Ngt_PlanetGreenOrange", "SM_Ngt_PlanetBlueSmall", "SM_Mic_Volvox", "SM_Mic_YellowPurpleOrb",
    "SM_Mic_SpiralGalaxyCell", "SM_Mic_SunOrb", "SM_Mic_OrangeBrain",
]

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(msg):
    unreal.log("##SPROUT " + msg)


def load_meshes(names, hi=True):
    out = []
    for n in names:
        m = None
        if hi:
            m = eal.load_asset(HI_DIR + n + "_Hi." + n + "_Hi")
        if not m:
            m = eal.load_asset(MESH_DIR + n + "." + n)
            if m and hi:
                log("no high-vertex copy of " + n + ", using the original")
        if m:
            out.append(m)
        else:
            log("missing mesh " + n)
    return out


def load_jelly_map():
    path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + "Sprout/Data/JellyMaterialMap.json"
    with open(path, "r", encoding="utf-8") as f:
        raw = json.load(f)
    out = {}
    for src, dst in raw.items():
        a, b = eal.load_asset(src), eal.load_asset(dst)
        if a and b:
            out[a] = b
    log("jelly map: %d of %d" % (len(out), len(raw)))
    return out


# ----------------------------------------------------------------------------- vector helpers
def basis(pitch, yaw):
    p, y = math.radians(pitch), math.radians(yaw)
    fwd = (math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p))
    up = (-math.sin(p) * math.cos(y), -math.sin(p) * math.sin(y), math.cos(p))
    return fwd, up


def add(a, b, s=1.0):
    return (a[0] + b[0] * s, a[1] + b[1] * s, a[2] + b[2] * s)


def lerp(a, b, u):
    return a + (b - a) * u


def lerp3(a, b, u):
    return (a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, a[2] + (b[2] - a[2]) * u)


def smooth(a, b, x):
    if b <= a:
        return 1.0 if x >= b else 0.0
    u = min(1.0, max(0.0, (x - a) / (b - a)))
    return u * u * (3.0 - 2.0 * u)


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
    if not eal.does_directory_exist(FOLDER):
        eal.make_directory(FOLDER)
    if eal.does_asset_exist(LEVEL):
        eal.delete_asset(LEVEL)
    if not eal.duplicate_asset(SRC_MAP, LEVEL):
        raise RuntimeError("could not duplicate " + SRC_MAP)
    world = unreal.EditorLoadingAndSavingUtils.load_map(LEVEL)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    poster_cam = None
    items, earth_item, floor_item = [], None, None
    remove = []
    void_mat = None
    for a in eas.get_all_level_actors():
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
    log("recorded %d poster objects" % len(items))

    # One camera for both cuts: the poster lens with a 9:16 filmback (extra sky above the poster's frame).
    src_cc = poster_cam.get_cine_camera_component()
    fb = src_cc.get_editor_property("filmback")
    sw, sh = fb.get_editor_property("sensor_width"), fb.get_editor_property("sensor_height")
    new_h = sw * ASPECT_H / ASPECT_W
    offset = 0.5 * (new_h - sh)
    for a in remove:
        eas.destroy_actor(a)

    cam = eas.spawn_actor_from_class(unreal.CineCameraActor, unreal.Vector(*POSTER_CAM_LOC),
                                     unreal.Rotator(roll=0.0, pitch=POSTER_CAM_ROT[0], yaw=POSTER_CAM_ROT[1]))
    cam.set_actor_label("SproutCam_v2")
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
    try:
        cc.set_editor_property("override_custom_near_clipping_plane", True)
        cc.set_editor_property("custom_near_clipping_plane", 2.0)
    except Exception as ex:
        log("near clip skipped: %s" % ex)

    d = eas.spawn_actor_from_class(unreal.SproutFilmDirector, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    d.set_actor_label("SPROUT_v2_Director")
    d.set_editor_property("poster_items", items)
    d.set_editor_property("earth_item", earth_item)
    d.set_editor_property("floor_item", floor_item)
    d.set_editor_property("cut1_camera", cam)
    d.set_editor_property("cut2_camera", cam)
    d.set_editor_property("ground_z", GROUND_Z)
    d.set_editor_property("floor_cut1_material", eal.load_asset(MAT + "/MI_SproutRainbowFloor"))
    d.set_editor_property("earth_grow_material", eal.load_asset(MAT + "/MI_SproutEarth"))
    d.set_editor_property("text_material", eal.load_asset(MAT + "/M_SproutText"))
    d.set_editor_property("overlay_material", eal.load_asset(MAT + "/M_SproutLogoImage"))
    d.set_editor_property("void_material", void_mat)
    hero = load_meshes([HERO])
    if hero:
        d.set_editor_property("hero_mesh", hero[0])
    d.set_editor_property("sprout_meshes", load_meshes(SPROUT_MESHES))
    d.set_editor_property("falling_meshes", load_meshes(FALLING_MESHES))
    d.set_editor_property("merge_meshes", load_meshes(MERGE_MESHES))
    d.set_editor_property("large_merge_meshes", load_meshes(LARGE_MERGE_MESHES))
    d.set_editor_property("jelly_material_map", load_jelly_map())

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
        if label == "SproutCam_v2":
            cam = a
        elif isinstance(a, unreal.SproutFilmDirector):
            director = a
        elif label == SEQ_NAME and isinstance(a, unreal.LevelSequenceActor):
            seq_actor = a
    return cam, director, seq_actor


# ----------------------------------------------------------------------------- camera path
def camera_keys(director, cam):
    """Cut 1: looking down at the first object, the camera slowly rises and tilts up until everything is in view,
    then moves in on the Earth until it fills the frame. Cut 2: the poster camera."""
    cc = cam.get_cine_camera_component()
    fb = cc.get_editor_property("filmback")
    sw = fb.get_editor_property("sensor_width")
    sh = fb.get_editor_property("sensor_height")
    off = fb.get_editor_property("sensor_vertical_offset")
    focal = POSTER_FOCAL
    tan_h = 0.5 * sw / focal
    tan_d = math.hypot(0.5 * sw, 0.5 * sh + abs(off)) / focal     # to the farthest frame corner

    eb = director.get_editor_property("earth_birth_time")
    ef = director.get_editor_property("earth_fill_time")
    cut = director.get_editor_property("cut_time")
    cl = director.get_editor_property("center_location")
    ground_c = (cl.x, cl.y, GROUND_Z)

    def place(target, dist, pitch, yaw):
        fwd, up = basis(pitch, yaw)
        ray = add(fwd, up, off / focal)             # the frame centre (the filmback is shifted up)
        n = math.sqrt(sum(v * v for v in ray))
        ray = (ray[0] / n, ray[1] / n, ray[2] / n)
        return add(target, ray, -dist)

    def spread(t):
        _, r = director.get_spread_at(t)
        return r

    def obj(t):
        c, r = director.get_earth_sphere_at(t)
        return (c.x, c.y, c.z), r

    step = 0.25
    ts = [i * step for i in range(int(round(cut / step)))]
    i_eb = next(i for i, t in enumerate(ts) if t >= eb)
    # Close on the first object for its 2 s pop, then a slow rise until the whole spread is in view (~10 s),
    # never closer than what the objects on the ground need.
    _, hero_r = obj(1.0)
    d0 = max(hero_r / (0.40 * tan_h), 150.0)
    need = [1.1 * spread(t) / tan_h for t in ts[:i_eb]]
    d_max = max(need + [d0])
    sm = []
    for i in range(i_eb):
        t = ts[i]
        u = (t - 1.9) / 8.0
        u = 0.0 if u <= 0 else (1.0 if u >= 1 else u * u * u * (u * (u * 6 - 15) + 10))
        sm.append(max(lerp(d0, d_max, u), need[i] * 0.85 if t > 2.0 else 0.0))
    for i in range(1, i_eb):
        sm[i] = max(sm[i], sm[i - 1])               # the camera only ever rises before the Earth
    d_eb = sm[-1]
    _, r_fill = obj(ef)
    d_fill = 0.98 * r_fill / math.sin(math.atan(tan_d))
    log("camera: d(0)=%.0f  d(earth)=%.0f  earth radius at fill %.0f -> d %.0f" % (sm[0], d_eb, r_fill, d_fill))

    keys = []
    for i, t in enumerate(ts):
        if abs(t / 0.5 - round(t / 0.5)) > 1e-6 and t < eb:
            continue                                       # a key every 0.5 s before the Earth
        oc, orad = obj(t)
        yaw = lerp(-28.0, POSTER_CAM_ROT[1], smooth(0.0, cut, t))
        if t < eb:
            d = sm[i]
            pitch = lerp(-84.0, -40.0, smooth(0.0, 12.0, t)) + 6.0 * smooth(12.0, eb, t)
            hero_aim = (oc[0], oc[1], GROUND_Z + 0.5 * (oc[2] - GROUND_Z))
            target = lerp3(hero_aim, add(ground_c, (0, 0, 40)), smooth(2.0, 9.0, t))
        else:
            u = smooth(eb, ef, t)
            d = lerp(d_eb, d_fill, u) * (1.0 - 0.03 * smooth(ef, cut, t))
            pitch = lerp(-34.0, -16.0, u)
            target = lerp3(add(ground_c, (0, 0, 40)), oc, smooth(eb, eb + 1.2, t))
        keys.append((t, place(target, d, pitch, yaw), pitch, yaw))
    # Hold the last cut-1 pose until the cut, then the poster camera.
    last = keys[-1]
    keys.append(((cut * FPS - 1) / FPS, last[1], last[2], last[3]))
    keys.append((cut, POSTER_CAM_LOC, POSTER_CAM_ROT[0], POSTER_CAM_ROT[1]))
    keys.append((float(SECONDS), POSTER_CAM_LOC, POSTER_CAM_ROT[0], POSTER_CAM_ROT[1]))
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
    const = unreal.MovieSceneKeyInterpolation.CONSTANT

    db = seq.add_possessable(director)
    tt = db.add_track(unreal.MovieSceneFloatTrack)
    tt.set_property_name_and_path("TimelineSeconds", "TimelineSeconds")
    ts = tt.add_section()
    ts.set_range(0, FRAMES)
    ch = ts.get_all_channels()[0]
    key(ch, 0, 0.0, linear)
    key(ch, FRAMES, float(SECONDS), linear)

    cb = seq.add_possessable(cam)
    tr = cb.add_track(unreal.MovieScene3DTransformTrack)
    sec = tr.add_section()
    sec.set_range(0, FRAMES)
    chans = {c.get_name(): c for c in sec.get_all_channels()}
    names = sorted(chans.keys())

    def chan(prefix):
        for n in names:
            if n.startswith(prefix):
                return chans[n]
        raise RuntimeError("channel " + prefix)

    lx, ly, lz = chan("Location.X"), chan("Location.Y"), chan("Location.Z")
    rx, ry, rz = chan("Rotation.X"), chan("Rotation.Y"), chan("Rotation.Z")
    cut_frame = int(round(director.get_editor_property("cut_time") * FPS))
    for t, loc, pitch, yaw in camera_keys(director, cam):
        f = int(round(t * FPS))
        interp = const if f == cut_frame - 1 else smart     # hard cut into the poster camera
        key(lx, f, loc[0], interp)
        key(ly, f, loc[1], interp)
        key(lz, f, loc[2], interp)
        key(rx, f, 0.0, interp)
        key(ry, f, pitch, interp)
        key(rz, f, yaw, interp)
    for c in (chan("Scale.X"), chan("Scale.Y"), chan("Scale.Z")):
        key(c, 0, 1.0, smart)

    try:
        comp_binding = seq.add_possessable(cam.get_cine_camera_component())
        ft = comp_binding.add_track(unreal.MovieSceneFloatTrack)
        ft.set_property_name_and_path("Current Focal Length", "CurrentFocalLength")
        fs = ft.add_section()
        fs.set_range(0, FRAMES)
        key(fs.get_all_channels()[0], 0, POSTER_FOCAL, smart)
    except Exception as ex:
        log("focal track skipped: %s" % ex)

    cut = seq.add_track(unreal.MovieSceneCameraCutTrack)
    cs = cut.add_section()
    cs.set_range(0, FRAMES)
    cs.set_camera_binding_id(seq.get_binding_id(cb))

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
def make_mrq(path, res, out_dir, kind):
    """kind: "mp4" (Windows H.264 encoder), "frames" (full-quality PNGs for encode_sprout_v2_blender.py), "preview" (JPG, 6 fps)."""
    video = kind != "preview"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    cfg = eal.duplicate_asset(SRC_MRQ, path)
    for cls in (unreal.MoviePipelineImageSequenceOutput_PNG, unreal.MoviePipelineImageSequenceOutput_EXR,
                unreal.MoviePipelineImageSequenceOutput_JPG, unreal.MoviePipelineHighResSetting):
        for s in list(cfg.find_settings_by_class(cls)):
            cfg.remove_setting(s)
    if kind == "mp4":
        mp4 = cfg.find_or_add_setting_by_class(unreal.MoviePipelineMP4EncoderOutput)
        for prop, value in (("average_bitrate_in_mbps", 40.0), ("include_audio", False)):
            try:
                mp4.set_editor_property(prop, value)
            except Exception as ex:
                log("mp4 setting %s skipped: %s" % (prop, ex))
    elif kind == "frames":
        cfg.find_or_add_setting_by_class(unreal.MoviePipelineImageSequenceOutput_PNG)
    else:
        cfg.find_or_add_setting_by_class(unreal.MoviePipelineImageSequenceOutput_JPG)

    out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    out.set_editor_property("output_resolution", unreal.IntPoint(res[0], res[1]))
    dpath = unreal.DirectoryPath()
    dpath.set_editor_property("path", out_dir)
    out.set_editor_property("output_directory", dpath)
    out.set_editor_property("file_name_format", {"mp4": "SPROUT_v2_30s", "frames": "SPROUT_v2.{frame_number}"}.get(kind, "SPROUT_v2_preview.{frame_number}"))
    out.set_editor_property("override_existing_output", True)
    out.set_editor_property("use_custom_playback_range", False)
    if not video:
        out.set_editor_property("use_custom_frame_rate", True)
        out.set_editor_property("output_frame_rate", unreal.FrameRate(PREVIEW_FPS, 1))

    # Previews: never draw an object with a stand-in material while its shaders are still being prepared.
    # (Left out of the MP4 preset to keep it as v1 had it.)
    try:
        if kind == "mp4":
            raise RuntimeError("not for the MP4 preset")
        cv = cfg.find_or_add_setting_by_class(unreal.MoviePipelineConsoleVariableSetting)
        cv.add_or_update_console_variable("r.PSOPrecache.ProxyCreationWhenPSOReady", 0.0)
    except Exception as ex:
        log("console variable skipped: %s" % ex)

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
        raise RuntimeError("level has no SproutCam_v2 / Director (run with SPROUT_REBUILD=1)")
    director.call_method("RebuildPlan")
    log("plan pieces: %d, merges: %d" % (director.get_piece_count(), director.get_merge_count()))
    if REBUILD or CAMERA_ONLY or not eal.does_asset_exist(SEQ):
        build_sequence(cam, director, seq_actor)
        if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
            raise RuntimeError("save_map failed")
    make_mrq(VIDEO_MRQ, VIDEO_RES, OUT_DIR, "mp4")
    make_mrq(FRAMES_MRQ, VIDEO_RES, FRAMES_DIR, "frames")
    make_mrq(PREVIEW_MRQ, PREVIEW_RES, PREVIEW_DIR, "preview")
    log("DONE")


main()
