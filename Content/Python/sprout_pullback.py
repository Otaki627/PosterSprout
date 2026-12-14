import json
import math
from pathlib import Path

import unreal
import sprout_v5_camera as camera
import sprout_v5_drift as drift
import sprout_flyby_point as flyby

CONFIG = Path(__file__).resolve().parents[2] / "Tools/Sprout/pullback.json"

def smooth(x):
    x = max(0.0, min(1.0, x))
    return x * x * (3.0 - 2.0 * x)

def apply(start=None, end=None, multiplier=None):
    values = {"start": 12.0, "end": 19.5, "multiplier": 1.8}

    if CONFIG.exists():
        values.update(json.loads(CONFIG.read_text(encoding="utf-8")))

    for k, v in (
        ("start", start),
        ("end", end),
        ("multiplier", multiplier),
    ):
        if v is not None:
            values[k] = float(v)

    start = values["start"]
    end = values["end"]
    multiplier = values["multiplier"]

    if not all(math.isfinite(v) for v in (start, end, multiplier)):
        raise RuntimeError("Invalid settings")

    if end <= start or multiplier < 1.0:
        raise RuntimeError("Invalid start, end or multiplier")

    sequence = camera.SEQUENCER.get_current_level_sequence()

    if not sequence or sequence.get_path_name().split(".")[0] != drift.FLYBY_SEQUENCE:
        raise RuntimeError("Open LS_Sprout_v5_Drift_Flyby")

    actors = {
        a.get_actor_label(): a
        for a in unreal.get_editor_subsystem(
            unreal.EditorActorSubsystem
        ).get_all_level_actors()
        if isinstance(a, unreal.TargetPoint)
    }

    points = []

    for name, raw in flyby.load_point_settings().items():
        if not raw.get("enabled", True):
            continue

        if name not in actors:
            raise RuntimeError("Missing point: " + name)

        settings = {
            k: float(raw[k])
            for k in ("seconds", "duration", "distance", "height")
        }

        if settings["duration"] <= 0:
            raise RuntimeError("Invalid duration: " + name)

        points.append((actors[name], settings))

    if not points:
        raise RuntimeError("No saved Flyby settings")

    points.sort(key=lambda p: p[1]["seconds"])

    def adjust(sequence, director, times, curves, exposure):
        fade_end = director.get_editor_property("white_fade_end")
        poster_cut = director.get_editor_property("poster_cut_time")

        if end >= fade_end:
            raise RuntimeError("Pullback must finish before white fade end")

        for point, settings in points:
            flyby.adjust_curves(
                sequence, director, times, curves,
                exposure, settings, point=point
            )

            center = settings["seconds"]
            half = settings["duration"] * 0.5

            unreal.log_warning(
                f'{point.get_actor_label()}: '
                f'{center-half:.2f}s - {center+half:.2f}s '
                f'(center: {center:.2f}s)'
            )

        for frame, t in times.items():
            if t <= start or t >= poster_cut:
                continue

            weight = smooth((t - start) / (end - start))

            if t > fade_end:
                weight *= 1.0 - smooth(
                    (t - fade_end) / max(0.01, poster_cut - fade_end)
                )

            protection = 0.0

            for _, settings in points:
                half = settings["duration"] * 0.5
                distance = abs(t - settings["seconds"])
                protection = max(
                    protection,
                    drift.ease(max(0.0, 1.0 - distance / half))
                )

            weight *= 1.0 - protection

            pitch = math.radians(curves[camera.POSE[4]][frame])
            yaw = math.radians(curves[camera.POSE[5]][frame])

            forward = (
                math.cos(pitch) * math.cos(yaw),
                math.cos(pitch) * math.sin(yaw),
                math.sin(pitch)
            )

            focus = curves[camera.FOCUS[0]][frame]
            cross = director.get_editor_property("cross_time")
            reference_distance, _ = director.get_focus_at(
                min(t, cross - 0.1)
            )
            retreat = reference_distance * (multiplier - 1.0) * weight

            for axis, direction in zip(camera.POSE[:3], forward):
                curves[axis][frame] -= direction * retreat

            cross = director.get_editor_property("cross_time")
            cross_weight = smooth(
                (t - (cross - 0.05)) / 0.30
            )
            curves[camera.FOCUS[0]][frame] += retreat * (1.0 - cross_weight)

    result = camera.rebake(adjust)

    CONFIG.parent.mkdir(parents=True, exist_ok=True)
    CONFIG.write_text(
        json.dumps(values, indent=2),
        encoding="utf-8"
    )

    unreal.log_warning(
        f'Pullback: {start}s - {end}s, x{multiplier}'
    )

    camera.start_preview()
    return result

