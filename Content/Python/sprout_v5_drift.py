"""Shot offsets for the editable SPROUT v5 Drift sequence."""

import json
import math
from pathlib import Path

import unreal

from sprout_v5_camera import FOCUS, LENS, POSE


DRIFT_FOLDER = "/Game/Sprout/V5/Drift"
DRIFT_LEVEL = DRIFT_FOLDER + "/L_Sprout_v5_Drift"
DRIFT_SEQUENCE = DRIFT_FOLDER + "/LS_Sprout_v5_Drift"
FLYBY_LEVEL = DRIFT_FOLDER + "/L_Sprout_v5_Drift_Flyby"
FLYBY_SEQUENCE = DRIFT_FOLDER + "/LS_Sprout_v5_Drift_Flyby"


def ease(value):
    t = max(0.0, min(1.0, value))
    return t**3 * (t * (6.0 * t - 15.0) + 10.0)


def mix(a, b, weight):
    return a + (b - a) * weight


def target_at(director, mesh_hint, seconds):
    """Resolve a spawned instance when baking, without saving transient component references."""
    if mesh_hint.startswith("@"):
        actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
        for actor in actors:
            if isinstance(actor, unreal.TargetPoint) and actor.get_actor_label() == mesh_hint[1:]:
                return actor.get_actor_label(), actor.get_actor_location(), 0.0
        return None
    original_location, original_rotation = director.get_camera_pose_at(seconds)
    forward = unreal.MathLibrary.get_forward_vector(original_rotation)
    director.set_timeline_seconds(seconds)
    candidates = []
    for component in director.get_components_by_class(unreal.StaticMeshComponent):
        if isinstance(component, unreal.InstancedStaticMeshComponent) or not component.get_editor_property("visible"):
            continue
        mesh = component.get_editor_property("static_mesh")
        if not mesh or "earth" in mesh.get_name().lower() or "plane" in mesh.get_name().lower():
            continue
        if mesh_hint and mesh_hint.lower() not in mesh.get_name().lower():
            continue
        center, _, radius = unreal.SystemLibrary.get_component_bounds(component)
        delta = center - original_location
        depth = unreal.MathLibrary.dot_vector_vector(forward, delta)
        if 100 < depth < 1900 and 18 < radius < 175:
            off_axis = (delta - forward * depth).length() / depth
            if off_axis < 0.95 and center.z > director.get_editor_property("ground_z"):
                candidates.append((off_axis + abs(depth - 850) / 3000, mesh.get_name(), center, radius))
    if not candidates:
        return None
    _, name, center, radius = min(candidates, key=lambda item: (item[0], item[1], item[2].x, item[2].y))
    return name, center, radius


def camera_settings():
    root = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    return json.loads((root / "Tools/Sprout/drift_v5_camera.json").read_text(encoding="utf-8-sig"))


def apply_flyby(sequence, director, times, curves, shot):
    rate = sequence.get_display_rate()
    fps = rate.numerator / rate.denominator
    center = float(shot["seconds"])
    if hasattr(director, "get_drift_feature_at") and director.get_editor_property("drift_motion"):
        center = director.get_editor_property("drift_feature_time")
    half = 0.5 * float(shot["duration"])
    safe_end = min(director.get_editor_property("cross_time"), director.get_editor_property("white_fade_start")) - 0.6
    if half < 1 or center - half < 0 or center + half > safe_end:
        raise RuntimeError("通過区間は2秒以上で、レンズを横切る演出より前に収めてください。")
    sample = times[round(center * fps)]
    hero = getattr(director, "get_drift_feature_at", None)
    anchor = hero(sample) if hero else None
    if isinstance(anchor, tuple):
        found, point = anchor
        anchor = point if found else None
    if anchor is None:
        target = target_at(director, shot.get("mesh", ""), sample)
        anchor = target[1] if target else None
    for frame in times:
        phase = (frame / fps - center) / half
        if abs(phase) >= 1:
            continue
        # Leave forward travel to the Director. These offsets describe one continuous lane.
        envelope = ease((1.0 - abs(phase)) / 0.62)
        location = unreal.Vector(*(curves[name][frame] for name in POSE[:3]))
        rotation = unreal.Rotator(pitch=curves[POSE[4]][frame], yaw=curves[POSE[5]][frame], roll=curves[POSE[3]][frame])
        forward = unreal.MathLibrary.get_forward_vector(rotation)
        right = unreal.MathLibrary.get_right_vector(rotation)
        aim = location + forward * 850.0
        location = location + (right * float(shot["lateral_cm"]) - unreal.Vector(0, 0, float(shot["lower_cm"]))) * envelope
        if anchor is not None:
            look = ease((1.0 - abs(phase + 0.12)) / 0.8) * ease((phase + 1.0) / 0.25)
            aim = mix(aim, anchor, 0.45 * look)
        new_rotation = unreal.MathLibrary.find_look_at_rotation(location, aim)
        yaw = rotation.yaw + (new_rotation.yaw - rotation.yaw + 180.0) % 360.0 - 180.0
        for name, value in zip(POSE, (location.x, location.y, location.z, rotation.roll, new_rotation.pitch, yaw)):
            curves[name][frame] = value
        if anchor is not None:
            facing = unreal.MathLibrary.get_forward_vector(new_rotation)
            distance = unreal.MathLibrary.dot_vector_vector(facing, anchor - location)
            if distance > 100:
                pull = ease(1.0 - abs(phase + 0.10) / 0.48)
                curves[FOCUS[0]][frame] = mix(curves[FOCUS[0]][frame], distance, pull)


def apply_camera_beats(sequence, director, times, curves, exposure_base, settings=None):
    if settings is None:
        settings = camera_settings()
    if "flyby" in settings and sequence.get_path_name().split(".")[0] == FLYBY_SEQUENCE:
        apply_flyby(sequence, director, times, curves, settings["flyby"])
        return
    rate = sequence.get_display_rate()
    fps = rate.numerator / rate.denominator
    ground = director.get_editor_property("ground_z")
    cross = director.get_editor_property("cross_time")
    safe_end = min(cross - 0.6, director.get_editor_property("white_fade_start") - 0.6)
    drift = max(0.0, float(settings["drift_cm"]))
    beats = []
    first_frame, last_frame = min(times), max(times)

    def director_time(display_seconds):
        frame = round(display_seconds * fps)
        return times[min(max(frame, first_frame), last_frame)]

    for beat in settings["beats"]:
        peak = float(beat["center_seconds"])
        half = 0.5 * float(beat["duration_seconds"])
        if half <= 0 or peak - half < first_frame / fps or director_time(peak + half) > safe_end:
            raise RuntimeError("カメラの寄り区間は開始からレンズ横切りの手前までに設定してください。")
        if beats and peak - half < beats[-1][0] + beats[-1][1]:
            raise RuntimeError("カメラの寄り区間は時刻順に並べ、重ねずに設定してください。")
        seconds = director_time(peak)
        target = target_at(director, beat["mesh"], seconds)
        if not target and beat["mesh"]:
            unreal.log_warning(f'{peak:g}秒の {beat["mesh"]} が見つかりません。近くのオブジェクトを探します。')
            target = target_at(director, "", seconds)
        if not target:
            unreal.log_warning(f"{peak:g}秒に寄れるオブジェクトがないため、Directorのカメラを使います。")
            continue
        name, anchor, radius = target
        base_location, _ = director.get_camera_pose_at(seconds)
        delta = base_location - anchor
        angle = math.atan2(delta.y, delta.x) + math.radians(float(beat["side_degrees"]))
        distance = max(float(beat["distance_cm"]), 1.6 * radius)
        height = max(45.0, float(beat["height_cm"]))
        pass_offset = float(beat.get("pass_offset_cm", 0))
        focal = float(beat["focal_mm"])
        aperture = float(beat["f_stop"])
        if not (12 <= focal <= 65 and 1.4 <= aperture <= 8):
            raise RuntimeError("焦点距離は12〜65 mm、絞りはf/1.4〜8の範囲で設定してください。")
        beats.append((peak, half, anchor, angle, distance, height, pass_offset, focal, aperture))
        unreal.log(f"SPROUT Drift: {peak:g}s {name}, {distance:.0f} cm, height {height:.0f} cm")

    focal_curve = curves[LENS[0]]
    base_focal = dict(focal_curve)
    focal_curve.clear()
    last_focal = None
    for frame, seconds in times.items():
        display_time = frame / fps
        focal, _ = director.get_lens_at(seconds)
        original_focal = focal
        aperture = curves[FOCUS[1]][frame]
        original = unreal.Vector(*(curves[name][frame] for name in POSE[:3]))
        rotation = unreal.Rotator(
            pitch=curves[POSE[4]][frame], yaw=curves[POSE[5]][frame], roll=curves[POSE[3]][frame]
        )
        forward = unreal.MathLibrary.get_forward_vector(rotation)
        right = unreal.MathLibrary.get_right_vector(rotation)
        focus = original + forward * curves[FOCUS[0]][frame]
        location = original
        # The original pose resumes before the foreground wipe, which is tied to CameraPose in the Director.
        drift_weight = ease((display_time - 1.4) / 1.6) * ease((safe_end - seconds) / 2.1)
        location = original + (
            right * (drift * math.sin(1.35 * display_time))
            + unreal.Vector(0, 0, 0.38 * drift * math.sin(1.1 * display_time + 0.6))
        ) * drift_weight
        aim = focus
        for peak, half, anchor, angle, distance, height, pass_offset, close_focal, close_fstop in beats:
            phase = (display_time - peak) / half
            if abs(phase) >= 1:
                continue
            # Quintic approach and release have zero first and second derivatives at both ends.
            weight = ease(1.0 - abs(phase))
            sweep = angle + math.radians(11.0 * phase)
            approach = unreal.Vector(
                anchor.x + distance * math.cos(sweep),
                anchor.y + distance * math.sin(sweep),
                ground + height + 14.0 * phase,
            )
            location = mix(location, approach, weight)
            location += right * (4.0 * weight * (1.0 - weight) * pass_offset)
            aim = mix(aim, anchor, weight)
            focus_weight = ease(1.0 - abs(phase + 0.08)) * ease((phase + 1.0) / 0.2)
            focus = mix(focus, anchor, focus_weight)
            focal = mix(focal, close_focal, weight)
            aperture = mix(aperture, close_fstop, weight)
            break
        if drift_weight or location != original:
            new_rotation = unreal.MathLibrary.find_look_at_rotation(location, aim)
            yaw = rotation.yaw + (new_rotation.yaw - rotation.yaw + 180.0) % 360.0 - 180.0
            pose = (location.x, location.y, location.z, rotation.roll, new_rotation.pitch, yaw)
            for name, value in zip(POSE, pose):
                curves[name][frame] = value
            facing = unreal.MathLibrary.get_forward_vector(new_rotation)
            curves[FOCUS[0]][frame] = max(20.0, unreal.MathLibrary.dot_vector_vector(focus - location, facing))
            curves[FOCUS[1]][frame] = aperture
            curves[FOCUS[2]][frame] = exposure_base + 2.0 * math.log2(aperture)
        focal = round(focal, 4) if focal != original_focal else focal
        if focal != last_focal or frame in base_focal:
            focal_curve[frame] = focal
            last_focal = focal
