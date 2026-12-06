# -*- coding: utf-8 -*-
"""
NewMap の配置を NewMap_Rain にそろえ、カメラに映っていない物を両方のマップで片付ける。

- 片付け = 非表示（ゲーム・動画に出ない）にして、アウトライナーの「片付け」フォルダへ移すだけ。削除はしない。
- 映っているかどうかは、動画のカメラ（LS_Poster の値）で判断する。少しでも映っていれば残す。
- NewMap_Rain の雨の仕掛け（PosterRainManager・もや・出現ブロック）はそのまま。
何度実行しても大丈夫。実行: UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script=<this file>
"""
import math
import unreal

SRC_MAP = "/Game/NewMap"
RAIN_MAP = "/Game/NewMap_Rain"
CAMERA_SEQ = "/Game/LS_Poster"
TIDY_FOLDER = "片付け"
KEEP_MESHES = ("Plane",)          # 床・背景の板は対象外
KEEP_PREFIX = ("SM_EarthRound",)  # 地球は対象外

eal = unreal.EditorAssetLibrary
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def log(msg):
    unreal.log("##SYNC " + msg)


def channel_value(ch):
    try:
        if ch.has_default():
            return ch.get_default()
    except Exception:
        pass
    try:
        keys = ch.get_keys()
        if keys:
            return keys[0].get_value()
    except Exception:
        pass
    return None


def camera_from_sequence(sensor):
    seq = eal.load_asset(CAMERA_SEQ)
    vals = {}
    focal = None
    for b in seq.get_bindings():
        for t in b.get_tracks():
            name = str(t.get_display_name())
            for sec in t.get_sections():
                for ch in sec.get_all_channels():
                    v = channel_value(ch)
                    if v is None:
                        continue
                    if name == "Current Focal Length":
                        focal = v   # its channel is just "...FloatChannel_0": find it by the track name
                    else:
                        vals[ch.get_name().rsplit("_", 1)[0]] = v
    if focal is None:
        raise RuntimeError("focal length not found in %s" % CAMERA_SEQ)
    loc = (vals["Location.X"], vals["Location.Y"], vals["Location.Z"])
    pitch, yaw = vals["Rotation.Y"], vals["Rotation.Z"]
    log("camera loc (%.0f, %.0f, %.0f) pitch %.1f yaw %.1f focal %.2f sensor %.2f x %.2f" % (loc + (pitch, yaw, focal) + sensor))
    return loc, pitch, yaw, focal, sensor


def make_visible_test(loc, pitch_deg, yaw_deg, focal, sensor=(25.5, 36.0)):
    p, y = math.radians(pitch_deg), math.radians(yaw_deg)
    fwd = (math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p))
    right = (-math.sin(y), math.cos(y), 0.0)
    up = (-math.sin(p) * math.cos(y), -math.sin(p) * math.sin(y), math.cos(p))
    th, tv = sensor[0] / 2.0 / focal, sensor[1] / 2.0 / focal

    def proj(pt):
        d = [pt[i] - loc[i] for i in range(3)]
        z = sum(d[i] * fwd[i] for i in range(3))
        if z <= 1.0:
            return None
        return (sum(d[i] * right[i] for i in range(3)) / (z * th), sum(d[i] * up[i] for i in range(3)) / (z * tv))

    def visible(o, e):
        pts = [proj((o.x + sx * e.x, o.y + sy * e.y, o.z + sz * e.z)) for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)]
        front = [q for q in pts if q]
        if not front:
            return False
        if len(front) < 8:
            return True   # the camera is inside or next to it: keep it, to be safe
        pts = front
        return (max(q[0] for q in pts) >= -1 and min(q[0] for q in pts) <= 1
                and max(q[1] for q in pts) >= -1 and min(q[1] for q in pts) <= 1)
    return visible


def mesh_actors():
    return [a for a in eas.get_all_level_actors()
            if isinstance(a, unreal.StaticMeshActor) and a.static_mesh_component.static_mesh]


def tidy_target(a):
    n = a.static_mesh_component.static_mesh.get_name()
    return n not in KEEP_MESHES and not n.startswith(KEEP_PREFIX)


def tidy(a):
    a.set_actor_hidden_in_game(True)
    a.set_folder_path(TIDY_FOLDER)
    try:
        a.set_is_temporarily_hidden_in_editor(True)
    except Exception:
        pass


def record(a):
    c = a.static_mesh_component
    return {
        "label": a.get_actor_label(),
        "mesh": c.static_mesh,
        "transform": a.get_actor_transform(),
        "materials": list(c.get_editor_property("override_materials")),
        "folder": str(a.get_folder_path()),
        "hidden": a.get_editor_property("hidden"),
        "cast_shadow": c.get_editor_property("cast_shadow"),
    }


def save_current(path):
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    ok = unreal.EditorLoadingAndSavingUtils.save_map(world, path)
    log("saved %s: %s" % (path, ok))


def filmback_of_map_camera():
    cam = next((a for a in eas.get_all_level_actors() if isinstance(a, unreal.CineCameraActor)), None)
    if cam:
        fb = cam.get_cine_camera_component().get_editor_property("filmback")
        return (fb.sensor_width, fb.sensor_height)
    return (25.5, 36.0)


def main():
    # ---- NewMap: tidy up, then remember the layout
    unreal.EditorLoadingAndSavingUtils.load_map(SRC_MAP)
    visible = make_visible_test(*camera_from_sequence(filmback_of_map_camera()))
    tidied = untidied = 0
    for a in mesh_actors():
        if not tidy_target(a):
            continue
        o, e = a.get_actor_bounds(False)
        if a.get_editor_property("hidden"):
            # Put back anything this script tidied that is in the shot after all.
            if str(a.get_folder_path()) == TIDY_FOLDER and visible(o, e):
                a.set_actor_hidden_in_game(False)
                a.set_folder_path("")
                try:
                    a.set_is_temporarily_hidden_in_editor(False)
                except Exception:
                    pass
                untidied += 1
                log("put back %s" % a.get_actor_label())
            continue
        if not visible(o, e):
            tidy(a)
            tidied += 1
    src = [record(a) for a in mesh_actors()]
    cam_src = next((a for a in eas.get_all_level_actors() if isinstance(a, unreal.CineCameraActor)), None)
    cam_t = cam_src.get_actor_transform() if cam_src else None
    log("NewMap: tidied %d, put back %d, objects %d, shown %d" % (tidied, untidied, len(src), sum(1 for r in src if not r["hidden"])))
    save_current(SRC_MAP)

    # ---- NewMap_Rain: match NewMap
    unreal.EditorLoadingAndSavingUtils.load_map(RAIN_MAP)
    by_label = {}
    for a in mesh_actors():
        by_label.setdefault(a.get_actor_label(), []).append(a)
    used = set()
    added = changed = 0
    for r in src:
        pool = [a for a in by_label.get(r["label"], []) if a not in used]
        if pool:
            a = pool[0]
            changed += 1
        else:
            a = eas.spawn_actor_from_class(unreal.StaticMeshActor, r["transform"].translation, r["transform"].rotation.rotator())
            a.set_actor_label(r["label"])
            added += 1
        used.add(a)
        c = a.static_mesh_component
        c.set_mobility(unreal.ComponentMobility.MOVABLE)
        c.set_static_mesh(r["mesh"])
        a.set_actor_transform(r["transform"], False, False)
        c.set_editor_property("override_materials", r["materials"])
        c.set_editor_property("cast_shadow", r["cast_shadow"])
        a.set_actor_hidden_in_game(r["hidden"])
        a.set_folder_path(r["folder"])
        try:
            a.set_is_temporarily_hidden_in_editor(r["hidden"])
        except Exception:
            pass
    extra = 0
    for a in mesh_actors():
        if a not in used and tidy_target(a) and not a.get_editor_property("hidden"):
            tidy(a)   # not in NewMap any more
            extra += 1
    cam = next((a for a in eas.get_all_level_actors() if isinstance(a, unreal.CineCameraActor)), None)
    if cam and cam_t:
        cam.set_actor_transform(cam_t, False, False)
    log("NewMap_Rain: matched %d, added %d, tidied extra %d, shown %d" % (
        changed, added, extra, sum(1 for a in mesh_actors() if not a.get_editor_property("hidden"))))
    save_current(RAIN_MAP)
    log("SYNC DONE")


main()
