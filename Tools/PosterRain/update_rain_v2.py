"""Poster Rain v2 settings for NewMap_Rain (UE 5.6). Safe to re-run.

  - everything 3x slower (motion, spawn interval, globe)
  - original Mic/Dia/Ngt objects are replaced one per landing (made Movable in this copy of the map only)
  - white depth haze (ExponentialHeightFog "PosterRainFog")
  - LS_PosterRain 30 s (POSTER_SECONDS)
  - spawn blocks "RainSpawnPoint_N" (only added when the map has none; move / add / delete them freely)
  - physics bounce with soft bodies (BP_SoftBodyActor), invisible floor / walls / globe collider

Run with the editor closed:
  UnrealEditor-Cmd.exe MyProject4.uproject -run=pythonscript -script=<this file> -unattended -nullrhi
Fog values can be overridden with env vars POSTER_FOG_DENSITY / POSTER_FOG_START / POSTER_FOG_MAX.
"""
import os
import unreal

RAIN_MAP = "/Game/NewMap_Rain"
RAIN_SEQ = "/Game/PosterRain/LS_PosterRain"
PREVIEW_MRQ = "/Game/PosterRain/MRQ_PosterRain_Preview"
FPS = 30
SECONDS = int(os.environ.get("POSTER_SECONDS", "30"))
SLOW = 3.0
ORIGINAL_PREFIXES = ("SM_Mic_", "SM_Dia_", "SM_Ngt_")
FOG_LABEL = "PosterRainFog"
FOG_DENSITY = float(os.environ.get("POSTER_FOG_DENSITY", "0.9"))
FOG_START = float(os.environ.get("POSTER_FOG_START", "800"))
FOG_MAX = float(os.environ.get("POSTER_FOG_MAX", "0.75"))
FOG_LUM = float(os.environ.get("POSTER_FOG_LUM", "1.8"))   # haze brightness
FOG_CUTOFF = float(os.environ.get("POSTER_FOG_CUTOFF", "0"))   # 0 = fog everything; >0 keeps the far background clean
PREVIEW_STEP = int(os.environ.get("POSTER_PREVIEW_STEP", "1"))   # 1 = every frame (physics needs it)
VIDEO_MRQ = "/Game/PosterRain/MRQ_PosterRain_Video"
VIDEO_NAME = os.environ.get("POSTER_VIDEO_NAME", "PosterRain_30s")
SOFT_BP = "/Game/SoftBody/BP_SoftBodyActor"
SPAWN_LABEL = "RainSpawnPoint"
# Block positions in the SpawnArea's own space, as a fraction of its half size (x, y).
SPAWN_LAYOUT = [(-0.5, -0.35), (0.0, 0.4), (0.5, -0.1)]

eal = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("##POSTERRAIN " + msg)


def try_set(obj, prop, value):
    try:
        obj.set_editor_property(prop, value)
        return True
    except Exception as ex:
        log("skip %s.%s: %s" % (obj.get_class().get_name(), prop, ex))
        return False


def update_sequence():
    seq = eal.load_asset(RAIN_SEQ)
    end = FPS * SECONDS
    seq.set_playback_start(0)
    seq.set_playback_end(end)
    seq.set_work_range_end(float(SECONDS))
    seq.set_view_range_end(float(SECONDS))
    for track in seq.get_tracks():
        for section in track.get_sections():
            section.set_range(0, end)
    eal.save_asset(RAIN_SEQ, only_if_is_dirty=False)
    log("sequence %d frames" % end)


def update_preview_preset():
    cfg = eal.load_asset(PREVIEW_MRQ)
    out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    try_set(out, "output_frame_step", PREVIEW_STEP)
    # Literal names: {sequence_name} came out empty in command-line renders.
    try_set(out, "file_name_format", "PosterRain_Preview.{frame_number}")
    eal.save_asset(PREVIEW_MRQ, only_if_is_dirty=False)
    log("preview step %d" % PREVIEW_STEP)


def update_video_preset():
    cfg = eal.load_asset(VIDEO_MRQ)
    out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    try_set(out, "file_name_format", VIDEO_NAME)
    try_set(out, "output_frame_step", 1)
    eal.save_asset(VIDEO_MRQ, only_if_is_dirty=False)
    log("video name %s" % VIDEO_NAME)


def place_spawn_points(eas, actors, mgr):
    existing = [a for a in actors if isinstance(a, unreal.PosterRainSpawnPoint)]
    if existing:
        log("spawn blocks already in the map: %d (left as they are)" % len(existing))
        return
    area = mgr.get_editor_property("spawn_area")
    t = area.get_world_transform()
    e = area.get_editor_property("box_extent")
    for i, (fx, fy) in enumerate(SPAWN_LAYOUT):
        loc = t.transform_location(unreal.Vector(fx * e.x, fy * e.y, 0.0))
        sp = eas.spawn_actor_from_class(unreal.PosterRainSpawnPoint, loc, unreal.Rotator(0, 0, 0))
        sp.set_actor_label("%s_%d" % (SPAWN_LABEL, i + 1))
        log("spawn block %d at (%.0f, %.0f, %.0f)" % (i + 1, loc.x, loc.y, loc.z))


# The rainbow floor (Plane8): centre, turn and half size. Things fall evenly over all of it.
FLOOR_CENTER = (290.0, -160.0)
FLOOR_YAW = 37.0
FLOOR_HALF = 450.0
SPAWN_HEIGHT = 1190.0


def fit_areas_to_floor(mgr):
    rot = unreal.Rotator(0.0, 0.0, FLOOR_YAW)   # Rotator(roll, pitch, yaw)
    spawn = mgr.get_editor_property("spawn_area")
    spawn.set_world_location_and_rotation(unreal.Vector(FLOOR_CENTER[0], FLOOR_CENTER[1], SPAWN_HEIGHT), rot, False, False)
    spawn.set_editor_property("box_extent", unreal.Vector(FLOOR_HALF - 30.0, FLOOR_HALF - 30.0, 30.0))
    walk = mgr.get_editor_property("walk_area")
    e = walk.get_editor_property("box_extent")
    walk.set_editor_property("box_extent", unreal.Vector(FLOOR_HALF - 10.0, FLOOR_HALF - 10.0, e.z))
    r = spawn.get_world_rotation()
    log("spawn area over the floor: yaw %.1f, extent %s; walk area %.0f" % (r.yaw, spawn.get_editor_property("box_extent"), FLOOR_HALF - 10.0))


EXTRA_MODELS = ["/Game/ClayAssets/Meshes/SM_GeidaiKun_Mic"]


def set_layout_defaults(mgr):
    try_set(mgr, "removal_style", unreal.PosterRemoval.POP)   # only "pop" (はじける)
    try_set(mgr, "original_name_prefixes", ["SM_Mic_", "SM_Dia_", "SM_Ngt_", "SM_GeidaiKun_"])
    try_set(mgr, "model_name_prefixes", ["SM_Mic_", "SM_Dia_", "SM_Ngt_", "SM_GeidaiKun_"])   # "Collect Models From Folder" keeps it
    try_set(mgr, "grass_sway_strength", 0.3)
    try_set(mgr, "floor_excludes", ["Grass", "RedWeed", "StemLeafy"])
    try_set(mgr, "aim_at_vanishing_spots", True)
    try_set(mgr, "grass_sway", True)
    models = list(mgr.get_editor_property("models"))
    have = set(m.get_editor_property("static_mesh").get_path_name().split(".")[0]
               for m in models if m.get_editor_property("static_mesh"))
    template = next((m for m in models if m.get_editor_property("static_mesh")
                     and m.get_editor_property("static_mesh").get_name().startswith("SM_Mic_")), None)
    for path in EXTRA_MODELS:
        if path in have:
            continue
        mesh = eal.load_asset(path)
        if not mesh:
            log("missing %s" % path)
            continue
        new = template.copy() if template else unreal.PosterModel()
        new.set_editor_property("static_mesh", mesh)
        models.append(new)
        log("model added: %s" % mesh.get_name())
    mgr.set_editor_property("models", models)
    log("models %d, removal %s" % (len(models), mgr.get_editor_property("removal_style")))


def set_soft_body_defaults(mgr):
    bp = eal.load_asset(SOFT_BP)
    cls = bp.generated_class() if bp else None
    if cls:
        try_set(mgr, "soft_body_class", cls)
    try_set(mgr, "physics_bounce", True)
    try_set(mgr, "use_size_steps", True)
    try_set(mgr, "use_spawn_points", False)   # blocks stay in the map, unused
    log("soft body class: %s" % (cls.get_name() if cls else "C++ default"))


def main():
    world = unreal.EditorLoadingAndSavingUtils.load_map(RAIN_MAP)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = eas.get_all_level_actors()

    mgr = next((a for a in actors if a.get_actor_label() == "PosterRainManager"), None)
    if not mgr:
        raise RuntimeError("PosterRainManager not found")
    globe = mgr.get_editor_property("globe")

    try_set(mgr, "motion_time_scale", 1.0 / SLOW)
    try_set(mgr, "spawn_interval", 0.5 * SLOW)   # twice as often as before (1.5 s)
    try_set(mgr, "globe_degrees_per_second", 8.0 / SLOW)
    try_set(mgr, "replace_original_objects", True)
    try_set(mgr, "original_removals_per_landing", 1)
    set_soft_body_defaults(mgr)
    place_spawn_points(eas, actors, mgr)
    fit_areas_to_floor(mgr)
    set_layout_defaults(mgr)

    # Originals must be Movable to shrink/swell while vanishing (this map copy only).
    n = 0
    for a in actors:
        if not isinstance(a, unreal.StaticMeshActor) or a == globe:
            continue
        comp = a.static_mesh_component
        mesh = comp.static_mesh if comp else None
        if mesh and mesh.get_name().startswith(ORIGINAL_PREFIXES):
            if comp.mobility != unreal.ComponentMobility.MOVABLE:
                comp.set_mobility(unreal.ComponentMobility.MOVABLE)
            n += 1
    log("originals made movable: %d" % n)

    # Depth haze. A user fog (if any) is left alone and reported.
    fogs = [a for a in actors if isinstance(a, unreal.ExponentialHeightFog)]
    for f in fogs:
        log("existing fog: %s" % f.get_actor_label())
    fog = next((f for f in fogs if f.get_actor_label() == FOG_LABEL), None)
    if fogs and not fog:
        log("a fog already exists in the map; not adding another")
    else:
        if not fog:
            ground_z = mgr.get_editor_property("ground_z")
            fog = eas.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, ground_z), unreal.Rotator(0, 0, 0))
            fog.set_actor_label(FOG_LABEL)
        c = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
        try_set(c, "fog_density", FOG_DENSITY)
        try_set(c, "fog_height_falloff", 0.001)      # nearly uniform: haze grows with distance, not with height
        try_set(c, "start_distance", FOG_START)       # nearby objects stay crisp
        try_set(c, "fog_max_opacity", FOG_MAX)
        try_set(c, "fog_inscattering_luminance", unreal.LinearColor(FOG_LUM, FOG_LUM, FOG_LUM, 1.0))
        try_set(c, "directional_inscattering_luminance", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
        try_set(c, "enable_volumetric_fog", False)
        try_set(c, "fog_cutoff_distance", FOG_CUTOFF)
        log("fog density=%.3f start=%.0f max=%.2f lum=%.2f" % (FOG_DENSITY, FOG_START, FOG_MAX, FOG_LUM))

    if not unreal.EditorLoadingAndSavingUtils.save_map(world, RAIN_MAP):
        raise RuntimeError("save_map failed")
    update_sequence()
    update_preview_preset()
    update_video_preset()
    log("V2 DONE")


main()
