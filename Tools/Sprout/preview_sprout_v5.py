"""Run from the UE editor Python console with the v5 sequence open."""

import unreal


SEQUENCER = unreal.LevelSequenceEditorBlueprintLibrary


def start():
    sequence = SEQUENCER.get_current_level_sequence()
    if not sequence:
        raise RuntimeError("Open LS_Sprout_v5 or LS_Sprout_v5_End in Sequencer first.")

    targets = []
    for binding in sequence.get_bindings():
        for track in binding.get_tracks():
            if isinstance(track, unreal.MovieSceneFloatTrack) and track.get_property_path() == "TimelineSeconds":
                directors = [
                    actor for actor in SEQUENCER.get_bound_objects(sequence.get_binding_id(binding))
                    if isinstance(actor, unreal.SproutRollDirector)
                ]
                targets.extend((director, track) for director in directors)

    if len(targets) != 1:
        raise RuntimeError("Open the matching v5 level and check the Director binding.")
    director, track = targets[0]
    if director.get_editor_property("use_preview_time"):
        raise RuntimeError("Turn off Use Preview Time on the Director for Sequencer playback.")

    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    queue = unreal.get_editor_subsystem(unreal.MoviePipelineQueueSubsystem)
    display_rate = sequence.get_display_rate()

    def stop():
        unreal.unregister_slate_post_tick_callback(handle)
        del unreal._sprout_v5_preview_stop

    def sync(_delta_seconds):
        if SEQUENCER.get_current_level_sequence() != sequence or not all(
            unreal.SystemLibrary.is_valid(obj) for obj in (director, track)
        ):
            stop()
            return
        if queue.is_rendering() or editor.get_game_world() or director.get_editor_property("use_preview_time"):
            return

        position = SEQUENCER.get_global_position().frame
        frame = position.frame_number.value
        for section in track.get_sections():
            if not section.is_active():
                continue
            if section.has_start_frame() and frame < section.get_start_frame():
                continue
            if section.has_end_frame() and frame >= section.get_end_frame():
                continue
            channel = section.get_all_channels()[0]
            values = channel.evaluate_keys(sequence.make_range(frame, 2), display_rate)
            if values:
                seconds = values[0]
                if len(values) > 1:
                    seconds += (values[1] - values[0]) * position.sub_frame
                # Python invokes the existing setter with UE's editor script execution guard.
                if abs(director.get_editor_property("timeline_seconds") - seconds) > 1e-5:
                    director.set_timeline_seconds(seconds)
            break

    previous = getattr(unreal, "_sprout_v5_preview_stop", None)
    if previous:
        previous()
    handle = unreal.register_slate_post_tick_callback(sync)
    unreal._sprout_v5_preview_stop = stop
    unreal.log("SPROUT v5: Director preview sync enabled. Close Sequencer to stop it.")


start()
