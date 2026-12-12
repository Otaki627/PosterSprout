"""Initialize the v5 Drift sequence and tune its level after saving a separate copy of the original map."""

import unreal

from sprout_v5_camera import (
    ASSETS, LINEAR, SEQUENCER, add_key, camera_channels, channel_keys,
    key_signatures, load_state, rebake, resolve_bindings, sample_times, save_state,
)
from sprout_v5_drift import DRIFT_LEVEL, DRIFT_SEQUENCE, apply_camera_beats


SOURCE = "/Game/Sprout/V5/"
TIMING = (
    (0, 0.0), (30, 1.0), (105, 3.73), (180, 5.77), (255, 8.74),
    (330, 10.78), (420, 14.24), (493, 16.28), (588, 19.6), (630, 21.0), (900, 30.0),
)


def create():
    if not ASSETS.does_asset_exist(DRIFT_LEVEL):
        raise RuntimeError("???????? L_Sprout_v5_Drift ??????????????")
    if ASSETS.does_asset_exist(DRIFT_SEQUENCE):
        raise RuntimeError("Drift????????????????Drift???????????????")
    sequence = ASSETS.duplicate_asset(SOURCE + "LS_Sprout_v5", DRIFT_SEQUENCE)
    if not sequence:
        raise RuntimeError("Drift??????????????????")
    editor = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not editor.load_level(DRIFT_LEVEL):
        raise RuntimeError("Driftレベルを開けませんでした。")
    SEQUENCER.open_level_sequence(sequence)
    unreal.get_editor_subsystem(unreal.LevelSequenceEditorSubsystem).fix_actor_references()
    director, timing, camera, component = resolve_bindings(sequence)
    # Fix Actor References can replace the binding GUIDs on the duplicate.
    source_state = load_state(ASSETS.load_asset(SOURCE + "LS_Sprout_v5"))["current"]
    copied_channels = {}
    for identity, name, _, channel in camera_channels(camera, component):
        keys = key_signatures(channel_keys(channel))
        matches = [
            original for original_id, original in source_state["keys"].items()
            if original_id.rsplit("/", 1)[-1] == name
            and any(keys.get(tick) == value for tick, value in original.items())
        ]
        if len(matches) == 1:
            if name in copied_channels:
                raise RuntimeError(f"Driftの生成チャンネル {name} を一意に識別できません。")
            copied_channels[name] = (identity, matches[0])
    if len(copied_channels) != len(source_state["keys"]):
        raise RuntimeError("複製元の生成カメラキーを照合できません。")
    save_state(sequence, {"current": dict(source_state, keys=dict(copied_channels.values()))})
    settings = {
        "path_s_deg": 74.0,
        "path_wiggle_deg": 3.8,
        "path_wiggle_cm": 2150.0,
        "path_zigzag": 0.0,
        "bounces": [unreal.Vector2D(4.95, 12.0), unreal.Vector2D(10.35, 10.0)],
        "bounce_min": 8.0,
        "bounce_gravity": 165.0,
        "soft_squash": 0.36,
        "soft_stretch": 0.19,
        "rain_speed": unreal.Vector2D(39.0, 117.0),
        "rain_settle": 1.48,
        "rain_pop_delay": 0.20,
    }
    for name, value in settings.items():
        director.set_editor_property(name, value)
    section = timing.get_sections()[0]
    channel = section.get_all_channels()[0]
    for key in channel.get_keys():
        channel.remove_key(key)
    for frame, seconds in TIMING:
        interpolation = unreal.MovieSceneKeyInterpolation.AUTO if 0 < frame < 588 else LINEAR
        add_key(channel, frame, seconds, interpolation)
    samples = list(sample_times(sequence, timing, 0, 900).values())
    slopes = [30 * (b - a) for a, b in zip(samples, samples[1:])]
    unreal.log(f"SPROUT Drift: TimelineSeconds slope {min(slopes):.3f} to {max(slopes):.3f}")
    if min(slopes) < 0.55 or max(slopes) > 1.45:
        raise RuntimeError("時間カーブが想定より大きく変化しています。")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in actors.get_all_level_actors():
        if isinstance(actor, unreal.LevelSequenceActor) and actor.get_sequence():
            actor.set_sequence(sequence)
    SEQUENCER.set_global_position(unreal.MovieSceneSequencePlaybackParams(frame=unreal.FrameTime(unreal.FrameNumber(0))))
    rebake(apply_camera_beats)
    if not ASSETS.save_loaded_asset(sequence, only_if_is_dirty=False) or not editor.save_current_level():
        raise RuntimeError("Driftのレベルまたはシーケンスを保存できませんでした。")
    unreal.log("SPROUT Drift: レベルとシーケンスを作成しました。")


create()
