import math
import json
from pathlib import Path

import unreal
import sprout_v5_camera as camera
import sprout_v5_drift as drift

LABEL = "SPROUT_FLYBY_POINT"
ACTORS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
CONFIG = Path(__file__).resolve().parents[2] / "Tools/Sprout/flyby_point.json"


@unreal.uclass()
class SproutFlybyPointSettings(unreal.Object):
    seconds = unreal.uproperty(float, meta={
        "DisplayName": "通過する時刻（秒）",
        "Category": "カメラ"
    })
    duration = unreal.uproperty(float, meta={
        "DisplayName": "通過演出の長さ（秒）",
        "Category": "カメラ"
    })
    distance = unreal.uproperty(float, meta={
        "DisplayName": "目印からの横方向の距離（cm）",
        "Category": "カメラ"
    })
    height = unreal.uproperty(float, meta={
        "DisplayName": "目印からの高さ（cm）",
        "Category": "カメラ"
    })


def context():
    sequence = camera.SEQUENCER.get_current_level_sequence()

    if not sequence or sequence.get_path_name().split(".")[0] != drift.FLYBY_SEQUENCE:
        raise RuntimeError("Drift Flybyのシーケンスを開いてください。")

    director, _, _, _ = camera.resolve_bindings(sequence)
    return sequence, director


def find_point():
    points = [
        actor for actor in ACTORS.get_all_level_actors()
        if isinstance(actor, unreal.TargetPoint)
        and actor.get_actor_label() == LABEL
    ]

    if len(points) > 1:
        raise RuntimeError("同じ名前の通過地点が複数あります。")

    return points[0] if points else None


def create_point():
    _, director = context()
    point = find_point()

    if point is None:
        camera.SEQUENCER.pause()
        seconds = director.get_editor_property("drift_feature_time")
        location, rotation = director.get_camera_pose_at(seconds)
        forward = unreal.MathLibrary.get_forward_vector(rotation)

        position = location + forward * 600.0
        position.z = max(
            position.z,
            director.get_editor_property("ground_z") + 80.0
        )

        with unreal.ScopedEditorTransaction("Create Flyby Point"):
            point = ACTORS.spawn_actor_from_class(
                unreal.TargetPoint, position
            )

            if point is None:
                raise RuntimeError("通過地点を作成できませんでした。")

            point.set_actor_label(LABEL)

    ACTORS.set_selected_level_actors([point])
    unreal.log("通過地点を選択しました: " + LABEL)


def adjust_curves(sequence, director, times, curves, exposure, settings, point=None):
    point = point if point is not None else find_point()

    if point is None:
        raise RuntimeError("先に通過地点を作成してください。")

    anchor = point.get_actor_location()

    center = settings["seconds"]
    half = settings["duration"] * 0.5
    distance = settings["distance"]
    height = settings["height"]

    safe_end = min(
        director.get_editor_property("cross_time"),
        director.get_editor_property("white_fade_start")
    ) - 0.6

    if half < 1 or center - half < min(times.values()) or center + half > safe_end:
        raise RuntimeError("通過区間が長すぎるか、時刻が範囲外です。")

    if abs(distance) < 80:
        raise RuntimeError("通過距離は絶対値80cm以上にしてください。")

    def pos(frame):
        return unreal.Vector(
            *(curves[name][frame] for name in camera.POSE[:3])
        )

    def nearest(seconds):
        return min(times, key=lambda frame: abs(times[frame] - seconds))

    middle = nearest(center)
    before = nearest(center - half * 0.25)
    after = nearest(center + half * 0.25)

    base = pos(middle)
    direction = pos(after) - pos(before)
    length = math.hypot(direction.x, direction.y)

    if length < 0.001:
        raise RuntimeError("カメラの移動方向を取得できませんでした。")

    base_rot = unreal.Rotator(
        pitch=curves[camera.POSE[4]][middle],
        yaw=curves[camera.POSE[5]][middle],
        roll=curves[camera.POSE[3]][middle]
    )

    base_forward = unreal.MathLibrary.get_forward_vector(base_rot)

    earth = base + base_forward * curves[camera.FOCUS[0]][middle]

    radial = anchor - earth
    radius = math.hypot(radial.x, radial.y)

    if radius < 1.0:
        radial = base - earth
        radius = max(1.0, math.hypot(radial.x, radial.y))

    forward = unreal.Vector(
        -radial.y / radius,
        radial.x / radius,
        0
    )

    if unreal.MathLibrary.dot_vector_vector(forward, direction) < 0:
        forward = forward * -1.0

    right = unreal.Vector(-forward.y, forward.x, 0)

    side = 1.0 if unreal.MathLibrary.dot_vector_vector(
        base - anchor, right
    ) >= 0 else -1.0

    if distance < 0:
        side *= -1.0

    travel = max(240.0, min(800.0, length * 2.0))
    ground = director.get_editor_property("ground_z")

    for frame, seconds in times.items():
        phase = (seconds - center) / half

        if abs(phase) >= 1:
            continue

        weight = drift.ease(1.0 - abs(phase))

        original = pos(frame)

        rotation = unreal.Rotator(
            pitch=curves[camera.POSE[4]][frame],
            yaw=curves[camera.POSE[5]][frame],
            roll=curves[camera.POSE[3]][frame]
        )

        original_forward = unreal.MathLibrary.get_forward_vector(rotation)

        lane = (
            anchor
            + forward * (phase * travel)
            + right * (abs(distance) * side)
            + unreal.Vector(0, 0, height)
        )

        lane.z = max(lane.z, ground + 35.0)

        location = drift.mix(original, lane, weight)

        earth_target = (
            original
            + original_forward * curves[camera.FOCUS[0]][frame]
        )

        look = weight
        aim = earth_target

        new_rotation = unreal.MathLibrary.find_look_at_rotation(
            location, aim
        )

        yaw = rotation.yaw + (
            new_rotation.yaw - rotation.yaw + 180.0
        ) % 360.0 - 180.0

        for name, value in zip(
            camera.POSE,
            (location.x, location.y, location.z,
             rotation.roll, rotation.pitch, yaw)
        ):
            curves[name][frame] = value

        facing = unreal.MathLibrary.get_forward_vector(new_rotation)

        focus = unreal.MathLibrary.dot_vector_vector(
            facing, earth_target - location
        )

        if focus > 20:
            curves[camera.FOCUS[0]][frame] = drift.mix(
                curves[camera.FOCUS[0]][frame],
                focus,
                look
            )

    unreal.log(
        f"Flyby Point: {center:.2f}s / "
        f"distance={distance:.1f}cm / height={height:.1f}cm"
    )


def update_camera():
    _, director = context()

    if find_point() is None:
        raise RuntimeError("先に通過地点を作成してください。")

    values = {
        "seconds": director.get_editor_property("drift_feature_time"),
        "duration": 7.0,
        "distance": 180.0,
        "height": 60.0
    }

    if CONFIG.exists():
        values.update(json.loads(CONFIG.read_text(encoding="utf-8-sig")))

    dialog = SproutFlybyPointSettings()

    for name, value in values.items():
        dialog.set_editor_property(name, value)

    options = unreal.EditorDialogLibraryObjectDetailsViewOptions(
        allow_resizing=True,
        min_width=480,
        min_height=280,
        value_column_width_ratio=0.35
    )

    if not unreal.EditorDialog.show_object_details_view(
        "Flyby・カメラ通過地点の調整",
        dialog,
        options
    ):
        return

    settings = {
        name: dialog.get_editor_property(name)
        for name in values
    }

    if not all(math.isfinite(v) for v in settings.values()):
        raise RuntimeError("数値を確認してください。")

    changed, preserved = camera.rebake(
        lambda seq, actor, times, curves, exposure:
            adjust_curves(
                seq, actor, times, curves, exposure, settings
            )
    )

    CONFIG.write_text(
        json.dumps(settings, indent=2),
        encoding="utf-8"
    )

    camera.start_preview()


def register_menu():
    menus = unreal.ToolMenus.get()
    menu = menus.extend_menu("LevelEditor.MainMenu.Tools")

    entries = [
        (
            "PosterSprout.CreateFlybyPoint",
            "Flyby・通過地点を作成",
            "create_point"
        ),
        (
            "PosterSprout.UpdateFlybyPoint",
            "Flyby・通過地点からカメラを更新",
            "update_camera"
        )
    ]

    for name, label, command in entries:
        entry = unreal.ToolMenuEntry(
            name=name,
            type=unreal.MultiBlockType.MENU_ENTRY
        )

        entry.set_label(label)

        entry.set_string_command(
            unreal.ToolMenuStringCommandType.PYTHON,
            "",
            "import sprout_flyby_point; sprout_flyby_point." + command + "()"
        )

        menu.add_menu_entry("PosterSprout", entry)

    menus.refresh_all_widgets()

    unreal.log("Flyby Point menu registered.")


# --- MULTI FLYBY POINTS ---

MULTI_CONFIG = CONFIG.with_name("flyby_points.json")


def find_points():
    return sorted(
        [
            a for a in ACTORS.get_all_level_actors()
            if isinstance(a, unreal.TargetPoint)
            and (
                a.get_actor_label() == LABEL
                or a.get_actor_label().startswith(LABEL + "_")
            )
        ],
        key=lambda a: a.get_actor_label()
    )


def current_seconds(sequence):
    rate = sequence.get_display_rate()
    fps = rate.numerator / rate.denominator
    frame = camera.SEQUENCER.get_global_position().frame
    return (frame.frame_number.value + frame.sub_frame) / fps


def create_point():
    sequence, director = context()
    camera.SEQUENCER.pause()

    names = {p.get_actor_label() for p in find_points()}

    index = 1
    name = LABEL

    while name in names:
        index += 1
        name = f"{LABEL}_{index:02d}"

    seconds = current_seconds(sequence)

    location, rotation = director.get_camera_pose_at(seconds)
    forward = unreal.MathLibrary.get_forward_vector(rotation)

    position = location + forward * 600.0
    position.z = max(
        position.z,
        director.get_editor_property("ground_z") + 80.0
    )

    with unreal.ScopedEditorTransaction("Create Flyby Point"):
        point = ACTORS.spawn_actor_from_class(
            unreal.TargetPoint, position
        )

        if point is None:
            raise RuntimeError("通過地点を作成できませんでした。")

        point.set_actor_label(name)

    ACTORS.set_selected_level_actors([point])
    unreal.log("通過地点を追加: " + name)


def load_point_settings():
    if MULTI_CONFIG.exists():
        return json.loads(
            MULTI_CONFIG.read_text(encoding="utf-8-sig")
        )

    if CONFIG.exists():
        return {
            LABEL: json.loads(
                CONFIG.read_text(encoding="utf-8-sig")
            )
        }

    return {}


def update_camera():
    sequence, director = context()
    points = find_points()

    if not points:
        raise RuntimeError("先に通過地点を作成してください。")

    selected = [
        a for a in ACTORS.get_selected_level_actors()
        if a in points
    ]

    if len(selected) == 1:
        point = selected[0]
    elif len(points) == 1:
        point = points[0]
    else:
        raise RuntimeError(
            "Outlinerで編集したいFlyby Pointを1個選択してください。"
        )

    name = point.get_actor_label()
    settings = load_point_settings()

    safe_end = min(
        director.get_editor_property("cross_time"),
        director.get_editor_property("white_fade_start")
    ) - 0.6

    seconds = max(
        1.5,
        min(current_seconds(sequence), safe_end - 1.5)
    )

    values = {
        "seconds": seconds,
        "duration": 3.0,
        "distance": 180.0,
        "height": 60.0
    }

    values.update(settings.get(name, {}))

    dialog = SproutFlybyPointSettings()

    for key, value in values.items():
        dialog.set_editor_property(key, value)

    options = unreal.EditorDialogLibraryObjectDetailsViewOptions(
        allow_resizing=True,
        min_width=480,
        min_height=280,
        value_column_width_ratio=0.35
    )

    if not unreal.EditorDialog.show_object_details_view(
        "Flyby: " + name,
        dialog,
        options
    ):
        return

    settings[name] = {
        key: dialog.get_editor_property(key)
        for key in values
    }

    active = sorted(
        [
            (p, settings[p.get_actor_label()])
            for p in points
            if p.get_actor_label() in settings
        ],
        key=lambda item: item[1]["seconds"]
    )

    previous_end = 0.0
    previous_name = ""

    for p, s in active:
        if not all(math.isfinite(v) for v in s.values()):
            raise RuntimeError("設定値を確認してください。")

        start = s["seconds"] - s["duration"] / 2
        end = s["seconds"] + s["duration"] / 2

        if s["duration"] < 2 or start < 0 or end > safe_end:
            raise RuntimeError(
                p.get_actor_label()
                + ": 通過時刻・演出時間が範囲外です。"
            )

        if start < previous_end - 0.0001:
            raise RuntimeError(
                previous_name + " と "
                + p.get_actor_label()
                + " の演出区間が重なっています。"
                + "演出時間を短くしてください。"
            )

        previous_end = end
        previous_name = p.get_actor_label()

    def apply_all(seq, actor, times, curves, exposure):
        for p, s in active:
            adjust_curves(
                seq, actor, times, curves,
                exposure, s, point=p
            )

    camera.rebake(apply_all)

    MULTI_CONFIG.write_text(
        json.dumps(settings, indent=2),
        encoding="utf-8"
    )

    camera.start_preview()

    unreal.log(f"Flyby: {len(active)}地点を更新しました。")
