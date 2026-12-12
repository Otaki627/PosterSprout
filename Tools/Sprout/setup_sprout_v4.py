"""SPROUT v4 (draft): builds the level, one camera, one Level Sequence and the render presets (UE 5.6).

日本語:
  v4（仮）用のレベル・カメラ・シーケンス・書き出し設定を作ります。
  v1 / v2 / v3 と /Game/NewMap には一切さわりません（NewMap は読むだけ）。新しい物は全部 /Game/Sprout/V4 に入ります。
    L_Sprout_v4                 NewMap のコピー（ライトと床は残し、ポスターの物は消してディレクターに渡します）
    LS_Sprout_v4                30 秒・3 カット（カメラ 1 台で、8 秒と 17 秒で切り替え）
    MRQ_Sprout_v4_Frames        PNG 1080x1920
    MRQ_Sprout_v4_Draft         JPG 540x960、1 秒 30 枚（確認用）

Run headless with the editor closed:
  UnrealEditor-Cmd.exe "<project>\\PosterSprout.uproject" -run=pythonscript -script="<this file>" -unattended -nullrhi
Environment: SPROUT_REBUILD=1 recreates the level.
"""
import json
import math
import os
import unreal

REBUILD = os.environ.get("SPROUT_REBUILD", "") == "1"
NO_SHOT2 = os.environ.get("SPROUT_NO_SHOT2", "") == "1"   # ③ from the first frame (no falling / bursting shot)

SRC_MAP = "/Game/NewMap"
FOLDER = "/Game/Sprout/V4"
LEVEL = FOLDER + "/L_Sprout_v4"
SEQ = FOLDER + "/LS_Sprout_v4"
SRC_MRQ = "/Game/MRQ_Poster_A2_300ppi"
MESH_DIR = "/Game/Artwork/ClayAssets/Meshes/"
HI_DIR = "/Game/Sprout/Meshes/Hi/"
BLOOM_DIR = "/Game/Sprout/Meshes/Bloom/"

FPS = 30
SECONDS = 30
FRAMES = FPS * SECONDS
VIDEO_RES = (1080, 1920)
DRAFT_RES = (540, 960)
OUT_DIR = os.path.expanduser("~/Desktop/Poster/Video/SPROUT/v4").replace("\\", "/")
SENSOR_W = 24.0
SENSOR_H = SENSOR_W * 16.0 / 9.0
FOCAL = 30.0
GROUND_Z = 290.0
GROUND_MAX_Z = 320.0          # a poster object whose bottom is below this stands on the ground
FLOOR_LABEL = None            # the poster's rainbow floor is not used (objects only, in white)

HERO = "SM_Mic_PinkBlobCell"
FALL_MESHES = [
    "SM_Mic_RingedOrbPink", "SM_Mic_BluePompom", "SM_Mic_Volvox", "SM_Mic_YellowPurpleOrb", "SM_Mic_SunOrb",
    "SM_Mic_FishEgg", "SM_Mic_Coccolith", "SM_Mic_AmoebaPink", "SM_Ngt_PlanetGreenOrange", "SM_Ngt_PlanetBlueSmall",
    "SM_Mic_OrangeBrain", "SM_Mic_Foraminifera",
]
SPORE_NS = FOLDER + "/NS_SporeBalls"
SPORE_MAT = FOLDER + "/M_SporeBall"
NS_TEMPLATE = "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurstLightweight"
MAIN_COLORS = "Sprout/Data/MainColors.json"   # sRGB main colour per mesh (from the baked BaseColor textures)

SPORE_MESHES = [
    "SM_Mic_SeedBits", "SM_Mic_PetalBits", "SM_Mic_BlackSporeCluster", "SM_PuffBlue", "SM_PuffPink",
    "SM_Dia_SmallDiscCluster", "SM_Mic_FishEgg", "SM_Mic_Coccolith", "SM_Mic_EggMass", "SM_Mic_RingedOrbPink",
]

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(msg):
    unreal.log("##SPROUT " + msg)


def dense(name):
    for p in (BLOOM_DIR + name + "_Bloom." + name + "_Bloom", HI_DIR + name + "_Hi." + name + "_Hi"):
        m = eal.load_asset(p)
        if m:
            return m
    return eal.load_asset(MESH_DIR + name + "." + name)


def load_meshes(names, hi=True):
    out = []
    for n in names:
        m = dense(n) if hi else eal.load_asset(MESH_DIR + n + "." + n)
        if m:
            out.append(m)
        else:
            log("missing mesh " + n)
    return out


def load_jelly_map():
    path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + "Sprout/Data/BloomMaterialMap.json"
    with open(path, "r", encoding="utf-8") as f:
        raw = json.load(f)
    out = {}
    for src, dst in raw.items():
        a, b = eal.load_asset(src), eal.load_asset(dst)
        if a and b:
            out[a] = b
    log("bloom map: %d of %d" % (len(out), len(raw)))
    return out


# ----------------------------------------------------------------------------- spores (Niagara plain spheres)
def build_spore_material():
    if eal.does_asset_exist(SPORE_MAT):
        eal.delete_asset(SPORE_MAT)
    mel = unreal.MaterialEditingLibrary
    mat = tools.create_asset(SPORE_MAT.split("/")[-1], FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    pc = mel.create_material_expression(mat, unreal.MaterialExpressionParticleColor, -400, 0)
    mel.connect_material_property(pc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -400, 200)
    rough.set_editor_property("r", 0.42)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat.set_editor_property("used_with_niagara_mesh_particles", True)
    mel.recompile_material(mat)
    eal.save_asset(SPORE_MAT, only_if_is_dirty=False)
    log("spore material " + SPORE_MAT)
    return mat


def build_spore_system():
    mat = build_spore_material()
    if eal.does_asset_exist(SPORE_NS):
        eal.delete_asset(SPORE_NS)
    src = unreal.load_asset(NS_TEMPLATE + "." + NS_TEMPLATE.split("/")[-1])
    ns = tools.duplicate_asset(SPORE_NS.split("/")[-1], FOLDER, src) if src else None
    log("spore template %s -> %s" % (src, ns))
    sphere = eal.load_asset("/Engine/BasicShapes/Sphere.Sphere")
    # Light, quick pops as in Poster Rain (APosterRainBurst): tiny balls shot out slightly upward, gone in 0.35-0.7 s.
    report = unreal.SproutNiagaraTools.configure_spore_balls(
        ns, sphere, mat, 18,          # count
        3.6, 9.0,                     # size cm (for the hero; each burst is scaled with its object)
        280.0, 600.0, 160.0,          # speed min/max, cone angle (wide, upward)
        500.0, 0.0,                   # gravity, drag
        0.35, 0.7,                    # lifetime
        15.0)                         # spawn radius
    log("spore system: " + report)
    eal.save_asset(SPORE_NS, only_if_is_dirty=False)
    return ns


LOGO_PNG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "logo", "SproutLogo.png").replace("\\", "/")
LOGO_TEX = FOLDER + "/T_SproutLogo"


def import_logo():
    """The poster's logo block (grey, transparent background) as a UI texture."""
    if not os.path.exists(LOGO_PNG):
        log("no logo png: " + LOGO_PNG)
        return None
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", LOGO_PNG)
    task.set_editor_property("destination_path", FOLDER)
    task.set_editor_property("destination_name", "T_SproutLogo")
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = unreal.load_asset(LOGO_TEX)
    tex.set_editor_property("srgb", True)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    eal.save_asset(LOGO_TEX, only_if_is_dirty=False)
    log("logo texture %s" % LOGO_TEX)
    return tex


def load_main_colors(meshes):
    path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + MAIN_COLORS
    with open(path, "r", encoding="utf-8-sig") as f:
        raw = json.load(f)
    out = {}
    for m in meshes:
        n = m.get_name()
        for suffix in ("_Bloom", "_Hi"):
            if n.endswith(suffix):
                n = n[: -len(suffix)]
        c = raw.get(n)
        if c:
            out[m] = unreal.LinearColor(c[0] ** 2.2, c[1] ** 2.2, c[2] ** 2.2, 1.0)
    log("main colours: %d of %d" % (len(out), len(meshes)))
    return out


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

    poster_cam, void_mat, remove, items = None, None, [], []
    rainbow = None
    for a in eas.get_all_level_actors():
        label = a.get_actor_label()
        if isinstance(a, unreal.CineCameraActor):
            poster_cam = a
            continue
        if isinstance(a, unreal.StaticMeshActor):
            comp = a.static_mesh_component
            if label == "Plane2":
                void_mat = comp.get_material(0)
            if label == "Plane8":
                rainbow = unreal.SproutBloomItem()
                rainbow.set_editor_property("mesh", comp.static_mesh)
                rainbow.set_editor_property("transform", a.get_actor_transform())
                rainbow.set_editor_property("materials", [comp.get_material(i) for i in range(comp.get_num_materials())])
            remove.append(a)
            mesh = comp.static_mesh
            if label.startswith("Plane") or not mesh:
                continue
            origin, extent = a.get_actor_bounds(False)
            if origin.z - extent.z > GROUND_MAX_Z:
                continue                                   # floating poster objects are not used
            name = mesh.get_name()
            it = unreal.SproutBloomItem()
            it.set_editor_property("mesh", dense(name) or mesh)
            it.set_editor_property("transform", a.get_actor_transform())
            it.set_editor_property("materials", [comp.get_material(i) for i in range(comp.get_num_materials())])
            items.append(it)
        elif isinstance(a, unreal.LevelSequenceActor):
            remove.append(a)
        else:
            log("kept " + a.get_class().get_name() + " " + label)
            if isinstance(a, (unreal.DirectionalLight, unreal.PointLight)):
                a.light_component.set_cast_shadows(False)    # no shadows
    src_cc = poster_cam.get_cine_camera_component() if poster_cam else None
    pc_loc = poster_cam.get_actor_location() if poster_cam else None
    pc_rot = poster_cam.get_actor_rotation() if poster_cam else None
    for a in remove:
        eas.destroy_actor(a)
    log("poster ground objects: %d (removed %d actors)" % (len(items), len(remove)))

    fog = eas.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, GROUND_Z), unreal.Rotator(0, 0, 0))
    fog.set_actor_label("SPROUT_v4_Haze")
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    for prop, value in (("fog_density", 0.9), ("fog_height_falloff", 0.001), ("start_distance", 800.0), ("fog_max_opacity", 0.75),
                        ("fog_inscattering_luminance", unreal.LinearColor(1.8, 1.8, 1.8, 1.0)),   # Poster Rain's white haze
                        ("directional_inscattering_luminance", unreal.LinearColor(0.0, 0.0, 0.0, 1.0)), ("enable_volumetric_fog", False)):
        try:
            fc.set_editor_property(prop, value)
        except Exception as ex:
            log("haze %s skipped: %s" % (prop, ex))

    cam = eas.spawn_actor_from_class(unreal.CineCameraActor, unreal.Vector(-300, 0, 330), unreal.Rotator(0, 0, 0))
    cam.set_actor_label("SproutCam_v4")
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
        pp = cc.get_editor_property("post_process_settings")
        pp.set_editor_property("override_motion_blur_amount", True)     # hard cuts: no smear across the cut
        pp.set_editor_property("motion_blur_amount", 0.0)
        cc.set_editor_property("post_process_settings", pp)
        fs = cc.get_editor_property("focus_settings")
        fs.set_editor_property("focus_method", unreal.CameraFocusMethod.MANUAL)   # keyed: focus on the subject, far things blurred
        cc.set_editor_property("focus_settings", fs)
        cc.set_editor_property("override_custom_near_clipping_plane", True)
        cc.set_editor_property("custom_near_clipping_plane", 2.0)
    except Exception as ex:
        log("camera settings skipped: %s" % ex)

    d = eas.spawn_actor_from_class(unreal.SproutBloomDirector, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    d.set_actor_label("SPROUT_v4_Director")
    d.set_editor_property("ground_z", GROUND_Z)
    hero = load_meshes([HERO])
    if hero:
        d.set_editor_property("hero_mesh", hero[0])
    fall = load_meshes(FALL_MESHES)
    d.set_editor_property("fall_meshes", fall)
    d.set_editor_property("main_colors", load_main_colors(fall + hero + [it.get_editor_property("mesh") for it in items]))
    d.set_editor_property("spore_system", build_spore_system())
    d.set_editor_property("spore_meshes", load_meshes(SPORE_MESHES, hi=False))
    d.set_editor_property("poster_items", items)
    d.set_editor_property("jelly_material_map", load_jelly_map())
    d.set_editor_property("floor_material", eal.load_asset("/Engine/BasicShapes/BasicShapeMaterial"))
    d.set_editor_property("void_material", void_mat)
    d.set_editor_property("overlay_camera", cam)
    logo = import_logo()
    if logo:
        d.set_editor_property("logo_texture", logo)
        d.set_editor_property("logo_image_brightness", float(os.environ.get("SPROUT_LOGO_B", "1.9")))
        d.set_editor_property("logo_hero_width", 0.86)
        d.set_editor_property("logo_final_width", 0.9)
        d.set_editor_property("logo_final_y", 0.13)
    if NO_SHOT2:
        for prop, value in (("shot2_start", 0.0), ("shot3_start", 0.0), ("bloom_start_time", 0.0), ("fall_count", 0)):
            d.set_editor_property(prop, value)
        log("no shot 2: shot 3 runs 0 -> white")
    if rainbow:
        d.set_editor_property("rainbow_floor", rainbow)
    d.set_editor_property("color_unify_material", eal.load_asset("/Game/PosterRain/M_PosterColorUnify"))
    d.set_editor_property("text_material", eal.load_asset("/Game/Sprout/Materials/M_SproutText"))
    d.set_editor_property("overlay_material", eal.load_asset("/Game/Sprout/Materials/M_SproutLogoImage"))
    poster_h = 36.0 * SENSOR_W / 25.46          # the poster's frame height on this sensor
    d.set_editor_property("poster_focal", 0.5 * SENSOR_W / (0.5 * 25.46 / 35.845))
    d.set_editor_property("poster_sensor_offset", 0.5 * (SENSOR_H - poster_h))
    if pc_loc:
        d.set_editor_property("poster_cam_location", pc_loc)
        d.set_editor_property("poster_cam_rotation", unreal.Rotator(0.0, pc_rot.pitch, pc_rot.yaw))
        log("poster camera %s %s" % (pc_loc, pc_rot))

    seq_actor = eas.spawn_actor_from_class(unreal.LevelSequenceActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    seq_actor.set_actor_label("LS_Sprout_v4")
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("save_map failed")
    log("saved " + LEVEL)
    return world


def find_level_actors():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    cam, director, seq_actor = None, None, None
    for a in eas.get_all_level_actors():
        label = a.get_actor_label()
        if label == "SproutCam_v4":
            cam = a
        elif isinstance(a, unreal.SproutBloomDirector):
            director = a
        elif isinstance(a, unreal.LevelSequenceActor) and label == "LS_Sprout_v4":
            seq_actor = a
    return cam, director, seq_actor


# ----------------------------------------------------------------------------- sequence
def key(channel, frame, value, interp):
    channel.add_key(unreal.FrameNumber(int(frame)), float(value), 0.0, unreal.MovieSceneTimeUnit.DISPLAY_RATE, interp)


def smoother(t):
    t = min(1.0, max(0.0, t))
    return t * t * t * (t * (6.0 * t - 15.0) + 10.0)


def build_sequence(cam, director):
    if eal.does_asset_exist(SEQ):
        eal.delete_asset(SEQ)
    seq = tools.create_asset(SEQ.split("/")[-1], FOLDER, unreal.LevelSequence, unreal.LevelSequenceFactoryNew())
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
    key(ch, FRAMES, float(SECONDS), linear)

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
    prev_yaw = None
    for f in range(FRAMES + 1):
        loc, rot = director.get_camera_pose_at(f / float(FPS))
        yaw = rot.yaw
        if prev_yaw is not None:                       # keep yaw continuous (no 360-degree spins between keys)
            while yaw - prev_yaw > 180.0:
                yaw -= 360.0
            while yaw - prev_yaw < -180.0:
                yaw += 360.0
        prev_yaw = yaw
        key(lx, f, loc.x, linear)
        key(ly, f, loc.y, linear)
        key(lz, f, loc.z, linear)
        key(rx, f, rot.roll, linear)
        key(ry, f, rot.pitch, linear)
        key(rz, f, yaw, linear)
    for c in (chan("Scale.X"), chan("Scale.Y"), chan("Scale.Z")):
        key(c, 0, 1.0, linear)

    # Lens: 30 mm; under the white it switches to the poster framing: the poster's horizontal view (about 34 mm on this
    # narrower sensor) and a sensor shift so the poster sits low in the 9:16 frame with sky above it for the logo.
    try:
        ccb = seq.add_possessable(cam.get_cine_camera_component())
        tracks = []
        for label, path in (("Current Focal Length", "CurrentFocalLength"), ("Sensor Vertical Offset", "Filmback.SensorVerticalOffset")):
            t = ccb.add_track(unreal.MovieSceneFloatTrack)
            t.set_property_name_and_path(label, path)
            s = t.add_section()
            s.set_range(0, FRAMES)
            tracks.append(s.get_all_channels()[0])
        const = unreal.MovieSceneKeyInterpolation.CONSTANT
        last = None
        for f in range(FRAMES + 1):
            focal, off = director.get_lens_at(f / float(FPS))
            if last != (focal, off):
                key(tracks[0], f, focal, const)
                key(tracks[1], f, off, const)
                last = (focal, off)
        log("lens keyed")
    except Exception as ex:
        log("lens track skipped: %s" % ex)

    # Focus: on the subject (keyed every frame), with a shallow depth of field so far things blur.
    try:
        fd_t = ccb.add_track(unreal.MovieSceneFloatTrack)
        fd_t.set_property_name_and_path("Manual Focus Distance (Focus Distance)", "FocusSettings.ManualFocusDistance")
        fd_s = fd_t.add_section()
        fd_s.set_range(0, FRAMES)
        fd = fd_s.get_all_channels()[0]
        ap_t = ccb.add_track(unreal.MovieSceneFloatTrack)
        ap_t.set_property_name_and_path("Current Aperture", "CurrentAperture")
        ap_s = ap_t.add_section()
        ap_s.set_range(0, FRAMES)
        ap = ap_s.get_all_channels()[0]
        # The camera's exposure follows the aperture (physical camera exposure, as on the poster camera): keep the
        # brightness constant by moving the exposure bias with it (+2*log2(F/F0)), as Poster Rain does.
        cc = cam.get_cine_camera_component()
        pp = cc.get_editor_property("post_process_settings")
        b0 = pp.get_editor_property("auto_exposure_bias")
        a0 = max(0.5, cc.get_editor_property("current_aperture"))
        eb_t = ccb.add_track(unreal.MovieSceneFloatTrack)
        eb_t.set_property_name_and_path("Exposure Compensation", "PostProcessSettings.AutoExposureBias")
        eb_s = eb_t.add_section()
        eb_s.set_range(0, FRAMES)
        eb = eb_s.get_all_channels()[0]
        for f in range(FRAMES + 1):
            dist, fnum = director.get_focus_at(f / float(FPS))
            key(fd, f, dist, linear)
            key(ap, f, fnum, linear)
            key(eb, f, b0 + 2.0 * math.log(fnum / a0, 2.0), linear)
        log("focus keyed (exposure bias %.2f at f/%.1f, override %s)" % (b0, a0, pp.get_editor_property("override_auto_exposure_bias")))
    except Exception as ex:
        log("focus track skipped: %s" % ex)

    cut = seq.add_track(unreal.MovieSceneCameraCutTrack)
    cs = cut.add_section()
    cs.set_range(0, FRAMES)
    cs.set_camera_binding_id(seq.get_binding_id(cb))

    tr_ = seq.get_tick_resolution()
    tick = float(tr_.numerator) / float(tr_.denominator)
    for label, sec_t in sorted(director.get_key_event_times().items(), key=lambda kv: kv[1]):
        mf = unreal.MovieSceneMarkedFrame()
        mf.set_editor_property("frame_number", unreal.FrameNumber(int(round(sec_t * tick))))
        mf.set_editor_property("label", "%s (%.2fs)" % (label, sec_t))
        seq.add_marked_frame(mf)
    eal.save_asset(SEQ, only_if_is_dirty=False)
    log("created " + SEQ)
    return seq


# ----------------------------------------------------------------------------- render presets
def make_mrq(path, res, out_dir, jpg):
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    cfg = eal.duplicate_asset(SRC_MRQ, path)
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
    out.set_editor_property("file_name_format", "SPROUT_v4.{frame_number}")
    out.set_editor_property("override_existing_output", True)
    out.set_editor_property("use_custom_playback_range", False)
    try:
        cv = cfg.find_or_add_setting_by_class(unreal.MoviePipelineConsoleVariableSetting)
        cv.add_or_update_console_variable("r.PSOPrecache.ProxyCreationWhenPSOReady", 0.0)
    except Exception as ex:
        log("console variable skipped: %s" % ex)
    aa = cfg.find_or_add_setting_by_class(unreal.MoviePipelineAntiAliasingSetting)
    aa.set_editor_property("spatial_sample_count", 1 if jpg else 4)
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
    cam, director, seq_actor = find_level_actors()
    if not director or not cam:
        raise RuntimeError("level has no camera / director (run with SPROUT_REBUILD=1)")
    director.call_method("RebuildPlan")
    plan = director.dump_plan()
    log(plan.split("\n")[0])
    with open(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()) + "SproutPlan_v4.txt", "w", encoding="utf-8") as f:
        f.write(plan)
    seq = build_sequence(cam, director)
    if seq_actor:
        seq_actor.set_sequence(seq)
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("save_map failed")
    make_mrq(FOLDER + "/MRQ_Sprout_v4_Frames", VIDEO_RES, OUT_DIR + "/Frames", False)
    make_mrq(FOLDER + "/MRQ_Sprout_v4_Draft", DRAFT_RES, OUT_DIR + "/Draft", True)
    log("DONE")


main()
