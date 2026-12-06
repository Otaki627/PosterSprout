# -*- coding: utf-8 -*-
"""Poster Rain v3 (UE 5.6). Safe to re-run; it does not touch the かんたん設定 values.

  - LS_PosterRain = 30 s (env POSTER_SECONDS), video file PosterRain_30s.mp4 (env POSTER_VIDEO_NAME)
  - fills the manager's 「1 個ずつの入れ替え」 list with the originals in NewMap_Rain (keeps on/off already set)

Run with the editor closed:
  UnrealEditor-Cmd.exe MyProject4.uproject -run=pythonscript -script=<this file> -unattended -nullrhi
"""
import os
import unreal

RAIN_MAP = "/Game/NewMap_Rain"
RAIN_SEQ = "/Game/PosterRain/LS_PosterRain"
VIDEO_MRQ = "/Game/PosterRain/MRQ_PosterRain_Video"
FPS = 30
SECONDS = int(os.environ.get("POSTER_SECONDS", "30"))
VIDEO_NAME = os.environ.get("POSTER_VIDEO_NAME", "PosterRain_%ds" % SECONDS)

eal = unreal.EditorAssetLibrary


def log(msg):
    unreal.log("##POSTERRAIN3 " + msg)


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
    log("sequence %d frames (%d s)" % (end, SECONDS))


def update_video_preset():
    cfg = eal.load_asset(VIDEO_MRQ)
    out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    out.set_editor_property("file_name_format", VIDEO_NAME)
    eal.save_asset(VIDEO_MRQ, only_if_is_dirty=False)
    log("video name %s" % VIDEO_NAME)


def main():
    world = unreal.EditorLoadingAndSavingUtils.load_map(RAIN_MAP)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    mgr = next((a for a in eas.get_all_level_actors() if a.get_actor_label() == "PosterRainManager"), None)
    if not mgr:
        raise RuntimeError("PosterRainManager not found")
    mgr.call_method("RefreshOriginalSwitches")
    rows = mgr.get_editor_property("original_switches")
    log("replace list: %d (%d off)" % (len(rows), sum(1 for r in rows if not r.get_editor_property("replace"))))
    for k in ("replace_original_objects", "falling_wobble", "original_jiggle_intensity", "size_min", "size_max",
              "grass_sway_strength", "globe_degrees_per_second", "bounce_on_contact", "bounce_on_contact_speed",
              "original_return_seconds", "unique_models", "spawn_interval", "motion_time_scale"):
        log("  %s = %s" % (k, mgr.get_editor_property(k)))
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, RAIN_MAP):
        raise RuntimeError("save_map failed")
    update_sequence()
    update_video_preset()
    log("V3 DONE")


main()
