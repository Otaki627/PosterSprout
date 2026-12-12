"""Japanese camera controls for the existing Drift flyby profile."""

from pathlib import Path
import json
import math

import unreal
import sprout_v5_camera as camera
import sprout_v5_drift as drift


@unreal.uclass()
class SproutDriftCameraSettings(unreal.Object):
    seconds = unreal.uproperty(float, meta={"DisplayName": "そばを通る時刻（秒）", "Category": "カメラ"})
    duration = unreal.uproperty(float, meta={"DisplayName": "通過区間の長さ（秒）", "Category": "カメラ"})
    lateral_cm = unreal.uproperty(float, meta={"DisplayName": "横にずらす幅（cm）", "Category": "カメラ"})
    lower_cm = unreal.uproperty(float, meta={"DisplayName": "カメラを下げる高さ（cm）", "Category": "カメラ"})


def edit_camera():
    sequence = camera.SEQUENCER.get_current_level_sequence()
    if not sequence or sequence.get_path_name().split(".")[0] != drift.FLYBY_SEQUENCE:
        unreal.log_warning("Drift_Flybyのレベルとシーケンスを開いてください。")
        return
    director, _, _, _ = camera.resolve_bindings(sequence)
    settings = drift.camera_settings()
    shot = settings["flyby"]
    fields = ("seconds", "duration", "lateral_cm", "lower_cm")
    dialog = SproutDriftCameraSettings()
    native_time = hasattr(director, "get_drift_feature_at")
    for name in fields:
        value = director.get_editor_property("drift_feature_time") if name == "seconds" and native_time else shot[name]
        dialog.set_editor_property(name, value)
    options = unreal.EditorDialogLibraryObjectDetailsViewOptions(
        allow_resizing=True, min_width=460, min_height=250, value_column_width_ratio=0.35
    )
    if not unreal.EditorDialog.show_object_details_view("Drift・カメラ調整", dialog, options):
        return
    proposed = dict(shot, **{name: dialog.get_editor_property(name) for name in fields})
    if not all(math.isfinite(proposed[name]) for name in fields):
        raise RuntimeError("カメラの値は有限の数値で入力してください。")
    if native_time:
        old = director.get_editor_property("drift_feature_time")
        director.set_editor_property("drift_feature_time", proposed["seconds"])
    try:
        camera.rebake(lambda seq, actor, times, curves, _: drift.apply_flyby(seq, actor, times, curves, proposed))
    except Exception:
        if native_time:
            director.set_editor_property("drift_feature_time", old)
        raise
    root = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    path = root / "Tools/Sprout/drift_v5_camera.json"
    settings["flyby"] = proposed
    temporary = path.with_suffix(".tmp")
    temporary.write_text(json.dumps(settings, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)
    camera.start_preview()
