"""SPROUT v3 (rough draft: the chain): builds the level, four cameras, four Level Sequences and the render presets (UE 5.6).

日本語:
  v3（仮）用のレベル・カメラ・シーケンス・書き出し設定を作ります。
  v1 / v2 と /Game/NewMap には一切さわりません。新しい物は全部 /Game/Sprout/V3 に入ります。
    L_Sprout_v3              NewMap のコピー（ライトだけ残し、ポスターの物は消します）
    LS_Sprout_v3_Side        横から（左へ連鎖を追う）
    LS_Sprout_v3_Top         真上から
    LS_Sprout_v3_High        斜め上から
    LS_Sprout_v3_Low         下から見上げる
    MRQ_Sprout_v3_Frames_<角度>    PNG 1080x1920（Blender で MP4 にします: encode_sprout_v2_blender.py）
    MRQ_Sprout_v3_Preview_<角度>   JPG 540x960、1 秒 6 枚（確認用）
  4 本とも同じ出来事（同じ秒数に同じ物が生える）を別の角度から撮ったものです。

Run headless with the editor closed (PowerShell):
  & "C:\\Program Files\\Epic Games\\UE_5.6\\Engine\\Binaries\\Win64\\UnrealEditor-Cmd.exe" `
      "<project>\\PosterSprout.uproject" -run=pythonscript -script="<project>\\Tools\\Sprout\\setup_sprout_v3.py" -unattended -nullrhi

Environment switches:
  SPROUT_REBUILD=1      recreate the level (otherwise only the sequences and presets are rebuilt)
"""
import json
import os
import unreal

REBUILD = os.environ.get("SPROUT_REBUILD", "") == "1"

SRC_MAP = "/Game/NewMap"
FOLDER = "/Game/Sprout/V3"
LEVEL = FOLDER + "/L_Sprout_v3"
SRC_MRQ = "/Game/MRQ_Poster_A2_300ppi"
FRAMES_MRQ = FOLDER + "/MRQ_Sprout_v3_Frames_"      # + angle name
PREVIEW_MRQ = FOLDER + "/MRQ_Sprout_v3_Preview_"    # + angle name
DRAFT_MRQ = FOLDER + "/MRQ_Sprout_v3_Draft_"        # + angle name: quick low-res check at full frame rate
MAT = "/Game/Sprout/Materials"
MESH_DIR = "/Game/Artwork/ClayAssets/Meshes/"
HI_DIR = "/Game/Sprout/Meshes/Hi/"
BLOOM_DIR = "/Game/Sprout/Meshes/Bloom/"      # denser copies (about 9x vertices) for the bud-opening curl; used first when present

ANGLES = [("Side", 0), ("Top", 1), ("High", 2), ("Low", 3)]
FPS = 30
STORY_SECONDS = 45          # the events (the director's TimelineSeconds 0..45)
SLOW = 1.0                  # 1.0 = real time (the soft, slow motion is built into the director)
SECONDS = int(round(STORY_SECONDS * SLOW))
FRAMES = FPS * SECONDS
VIDEO_RES = (1080, 1920)
PREVIEW_RES = (540, 960)
PREVIEW_FPS = 6
OUT_DIR = os.path.expanduser("~/Desktop/Poster/Video/SPROUT/v3").replace("\\", "/")
FRAMES_DIR = OUT_DIR + "/Frames"
PREVIEW_DIR = OUT_DIR + "/Preview"
DRAFT_DIR = OUT_DIR + "/Draft"

SENSOR_W = 24.0
SENSOR_H = SENSOR_W * 16.0 / 9.0
FOCAL = 30.0
GROUND_Z = 290.0

HERO = "SM_Mic_PinkBlobCell"
CHAIN_MESHES = [
    "SM_Ngt_GreenPod", "SM_Mic_AmoebaPink", "SM_Mic_BluePompom", "SM_Mic_BlueTentacleTuft", "SM_Mic_Coccolith",
    "SM_Mic_CopepodOrange", "SM_Mic_FishEgg", "SM_Mic_FuzzyCaterpillar", "SM_Mic_Foraminifera", "SM_Mic_NudibranchPink",
    "SM_Mic_RingedOrbPink", "SM_Mic_Rotifer", "SM_Mic_Stentor", "SM_Mic_Vorticella", "SM_Dia_DiamondRhomb",
    "SM_Dia_EyeDisc", "SM_Dia_TriceratiumStar", "SM_Ngt_YellowBunny", "SM_Ngt_RedImp", "SM_Ngt_TinyAstronaut",
    "SM_Ngt_GemCrystals", "SM_Ngt_GreenEyeTadpole", "SM_Ngt_YellowFlyingFish", "SM_Mic_SeaAngel", "SM_Mic_HydromedusaKnobs",
    "SM_Mic_VeligerSnail", "SM_Mic_Bipinnaria", "SM_Mic_PteropodBlue", "SM_Mic_OrangeBrain", "SM_Mic_WhiteAnemone",
    "SM_Mic_Tardigrade", "SM_Ngt_PlanetGreenOrange", "SM_Ngt_PlanetBlueSmall", "SM_Mic_Volvox", "SM_Mic_YellowPurpleOrb",
    "SM_Mic_SpiralGalaxyCell", "SM_Mic_SunOrb", "SM_Ngt_YellowEyeSun", "SM_Mic_RadiolarianStar", "SM_Ngt_RedRingDisc",
]
SPAWN_MESHES = [
    "SM_Mic_AmoebaPink", "SM_Mic_BluePompom", "SM_Mic_BlueTentacleTuft", "SM_Mic_Coccolith", "SM_Mic_FishEgg",
    "SM_Mic_Foraminifera", "SM_Mic_RingedOrbPink", "SM_Mic_Rotifer", "SM_Mic_Stentor", "SM_Mic_Vorticella",
    "SM_Ngt_GreenPod", "SM_Ngt_GemCrystals", "SM_Mic_WhiteAnemone", "SM_Mic_Tardigrade", "SM_Dia_EyeDisc",
    "SM_Mic_NudibranchPink", "SM_Ngt_GreenEyeTadpole",
]
GRASS_MESHES = [
    "SM_GrassClump4_Mic", "SM_GrassClump3_Mic", "SM_GrassBlade_Mic", "SM_StemLeafy_Mic", "SM_Ngt_GreenSprouts",
    "SM_Ngt_RedWeed", "SM_SproutSmall_Mic", "SM_FlowerYellow",
]
SPORE_MESHES = [   # small, the original (light) meshes
    "SM_Mic_SeedBits", "SM_Mic_PetalBits", "SM_Mic_BlackSporeCluster", "SM_PuffBlue", "SM_PuffPink",
    "SM_Dia_SmallDiscCluster", "SM_Mic_FishEgg", "SM_Mic_Coccolith", "SM_Mic_EggMass", "SM_Mic_RingedOrbPink",
]
FLOAT_MESHES = [   # flat and light: they float up like feathers
    "SM_Dia_PentagonStar", "SM_Dia_NaviculaBoat", "SM_Dia_SurirellaOval", "SM_Dia_LicmophoraFan", "SM_Dia_FlowerDiatom",
    "SM_Mic_PetalBits", "SM_Dia_Arachnoidiscus", "SM_Dia_Asterolampra", "SM_Mic_ChrysanthemumDisc", "SM_Mic_ObeliaDisc",
    "SM_Dia_TriceratiumStar", "SM_Mic_SnowflakeRadiolarian", "SM_Dia_CampylodiscusSaddle",
]

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(msg):
    unreal.log("##SPROUT " + msg)


def load_meshes(names, hi=True):
    out = []
    for n in names:
        m = eal.load_asset(BLOOM_DIR + n + "_Bloom." + n + "_Bloom") if hi else None
        if hi and not m:
            m = eal.load_asset(HI_DIR + n + "_Hi." + n + "_Hi")
        if not m:
            m = eal.load_asset(MESH_DIR + n + "." + n)
        if m:
            out.append(m)
        else:
            log("missing mesh " + n)
    return out


def load_jelly_map():
    base = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + "Sprout/Data/"
    path = base + "BloomMaterialMap.json"           # v3: jelly + bud-opening curl (falls back to the plain jelly set)
    if not os.path.exists(path):
        path = base + "JellyMaterialMap.json"
    log("material map " + os.path.basename(path))
    with open(path, "r", encoding="utf-8") as f:
        raw = json.load(f)
    out = {}
    for src, dst in raw.items():
        a, b = eal.load_asset(src), eal.load_asset(dst)
        if a and b:
            out[a] = b
    log("jelly map: %d of %d" % (len(out), len(raw)))
    return out


def cam_label(name):
    return "SproutCam_v3_" + name


def seq_path(name):
    return FOLDER + "/LS_Sprout_v3_" + name


# ----------------------------------------------------------------------------- level
def build_level():
    if not eal.does_directory_exist(FOLDER):
        eal.make_directory(FOLDER)
    if eal.does_asset_exist(LEVEL):
        eal.delete_asset(LEVEL)
    if not eal.duplicate_asset(SRC_MAP, LEVEL):
        raise RuntimeError("could not duplicate " + SRC_MAP)
    world = unreal.EditorLoadingAndSavingUtils.load_map(LEVEL)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    poster_cam, void_mat, remove = None, None, []
    for a in eas.get_all_level_actors():
        label = a.get_actor_label()
        if isinstance(a, unreal.CineCameraActor):
            poster_cam = a
            continue
        if isinstance(a, unreal.StaticMeshActor):
            if label == "Plane2":
                comps = a.get_components_by_class(unreal.StaticMeshComponent)
                void_mat = comps[0].get_material(0) if comps else None
            remove.append(a)
        elif isinstance(a, unreal.LevelSequenceActor):
            remove.append(a)
        else:
            log("kept " + a.get_class().get_name() + " " + label)
            if isinstance(a, unreal.DirectionalLight):
                a.light_component.set_cast_shadows(False)   # the user wants no shadows (a pure white space)
                log("sun shadows off")
            if isinstance(a, unreal.PointLight):
                a.light_component.set_cast_shadows(False)
    src_cc = poster_cam.get_cine_camera_component() if poster_cam else None
    for a in remove:
        eas.destroy_actor(a)
    log("removed %d poster objects" % len(remove))

    # A completely white space: white fog from near the camera, so far things melt softly into white (depth, airiness).
    fog = eas.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, GROUND_Z), unreal.Rotator(0, 0, 0))
    fog.set_actor_label("SPROUT_v3_Haze")
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    for prop, value in (("fog_density", 0.07), ("fog_height_falloff", 0.02), ("start_distance", 400.0),
                        ("fog_max_opacity", 1.0), ("fog_inscattering_luminance", unreal.LinearColor(2.4, 2.4, 2.4, 1.0))):
        try:
            fc.set_editor_property(prop, value)
        except Exception as ex:
            log("haze %s skipped: %s" % (prop, ex))

    for name, _ in ANGLES:
        cam = eas.spawn_actor_from_class(unreal.CineCameraActor, unreal.Vector(-300, 0, 330), unreal.Rotator(0, 0, 0))
        cam.set_actor_label(cam_label(name))
        cc = cam.get_cine_camera_component()
        fb = unreal.CameraFilmbackSettings()
        fb.set_editor_property("sensor_width", SENSOR_W)
        fb.set_editor_property("sensor_height", SENSOR_H)
        cc.set_editor_property("filmback", fb)
        cc.set_editor_property("current_focal_length", FOCAL)
        if src_cc:
            for prop in ("post_process_settings", "post_process_blend_weight", "current_aperture"):
                try:
                    cc.set_editor_property(prop, src_cc.get_editor_property(prop))
                except Exception as ex:
                    log("camera copy %s skipped: %s" % (prop, ex))
        try:
            fs = cc.get_editor_property("focus_settings")
            fs.set_editor_property("focus_method", unreal.CameraFocusMethod.DISABLE)
            cc.set_editor_property("focus_settings", fs)
            cc.set_editor_property("override_custom_near_clipping_plane", True)
            cc.set_editor_property("custom_near_clipping_plane", 2.0)
        except Exception as ex:
            log("camera settings skipped: %s" % ex)

    d = eas.spawn_actor_from_class(unreal.SproutChainDirector, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    d.set_actor_label("SPROUT_v3_Director")
    d.set_editor_property("ground_z", GROUND_Z)
    hero = load_meshes([HERO])
    if hero:
        d.set_editor_property("hero_mesh", hero[0])
    chain = load_meshes(CHAIN_MESHES)
    spawn = load_meshes(SPAWN_MESHES)
    d.set_editor_property("chain_meshes", chain)
    d.set_editor_property("spawn_meshes", spawn)
    d.set_editor_property("grass_meshes", load_meshes(GRASS_MESHES))
    d.set_editor_property("spore_meshes", load_meshes(SPORE_MESHES, hi=False))
    d.set_editor_property("float_meshes", load_meshes(FLOAT_MESHES, hi=False))
    d.set_editor_property("wave_meshes", chain)
    d.set_editor_property("jelly_material_map", load_jelly_map())
    d.set_editor_property("floor_material", eal.load_asset("/Engine/BasicShapes/BasicShapeMaterial"))
    d.set_editor_property("void_material", void_mat)
    d.set_editor_property("camera_tan_half_width", 0.5 * SENSOR_W / FOCAL)

    seq_actor = eas.spawn_actor_from_class(unreal.LevelSequenceActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    seq_actor.set_actor_label("LS_Sprout_v3_Side")
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("save_map failed")
    log("saved " + LEVEL)
    return world


def find_level_actors():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    cams, director, seq_actor = {}, None, None
    for a in eas.get_all_level_actors():
        label = a.get_actor_label()
        if label.startswith("SproutCam_v3_"):
            cams[label[len("SproutCam_v3_"):]] = a
        elif isinstance(a, unreal.SproutChainDirector):
            director = a
        elif isinstance(a, unreal.LevelSequenceActor) and label == "LS_Sprout_v3_Side":
            seq_actor = a
    return cams, director, seq_actor


# ----------------------------------------------------------------------------- sequences
def key(channel, frame, value, interp):
    channel.add_key(unreal.FrameNumber(int(frame)), float(value), 0.0, unreal.MovieSceneTimeUnit.DISPLAY_RATE, interp)


def build_sequence(name, angle, cam, director):
    path = seq_path(name)
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    seq = tools.create_asset(path.split("/")[-1], FOLDER, unreal.LevelSequence, unreal.LevelSequenceFactoryNew())
    seq.set_display_rate(unreal.FrameRate(FPS, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(FRAMES)
    seq.set_work_range_start(0.0)
    seq.set_work_range_end(float(SECONDS))
    seq.set_view_range_start(0.0)
    seq.set_view_range_end(float(SECONDS))
    linear = unreal.MovieSceneKeyInterpolation.LINEAR

    db = seq.add_possessable(director)
    tt = db.add_track(unreal.MovieSceneFloatTrack)
    tt.set_property_name_and_path("TimelineSeconds", "TimelineSeconds")
    ts = tt.add_section()
    ts.set_range(0, FRAMES)
    ch = ts.get_all_channels()[0]
    key(ch, 0, 0.0, linear)
    key(ch, FRAMES, float(STORY_SECONDS), linear)

    cb = seq.add_possessable(cam)
    tr = cb.add_track(unreal.MovieScene3DTransformTrack)
    sec = tr.add_section()
    sec.set_range(0, FRAMES)
    chans = {c.get_name(): c for c in sec.get_all_channels()}

    def chan(prefix):
        for n in sorted(chans.keys()):
            if n.startswith(prefix):
                return chans[n]
        raise RuntimeError("channel " + prefix)

    lx, ly, lz = chan("Location.X"), chan("Location.Y"), chan("Location.Z")
    rx, ry, rz = chan("Rotation.X"), chan("Rotation.Y"), chan("Rotation.Z")
    for f in range(FRAMES + 1):
        loc, rot = director.get_camera_pose_at(f / float(FPS) / SLOW, angle)
        key(lx, f, loc.x, linear)
        key(ly, f, loc.y, linear)
        key(lz, f, loc.z, linear)
        key(rx, f, 0.0, linear)
        key(ry, f, rot.pitch, linear)
        key(rz, f, rot.yaw, linear)
    for c in (chan("Scale.X"), chan("Scale.Y"), chan("Scale.Z")):
        key(c, 0, 1.0, linear)

    cut = seq.add_track(unreal.MovieSceneCameraCutTrack)
    cs = cut.add_section()
    cs.set_range(0, FRAMES)
    cs.set_camera_binding_id(seq.get_binding_id(cb))

    tr_ = seq.get_tick_resolution()
    tick = float(tr_.numerator) / float(tr_.denominator)
    for label, sec_t in sorted(director.get_key_event_times().items(), key=lambda kv: kv[1]):
        mf = unreal.MovieSceneMarkedFrame()
        mf.set_editor_property("frame_number", unreal.FrameNumber(int(round(sec_t * SLOW * tick))))
        mf.set_editor_property("label", "%s (%.2fs)" % (label, sec_t * SLOW))
        seq.add_marked_frame(mf)
    eal.save_asset(path, only_if_is_dirty=False)
    log("created %s (angle %d)" % (path, angle))
    return seq


# ----------------------------------------------------------------------------- render presets
def make_mrq(path, res, out_dir, preview, name, full_rate=False):
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    cfg = eal.duplicate_asset(SRC_MRQ, path)
    for cls in (unreal.MoviePipelineImageSequenceOutput_PNG, unreal.MoviePipelineImageSequenceOutput_EXR,
                unreal.MoviePipelineImageSequenceOutput_JPG, unreal.MoviePipelineHighResSetting,
                unreal.MoviePipelineMP4EncoderOutput):
        for s in list(cfg.find_settings_by_class(cls)):
            cfg.remove_setting(s)
    cfg.find_or_add_setting_by_class(unreal.MoviePipelineImageSequenceOutput_JPG if preview else unreal.MoviePipelineImageSequenceOutput_PNG)
    out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    out.set_editor_property("output_resolution", unreal.IntPoint(res[0], res[1]))
    dpath = unreal.DirectoryPath()
    dpath.set_editor_property("path", out_dir)
    out.set_editor_property("output_directory", dpath)
    out.set_editor_property("file_name_format", "SPROUT_v3_" + name + ".{frame_number}")
    out.set_editor_property("override_existing_output", True)
    out.set_editor_property("use_custom_playback_range", False)
    if preview and not full_rate:
        out.set_editor_property("use_custom_frame_rate", True)
        out.set_editor_property("output_frame_rate", unreal.FrameRate(PREVIEW_FPS, 1))
    # Never draw an object with a stand-in material while its shaders are still being prepared.
    try:
        cv = cfg.find_or_add_setting_by_class(unreal.MoviePipelineConsoleVariableSetting)
        cv.add_or_update_console_variable("r.PSOPrecache.ProxyCreationWhenPSOReady", 0.0)
    except Exception as ex:
        log("console variable skipped: %s" % ex)
    aa = cfg.find_or_add_setting_by_class(unreal.MoviePipelineAntiAliasingSetting)
    aa.set_editor_property("spatial_sample_count", 1 if preview else 4)
    aa.set_editor_property("temporal_sample_count", 1)
    aa.set_editor_property("engine_warm_up_count", 8)
    aa.set_editor_property("use_camera_cut_for_warm_up", False)
    eal.save_asset(path, only_if_is_dirty=False)
    log("created %s %dx%d -> %s" % (path, res[0], res[1], out_dir))


def main():
    if REBUILD or not eal.does_asset_exist(LEVEL):
        world = build_level()
    else:
        world = unreal.EditorLoadingAndSavingUtils.load_map(LEVEL)
    cams, director, seq_actor = find_level_actors()
    if not director or len(cams) < len(ANGLES):
        raise RuntimeError("level has no cameras / director (run with SPROUT_REBUILD=1)")
    director.call_method("RebuildPlan")
    log(director.dump_plan().split("\n")[0])
    with open(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()) + "SproutPlan_v3.txt", "w", encoding="utf-8") as f:
        f.write(director.dump_plan())
    side = None
    for name, angle in ANGLES:
        s = build_sequence(name, angle, cams[name], director)
        if name == "Side":
            side = s
    if seq_actor and side:
        seq_actor.set_sequence(side)
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("save_map failed")
    for name, _ in ANGLES:
        make_mrq(FRAMES_MRQ + name, VIDEO_RES, FRAMES_DIR + "/" + name, False, name)
        make_mrq(PREVIEW_MRQ + name, PREVIEW_RES, PREVIEW_DIR + "/" + name, True, name)
        make_mrq(DRAFT_MRQ + name, PREVIEW_RES, DRAFT_DIR + "/" + name, True, name, full_rate=True)
    log("DONE")


main()
