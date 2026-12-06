# -*- coding: utf-8 -*-
"""Poster Rain v4 (UE 5.6). Safe to re-run; it does not touch the かんたん設定 values.

  - rain comes only from the spawn block RainSpawnPoint_1 (env POSTER_SPAWN_BLOCK); each item flies in an
    arc from the block onto the spot it aims at
  - rebuilds the 「1 個ずつの入れ替え」 list (only things standing on the floor; floating ones come down like the rain,
    and the shape-shifting ones are left out); on/off already set is kept

Run with the editor closed:
  UnrealEditor-Cmd.exe MyProject4.uproject -run=pythonscript -script=<this file> -unattended -nullrhi
"""
import os
import unreal

RAIN_MAP = "/Game/NewMap_Rain"
BLOCK = os.environ.get("POSTER_SPAWN_BLOCK", "RainSpawnPoint_1")


def log(msg):
    unreal.log("##POSTERRAIN4 " + msg)


def main():
    world = unreal.EditorLoadingAndSavingUtils.load_map(RAIN_MAP)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = eas.get_all_level_actors()
    mgr = next((a for a in actors if a.get_actor_label() == "PosterRainManager"), None)
    if not mgr:
        raise RuntimeError("PosterRainManager not found")
    block = next((a for a in actors if isinstance(a, unreal.PosterRainSpawnPoint) and a.get_actor_label() == BLOCK), None)
    if not block:
        raise RuntimeError("spawn block %s not found" % BLOCK)
    mgr.set_editor_property("use_spawn_points", True)
    mgr.set_editor_property("spawn_points", [block])
    l = block.get_actor_location()
    log("spawn block %s at (%.0f, %.0f, %.0f), weight %s" % (BLOCK, l.x, l.y, l.z, block.get_editor_property("weight")))
    mgr.call_method("RefreshOriginalSwitches")
    rows = mgr.get_editor_property("original_switches")
    log("replace list: %d (%d off)" % (len(rows), sum(1 for r in rows if not r.get_editor_property("replace"))))
    for k in ("shape_shift_mesh_names", "shape_shift_interval", "replace_original_objects", "unique_models",
              "spawn_interval", "motion_time_scale", "size_min", "size_max"):
        log("  %s = %s" % (k, mgr.get_editor_property(k)))
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, RAIN_MAP):
        raise RuntimeError("save_map failed")
    log("V4 DONE")


main()
