"""SPROUT v5 camera curves shared by initial setup and the editor rebake."""

import base64
import gzip
import hashlib
import json
import math
from pathlib import Path
import runpy
import zlib

import unreal


SEQUENCER = unreal.LevelSequenceEditorBlueprintLibrary
ASSETS = unreal.EditorAssetLibrary
TAG = "SproutV5GeneratedCameraV1"
LEGACY = Path(__file__).with_name("sprout_v5_camera_draft10.json.gz")
LINEAR = unreal.MovieSceneKeyInterpolation.LINEAR
CONSTANT = unreal.MovieSceneKeyInterpolation.CONSTANT
TICKS = unreal.MovieSceneTimeUnit.TICK_RESOLUTION
POSE = ("Location.X", "Location.Y", "Location.Z", "Rotation.X", "Rotation.Y", "Rotation.Z")
LENS = ("CurrentFocalLength", "Filmback.SensorVerticalOffset")
FOCUS = ("FocusSettings.ManualFocusDistance", "CurrentAperture", "PostProcessSettings.AutoExposureBias")
FLOAT_TRACKS = dict(zip(LENS + FOCUS, (
    "Current Focal Length", "Sensor Vertical Offset", "Manual Focus Distance (Focus Distance)",
    "Current Aperture", "Exposure Compensation",
)))
EXPOSURE_LIFT = 0.35


def add_key(channel, frame, value, interpolation):
    return channel.add_key(
        unreal.FrameNumber(frame), float(value), 0.0, unreal.MovieSceneTimeUnit.DISPLAY_RATE, interpolation
    )


def camera_curves(director, times, exposure_base):
    curves = {name: {} for name in POSE + LENS + FOCUS}
    previous_yaw = None
    previous_lens = None
    for frame, seconds in times.items():
        location, rotation = director.get_camera_pose_at(seconds)
        yaw = rotation.yaw
        if previous_yaw is not None:
            while yaw - previous_yaw > 180.0:
                yaw -= 360.0
            while yaw - previous_yaw < -180.0:
                yaw += 360.0
        previous_yaw = yaw
        for name, value in zip(POSE, (location.x, location.y, location.z, rotation.roll, rotation.pitch, yaw)):
            curves[name][frame] = value

        lens = director.get_lens_at(seconds)
        if lens != previous_lens:
            for name, value in zip(LENS, lens):
                curves[name][frame] = value
            previous_lens = lens

        distance, aperture = director.get_focus_at(seconds)
        exposure = exposure_base + 2.0 * math.log2(aperture)
        for name, value in zip(FOCUS, (distance, aperture, exposure)):
            curves[name][frame] = value
    return curves


def camera_channels(camera_binding, component_binding):
    """Yield the stable section identity and the logical name of each camera channel."""
    for binding in (camera_binding, component_binding):
        for track in binding.get_tracks():
            transform = binding == camera_binding and isinstance(track, unreal.MovieScene3DTransformTrack)
            path = str(track.get_property_path()) if isinstance(track, unreal.MovieSceneFloatTrack) else ""
            if not transform and (binding != component_binding or path not in FLOAT_TRACKS):
                continue
            for section in track.get_sections():
                for channel in section.get_all_channels():
                    name = channel.get_name().rsplit("_", 1)[0] if transform else path
                    if name not in POSE + LENS + FOCUS:
                        continue
                    identity = "/".join((binding.get_id().to_string(), track.get_name(), section.get_name(), name))
                    yield identity, name, section, channel


def signature(key):
    # Generated keys are linear or constant. Changing interpolation also relinquishes ownership.
    return [key.get_value(), str(key.get_interpolation_mode())]


def channel_keys(channel):
    return {str(key.get_time(TICKS).frame_number.value): key for key in channel.get_keys()}


def key_signatures(keys):
    return {tick: signature(key) for tick, key in keys.items()}


def snapshot(channels, exposure_base):
    return {
        "exposure_base": exposure_base,
        "keys": {identity: key_signatures(channel_keys(channel)) for identity, _, _, channel in channels},
    }


def encoded(data):
    serialized = json.dumps(data, separators=(",", ":"), sort_keys=True).encode("utf-8")
    return base64.b64encode(zlib.compress(serialized)).decode("ascii")


def save_state(sequence, state):
    ASSETS.set_metadata_tag(sequence, TAG, encoded(state))


def load_state(sequence):
    metadata = ASSETS.get_metadata_tag(sequence, TAG)
    if metadata:
        return json.loads(zlib.decompress(base64.b64decode(metadata)))
    with gzip.open(LEGACY, "rt", encoding="utf-8") as stream:
        return {"current": json.load(stream)}


def bake_initial(sequence, camera_binding, component_binding, director, camera, fps, frames):
    """Create the existing initial track layout, and record the generated keys."""
    transform = camera_binding.add_track(unreal.MovieScene3DTransformTrack).add_section()
    transform.set_range(0, frames)
    for channel in transform.get_all_channels():
        if channel.get_name().startswith("Scale."):
            add_key(channel, 0, 1.0, LINEAR)
    for path, label in FLOAT_TRACKS.items():
        track = component_binding.add_track(unreal.MovieSceneFloatTrack)
        track.set_property_name_and_path(label, path)
        track.add_section().set_range(0, frames)

    component = camera.get_cine_camera_component()
    bias = component.get_editor_property("post_process_settings").auto_exposure_bias
    exposure_base = bias + EXPOSURE_LIFT - 2.0 * math.log2(max(0.5, component.current_aperture))
    channels = list(camera_channels(camera_binding, component_binding))
    curves = camera_curves(director, {frame: frame / fps for frame in range(frames + 1)}, exposure_base)
    for _, name, _, channel in channels:
        for frame, value in curves[name].items():
            add_key(channel, frame, value, CONSTANT if name in LENS else LINEAR)
    save_state(sequence, {"current": snapshot(channels, exposure_base)})


def resolve_bindings(sequence):
    bindings = [(b, SEQUENCER.get_bound_objects(sequence.get_binding_id(b))) for b in sequence.get_bindings()]
    directors = []
    for binding, objects in bindings:
        for track in binding.get_tracks():
            if not isinstance(track, unreal.MovieSceneFloatTrack) or track.get_property_path() != "TimelineSeconds":
                continue
            directors.extend((actor, track) for actor in objects if isinstance(actor, unreal.SproutRollDirector))
    if len(directors) != 1:
        raise RuntimeError("本編レベルを開き、TimelineSeconds の Director バインディングを確認してください。")
    director, time_track = directors[0]
    camera = director.get_editor_property("overlay_camera")
    if not camera or director.get_editor_property("post_process_source"):
        raise RuntimeError("本編の SproutCam_v5 を使うシーケンスを開いてください。")
    component = camera.get_cine_camera_component()
    camera_bindings = [binding for binding, objects in bindings if camera in objects]
    component_bindings = [binding for binding, objects in bindings if component in objects]
    if len(camera_bindings) != 1 or len(component_bindings) != 1:
        raise RuntimeError("本編カメラと CameraComponent のバインディングを確認してください。")
    return director, time_track, camera_bindings[0], component_bindings[0]


def sample_times(sequence, track, start, end):
    sections = [section for section in track.get_sections() if section.is_active()]
    if (
        len(sections) != 1
        or not sections[0].has_start_frame()
        or not sections[0].has_end_frame()
        or sections[0].get_start_frame() > start
        or sections[0].get_end_frame() < end
    ):
        raise RuntimeError("ベイク範囲を覆う有効な TimelineSeconds セクションが1つ必要です。")
    time_range = sequence.make_range(start, end - start + 1)
    values = sections[0].get_all_channels()[0].evaluate_keys(time_range, sequence.get_display_rate())
    if len(values) != end - start + 1:
        raise RuntimeError("TimelineSeconds のサンプルを取得できませんでした。")
    return dict(zip(range(start, end + 1), values))


def digest(snapshots):
    return hashlib.sha256(json.dumps(snapshots, sort_keys=True).encode("utf-8")).hexdigest()


def close_enough(value, previous):
    return math.isclose(value, previous, rel_tol=1e-7, abs_tol=1e-7)


def rebake(curve_adjuster=None):
    """Update managed camera keys on the open sequence. Leave saving to the editor."""
    sequence = SEQUENCER.get_current_level_sequence()
    if not sequence or sequence != SEQUENCER.get_focused_level_sequence():
        raise RuntimeError("本編の Level Sequence を開いてください。")
    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    queue = unreal.get_editor_subsystem(unreal.MoviePipelineQueueSubsystem)
    if editor.get_game_world() or queue.is_rendering() or sequence.is_read_only():
        raise RuntimeError("PIE・MRQ を停止し、書き込み可能なシーケンスを開いてください。")

    director, time_track, camera, component = resolve_bindings(sequence)
    if director.get_editor_property("use_preview_time"):
        raise RuntimeError("Director の Use Preview Time をオフにしてから実行してください。")
    channels = list(camera_channels(camera, component))
    state = load_state(sequence)
    prior = state["current"]
    # Package metadata itself is not transactional. An exact match restores ownership after Undo.
    found = {
        identity: (name, section, channel, channel_keys(channel))
        for identity, name, section, channel in channels if identity in prior["keys"]
    }
    if not found:
        raise RuntimeError("このシーケンスに登録済みの自動生成カメラキーが見つかりません。")
    before = {identity: key_signatures(keys) for identity, (_, _, _, keys) in found.items()}
    before_digest = digest(before)
    previous_bake = state.get("undo", {})
    if previous_bake.get("digest") == before_digest:
        prior = previous_bake["previous"]

    sections = list({section for _, section, _, _ in found.values()})
    start = min(section.get_start_frame() for section in sections)
    end = max(section.get_end_frame() for section in sections)
    times = sample_times(sequence, time_track, start, end)
    rate = sequence.get_display_rate()
    tick_rate = sequence.get_tick_resolution()
    ticks_per_frame = tick_rate.numerator * rate.denominator / (tick_rate.denominator * rate.numerator)
    director.rebuild_plan()
    curves = camera_curves(director, times, prior["exposure_base"])
    if curve_adjuster:
        curve_adjuster(sequence, director, times, curves, prior["exposure_base"])

    edits = []
    preserved = 0
    next_keys = dict(prior["keys"])
    for identity, (name, section, channel, keys) in found.items():
        if section.is_locked() or not section.is_active():
            continue
        previous = prior["keys"][identity]
        existing = before[identity]
        owned = {tick: key for tick, key in keys.items() if tick in previous and existing[tick] == previous[tick]}
        samples = {
            str(round(frame * ticks_per_frame)): (frame, value)
            for frame, value in curves[name].items()
            if section.get_start_frame() <= frame <= section.get_end_frame()
        }
        preserved += len(keys) - len(owned)
        if name in LENS:
            # Sparse lens keys encode cuts. Preserve the whole lens curve if an artist adjusted its shape.
            if existing != previous:
                preserved += len(owned)
                next_keys[identity] = {}
                continue
            if samples.keys() != owned.keys():
                edits.append((identity, section, channel, owned, samples, True))
                continue
        updates = {
            tick: sample for tick, sample in samples.items()
            if tick in owned and not close_enough(sample[1], existing[tick][0])
        }
        next_keys[identity] = {tick: existing[tick] for tick in owned}
        if updates:
            edits.append((identity, section, channel, owned, updates, False))

    SEQUENCER.pause()
    if edits:
        with unreal.ScopedEditorTransaction("SPROUT v5: Rebake camera keys"):
            for identity, section, channel, owned, samples, replace_sparse in edits:
                section.modify()
                if replace_sparse:
                    for key in owned.values():
                        channel.remove_key(key)
                    next_keys[identity] = {
                        tick: signature(add_key(channel, frame, value, CONSTANT))
                        for tick, (frame, value) in samples.items()
                    }
                else:
                    for tick, (_, value) in samples.items():
                        owned[tick].set_value(value)
                        next_keys[identity][tick] = signature(owned[tick])
            save_state(sequence, {
                "current": dict(prior, keys=next_keys),
                "undo": {"digest": before_digest, "previous": prior},
            })
        SEQUENCER.refresh_current_level_sequence()
    SEQUENCER.force_update()
    position = SEQUENCER.get_global_position()
    director.set_timeline_seconds(times.get(position.frame.frame_number.value, position.time))
    changed = sum(len(samples) for _, _, _, _, samples, _ in edits)
    unreal.log(f"SPROUT v5: 自動生成カメラキー {changed} 個を更新。保持対象のキー {preserved} 個。")
    return changed, preserved


def rebake_and_preview():
    from sprout_v5_drift import DRIFT_SEQUENCE, FLYBY_SEQUENCE, apply_camera_beats

    sequence = SEQUENCER.get_current_level_sequence()
    use_drift = sequence and sequence.get_path_name().split(".")[0] in (DRIFT_SEQUENCE, FLYBY_SEQUENCE)
    rebake(apply_camera_beats if use_drift else None)
    start_preview()


def start_preview():
    root = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    runpy.run_path(str(root / "Tools" / "Sprout" / "preview_sprout_v5.py"))
