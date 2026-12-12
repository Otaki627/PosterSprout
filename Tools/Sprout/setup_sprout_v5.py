"""SPROUT v5 (draft): the Earth rolls and the poster grows out of its trail. Level, camera, sequence, render presets (UE 5.6).

日本語:
  v5（仮）用のレベル・カメラ・シーケンス・書き出し設定を作ります。
  v1〜v4 と /Game/NewMap には一切さわりません（NewMap は読むだけ）。新しい物は全部 /Game/Sprout/V5 に入ります。
    L_Sprout_v5            NewMap のコピー（ライトは残し、ポスターの物は消してディレクターに渡します）
    LS_Sprout_v5           30 秒・2 カット + 白 + ポスター
    MRQ_Sprout_v5_Frames   PNG 1080x1920
    MRQ_Sprout_v5_Draft    JPG 540x960（確認用）

Run headless with the editor closed:
  UnrealEditor-Cmd.exe "<project>\\PosterSprout.uproject" -run=pythonscript -script="<this file>" -unattended -nullrhi
Environment: SPROUT_REBUILD=1 recreates the level.
"""
import json
import math
import os
import unreal

REBUILD = os.environ.get("SPROUT_REBUILD", "") == "1"

SRC_MAP = "/Game/NewMap"
FOLDER = "/Game/Sprout/V5"
LEVEL = FOLDER + "/L_Sprout_v5"
SEQ = FOLDER + "/LS_Sprout_v5"
SRC_MRQ = "/Game/MRQ_Poster_A2_300ppi"
MESH_DIR = "/Game/Artwork/ClayAssets/Meshes/"
HI_DIR = "/Game/Sprout/Meshes/Hi/"
BLOOM_DIR = "/Game/Sprout/Meshes/Bloom/"
TITLE_TEX = "/Game/Sprout/V4/T_SproutLogo"     # the title block the user sent (imported for v4; only read here)
LOGO_PNG = "Sprout/Data/SproutLogo_v5.png"     # (5) the logo the user sent on 2026-12-11 (成果展_rogo.png)
LOGO_TEX = FOLDER + "/T_SproutLogo_v5"
TRAIL_MAT = FOLDER + "/M_SproutTrail"
OVERLAY_SRC = "/Game/Sprout/Materials/M_SproutLogoImage"   # shared with v2-v4: only read
OVERLAY_MAT = FOLDER + "/M_SproutOverlay"

FPS = 30
SECONDS = 30
FRAMES = FPS * SECONDS
VIDEO_RES = (1080, 1920)
DRAFT_RES = (540, 960)
OUT_DIR = os.path.expanduser("~/Desktop/Poster/Video/SPROUT/v5").replace("\\", "/")
SENSOR_W = 24.0
SENSOR_H = SENSOR_W * 16.0 / 9.0
FOCAL = 30.0
GROUND_Z = 290.0
GROUND_MAX_Z = 320.0
EARTH_LABEL = "SM_EarthRound_Mic"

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


def record(a, comp):
    it = unreal.SproutRollItem()
    mesh = comp.static_mesh
    it.set_editor_property("mesh", dense(mesh.get_name()) or mesh)
    it.set_editor_property("transform", a.get_actor_transform())
    it.set_editor_property("materials", [comp.get_material(i) for i in range(comp.get_num_materials())])
    return it


PALE_RATIO = "Sprout/Data/PaleRatio.json"   # share of white / pastel texels in each mesh's BaseColor (pale_ratio.ps1)
PALE_MAX = 0.7
MAIN_COLORS = "Sprout/Data/MainColors_v5.json"   # sRGB main colour per mesh (v4 data + main_color_v5.ps1 for the rest)
SPORE_NS = "/Game/Sprout/V4/NS_SporeBalls"     # v4's pop balls: only used, never changed
# Look (user, 2026-12-11, after draft 5): brighter and whiter, haze that grows with distance.
EXPOSURE_LIFT = 0.35          # EV on top of the aperture-following exposure
GRADE = {"grade_saturation": 1.05, "grade_density": 0.9, "black_lift": 0.1}
# The rainbow band, fluorescent (user, 2026-12-11): pushed past the given colours, since haze and the grade lift them
TRAIL = {"trail_saturation": 2.4, "trail_brightness": 1.15}
FOG = {"fog_density": 0.7, "start_distance": 900.0, "fog_max_opacity": 0.72}


def pale_meshes(records):
    """Meshes whose colour is mostly white or pastel (more than 70 %): not used for the sprouts and the rain."""
    path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + PALE_RATIO
    with open(path, "r", encoding="utf-8-sig") as f:
        ratio = json.load(f)
    out, names = [], []
    for it in records:
        m = it.get_editor_property("mesh")
        n = m.get_name()
        for suffix in ("_Bloom", "_Hi"):
            if n.endswith(suffix):
                n = n[: -len(suffix)]
        if ratio.get(n, 0.0) > PALE_MAX and m not in out:
            out.append(m)
            names.append(n)
    log("pale meshes left out: %d %s" % (len(out), names))
    return out


def main_colors(records):
    path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + MAIN_COLORS
    with open(path, "r", encoding="utf-8-sig") as f:
        raw = json.load(f)
    out = {}
    for it in records:
        m = it.get_editor_property("mesh")
        n = m.get_name()
        for suffix in ("_Bloom", "_Hi"):
            if n.endswith(suffix):
                n = n[: -len(suffix)]
        c = raw.get(n)
        if c:
            out[m] = unreal.LinearColor(c[0] ** 2.2, c[1] ** 2.2, c[2] ** 2.2, 1.0)
    log("main colours: %d of %d" % (len(out), len(records)))
    return out


SOFT_MASTER = FOLDER + "/M_SproutSoftJelly"
SOFT_MI = FOLDER + "/MI_EarthSoft"


def import_logo():
    """The logo image, imported as a UI texture (alpha kept, no mips)."""
    src = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + LOGO_PNG
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", src)
    task.set_editor_property("destination_path", FOLDER)
    task.set_editor_property("destination_name", LOGO_TEX.split("/")[-1])
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    tools.import_asset_tasks([task])
    tex = eal.load_asset(LOGO_TEX)
    if tex:
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
        eal.save_asset(LOGO_TEX, only_if_is_dirty=False)
    log("logo texture %s from %s" % (tex.get_path_name() if tex else None, src))
    return tex


def make_overlay_material():
    """The white / logo / title planes: a copy of M_SproutLogoImage drawn after depth of field, so a strong back blur
    (the Poster Rain ending uses f/0.7) never smears or thins them."""
    if eal.does_asset_exist(OVERLAY_MAT):
        eal.delete_asset(OVERLAY_MAT)
    mat = eal.duplicate_asset(OVERLAY_SRC, OVERLAY_MAT)
    mat.set_editor_property("translucency_pass", unreal.MaterialTranslucencyPass.MTP_AFTER_DOF)
    unreal.MaterialEditingLibrary.recompile_material(mat)
    eal.save_asset(OVERLAY_MAT, only_if_is_dirty=False)
    log("overlay material %s (after DOF)" % OVERLAY_MAT)
    return mat


def make_trail_material():
    """The rainbow band: unlit, two-sided (it rises through the air and is seen from both sides), colour 'Color' x 'Brightness'."""
    mel = unreal.MaterialEditingLibrary
    if eal.does_asset_exist(TRAIL_MAT):
        eal.delete_asset(TRAIL_MAT)
    mat = tools.create_asset(TRAIL_MAT.split("/")[-1], FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)     # or it renders as the grey default
    # translucent: the band's start melts into the white (per-instance custom data [0] = how much)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("translucency_pass", unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF)   # blurred with the scene
    mat.set_editor_property("output_translucent_velocity", True)
    col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, 0)
    col.set_editor_property("parameter_name", "Color")
    col.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
    bri = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, 200)
    bri.set_editor_property("parameter_name", "Brightness")
    bri.set_editor_property("default_value", 1.0)
    # more vivid than the given colour (fluorescent): push it away from its grey, never below 0
    sat = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -900, 120)
    sat.set_editor_property("parameter_name", "Saturation")
    sat.set_editor_property("default_value", 1.0)
    frac = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -750, 120)
    mel.connect_material_expressions(sat, "", frac, "")
    des = mel.create_material_expression(mat, unreal.MaterialExpressionDesaturation, -600, -120)
    mel.connect_material_expressions(col, "", des, "")
    mel.connect_material_expressions(frac, "", des, "Fraction")
    # (below 0 is allowed on purpose: it cancels the white the haze adds to the weak channels)
    mat.set_editor_property("allow_negative_emissive_color", True)
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 0)
    mel.connect_material_expressions(des, "", mul, "A")
    mel.connect_material_expressions(bri, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    fade = mel.create_material_expression(mat, unreal.MaterialExpressionPerInstanceCustomData, -600, 400)
    fade.set_editor_property("data_index", 0)
    one = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -300, 400)
    mel.connect_material_expressions(fade, "", one, "")
    mel.connect_material_property(one, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    eal.save_asset(TRAIL_MAT, only_if_is_dirty=False)
    log("trail material %s" % TRAIL_MAT)
    return mat


def make_soft_earth_material(jelly, earth_mats):
    """A copy of the Earth's jelly material with a world-space squash (SoftPivot, SoftScale) added to its WPO.
    The shared jelly material is only read (v4 keeps using it unchanged)."""
    src_mi = jelly.get(earth_mats[0]) if earth_mats else None
    if not src_mi:
        log("soft earth: no jelly material for the Earth")
        return None
    base = src_mi.get_editor_property("parent")
    log("soft earth: %s parent %s (%s)" % (src_mi.get_name(), base.get_name() if base else None, base.get_class().get_name() if base else None))
    if not isinstance(base, unreal.Material):
        return None
    mel = unreal.MaterialEditingLibrary
    MP = unreal.MaterialProperty
    for path in (SOFT_MI, SOFT_MASTER):
        if eal.does_asset_exist(path):
            eal.delete_asset(path)
    mat = eal.duplicate_asset(base.get_path_name().split(".")[0], SOFT_MASTER)
    old = mel.get_material_property_input_node(mat, MP.MP_WORLD_POSITION_OFFSET)
    old_out = ""
    try:
        old_out = mel.get_material_property_input_node_output_name(mat, MP.MP_WORLD_POSITION_OFFSET) or ""
    except Exception as ex:
        log("soft earth: output name: %s" % ex)
    x, y = -700, 1400
    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, x - 600, y)
    piv = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x - 600, y + 150)
    piv.set_editor_property("parameter_name", "SoftPivot")
    piv.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
    sc = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x - 600, y + 350)
    sc.set_editor_property("parameter_name", "SoftScale")
    sc.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
    masks = []
    for node, yy in ((piv, y + 150), (sc, y + 350)):
        m = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, x - 400, yy)
        for c, v in (("r", True), ("g", True), ("b", True), ("a", False)):
            m.set_editor_property(c, v)
        mel.connect_material_expressions(node, "", m, "")
        masks.append(m)
    one = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, x - 400, y + 450)
    one.set_editor_property("constant", unreal.LinearColor(1, 1, 1, 1))
    sub1 = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, x - 200, y)
    mel.connect_material_expressions(wp, "", sub1, "A")
    mel.connect_material_expressions(masks[0], "", sub1, "B")
    sub2 = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, x - 200, y + 350)
    mel.connect_material_expressions(masks[1], "", sub2, "A")
    mel.connect_material_expressions(one, "", sub2, "B")
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, x, y + 150)
    mel.connect_material_expressions(sub1, "", mul, "A")
    mel.connect_material_expressions(sub2, "", mul, "B")
    out = mul
    if old:
        add = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, x + 200, y + 150)
        mel.connect_material_expressions(old, old_out, add, "A")
        mel.connect_material_expressions(mul, "", add, "B")
        out = add
    mel.connect_material_property(out, "", MP.MP_WORLD_POSITION_OFFSET)
    mel.recompile_material(mat)
    eal.save_asset(SOFT_MASTER, only_if_is_dirty=False)
    mi = eal.duplicate_asset(src_mi.get_path_name().split(".")[0], SOFT_MI)
    mel.set_material_instance_parent(mi, mat)
    eal.save_asset(SOFT_MI, only_if_is_dirty=False)
    log("soft earth material %s (old wpo %s/%s)" % (SOFT_MI, old.get_name() if old else None, old_out))
    return mi


# ----------------------------------------------------------------------------- level
def earth_only_light_off(a):
    """The poster's extra light for the Earth alone (lighting channel 1 only): off (user, 2026-12-12, draft 10)."""
    for c in a.get_components_by_class(unreal.LightComponent):
        ch = c.get_editor_property("lighting_channels")
        if ch.get_editor_property("channel1") and not ch.get_editor_property("channel0"):
            c.set_editor_property("intensity", 0.0)
            c.set_visibility(False)
            log("earth-only light %s off" % a.get_actor_label())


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
    rainbow, earth, sky = None, None, []
    light_yaw = 0.0
    for a in eas.get_all_level_actors():
        label = a.get_actor_label()
        if isinstance(a, unreal.CineCameraActor):
            poster_cam = a
            continue
        if isinstance(a, unreal.StaticMeshActor):
            comp = a.static_mesh_component
            remove.append(a)
            if label == "Plane2":
                void_mat = comp.get_material(0)
            if label == "Plane8":
                rainbow = unreal.SproutRollItem()
                rainbow.set_editor_property("mesh", comp.static_mesh)
                rainbow.set_editor_property("transform", a.get_actor_transform())
                rainbow.set_editor_property("materials", [comp.get_material(i) for i in range(comp.get_num_materials())])
            mesh = comp.static_mesh
            if label.startswith("Plane") or not mesh:
                continue
            if label == EARTH_LABEL or "Earth" in mesh.get_name():
                earth = record(a, comp)
                continue
            origin, extent = a.get_actor_bounds(False)
            if origin.z - extent.z > GROUND_MAX_Z:
                sky.append(record(a, comp))                # floating: the rain, and they come down in the main visual
                continue
            items.append(record(a, comp))
        elif isinstance(a, unreal.LevelSequenceActor):
            remove.append(a)
        else:
            log("kept " + a.get_class().get_name() + " " + label)
            if isinstance(a, (unreal.DirectionalLight, unreal.PointLight)):
                a.light_component.set_cast_shadows(False)
            earth_only_light_off(a)
            if isinstance(a, unreal.DirectionalLight):
                fwd = a.get_actor_forward_vector()
                light_yaw = math.degrees(math.atan2(fwd.y, fwd.x))
                log("light %s forward %s yaw %.1f" % (label, fwd, light_yaw))
    src_cc = poster_cam.get_cine_camera_component() if poster_cam else None
    pc_loc = poster_cam.get_actor_location() if poster_cam else None
    pc_rot = poster_cam.get_actor_rotation() if poster_cam else None
    for a in remove:
        eas.destroy_actor(a)
    log("poster ground objects: %d, floating %d, earth %s (removed %d actors)" % (len(items), len(sky), bool(earth), len(remove)))

    fog = eas.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, GROUND_Z), unreal.Rotator(0, 0, 0))
    fog.set_actor_label("SPROUT_v5_Haze")
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    for prop, value in (("fog_density", FOG["fog_density"]), ("fog_height_falloff", 0.001), ("start_distance", FOG["start_distance"]),
                        ("fog_max_opacity", FOG["fog_max_opacity"]),
                        ("fog_inscattering_luminance", unreal.LinearColor(1.8, 1.8, 1.8, 1.0)),
                        ("directional_inscattering_luminance", unreal.LinearColor(0.0, 0.0, 0.0, 1.0)), ("enable_volumetric_fog", False)):
        try:
            fc.set_editor_property(prop, value)
        except Exception as ex:
            log("haze %s skipped: %s" % (prop, ex))

    cam = eas.spawn_actor_from_class(unreal.CineCameraActor, unreal.Vector(-300, 0, 330), unreal.Rotator(0, 0, 0))
    cam.set_actor_label("SproutCam_v5")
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
        pp.set_editor_property("override_motion_blur_amount", True)
        pp.set_editor_property("motion_blur_amount", 0.0)
        cc.set_editor_property("post_process_settings", pp)
        fs = cc.get_editor_property("focus_settings")
        fs.set_editor_property("focus_method", unreal.CameraFocusMethod.MANUAL)
        cc.set_editor_property("focus_settings", fs)
        cc.set_editor_property("override_custom_near_clipping_plane", True)
        cc.set_editor_property("custom_near_clipping_plane", 2.0)
    except Exception as ex:
        log("camera settings skipped: %s" % ex)

    d = eas.spawn_actor_from_class(unreal.SproutRollDirector, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    d.set_actor_label("SPROUT_v5_Director")
    d.set_editor_property("ground_z", GROUND_Z)
    jelly = load_jelly_map()
    if earth:
        d.set_editor_property("earth_item", earth)
        soft = make_soft_earth_material(jelly, earth.get_editor_property("materials"))
        if soft:
            d.set_editor_property("earth_soft_material", soft)
    d.set_editor_property("poster_items", items)
    d.set_editor_property("sky_items", sky)
    d.set_editor_property("light_yaw", light_yaw)
    d.set_editor_property("pale_meshes", pale_meshes(items + sky))
    d.set_editor_property("main_colors", main_colors(sky))
    spore = eal.load_asset(SPORE_NS) if eal.does_asset_exist(SPORE_NS) else None
    d.set_editor_property("spore_system", spore)
    log("pop balls %s" % (spore.get_path_name() if spore else None))
    for p, value in list(GRADE.items()) + list(TRAIL.items()):
        d.set_editor_property(p, value)
    d.set_editor_property("jelly_material_map", jelly)
    d.set_editor_property("trail_material", make_trail_material())
    logo = import_logo()
    if logo:
        d.set_editor_property("logo_texture", logo)
    d.set_editor_property("void_material", void_mat)
    d.set_editor_property("overlay_camera", cam)
    if rainbow:
        d.set_editor_property("rainbow_floor", rainbow)
    title = eal.load_asset(TITLE_TEX)
    if title:
        d.set_editor_property("title_texture", title)
    else:
        log("no title texture " + TITLE_TEX)
    d.set_editor_property("color_unify_material", eal.load_asset("/Game/PosterRain/M_PosterColorUnify"))
    d.set_editor_property("text_material", eal.load_asset("/Game/Sprout/Materials/M_SproutText"))
    d.set_editor_property("overlay_material", make_overlay_material())
    poster_h = 36.0 * SENSOR_W / 25.46
    d.set_editor_property("poster_focal", 0.5 * SENSOR_W / (0.5 * 25.46 / 35.845))
    # As on the poster image (3:4, title block at the bottom over the rainbow road): the scene sits higher than in v4.
    d.set_editor_property("poster_sensor_offset", 0.5 * (SENSOR_H - poster_h) - 3.4)
    if pc_loc:
        d.set_editor_property("poster_cam_location", pc_loc)
        d.set_editor_property("poster_cam_rotation", unreal.Rotator(0.0, pc_rot.pitch, pc_rot.yaw))
        log("poster camera %s %s" % (pc_loc, pc_rot))

    seq_actor = eas.spawn_actor_from_class(unreal.LevelSequenceActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    seq_actor.set_actor_label("LS_Sprout_v5")
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("save_map failed")
    log("saved " + LEVEL)
    return world


def find_level_actors():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    cam, director, seq_actor = None, None, None
    for a in eas.get_all_level_actors():
        label = a.get_actor_label()
        if label == "SproutCam_v5":
            cam = a
        elif isinstance(a, unreal.SproutRollDirector):
            director = a
        elif isinstance(a, unreal.LevelSequenceActor) and label == "LS_Sprout_v5":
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
            key(eb, f, b0 + EXPOSURE_LIFT + 2.0 * math.log(fnum / a0, 2.0), linear)
        log("focus keyed (exposure bias %.2f at f/%.1f, override %s)" % (b0, a0, pp.get_editor_property("override_auto_exposure_bias")))
    except Exception as ex:
        log("focus track skipped: %s" % ex)

    # One camera, but a camera-cut section per shot, so the renderer treats each cut as a new shot (no smear across it).
    cut = seq.add_track(unreal.MovieSceneCameraCutTrack)
    edges = [0, int(round(director.get_editor_property("poster_cut_time") * FPS)), FRAMES]     # one shot, then the main visual
    for a_, b_ in zip(edges[:-1], edges[1:]):
        cs = cut.add_section()
        cs.set_range(a_, b_)
        cs.set_camera_binding_id(seq.get_binding_id(cb))
    log("camera cuts at frames %s" % edges[1:-1])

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
    out.set_editor_property("file_name_format", "SPROUT_v5.{frame_number}")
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
    with open(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()) + "SproutPlan_v5.txt", "w", encoding="utf-8") as f:
        f.write(plan)
    seq = build_sequence(cam, director)
    if seq_actor:
        seq_actor.set_sequence(seq)
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("save_map failed")
    make_mrq(FOLDER + "/MRQ_Sprout_v5_Frames", VIDEO_RES, OUT_DIR + "/Frames", False)
    make_mrq(FOLDER + "/MRQ_Sprout_v5_Draft", DRAFT_RES, OUT_DIR + "/Draft", True)
    log("DONE")


main()
