"""Register the SPROUT camera action in the UE editor Tools menu."""

from pathlib import Path
import sys

import unreal

menus = unreal.ToolMenus.get()
if menus:
    module_dir = str(Path(__file__).resolve().parent)
    if module_dir not in sys.path:
        sys.path.insert(0, module_dir)
    menu = menus.extend_menu("LevelEditor.MainMenu.Tools")
    entry = unreal.ToolMenuEntry(name="PosterSprout.RebakeV5Camera", type=unreal.MultiBlockType.MENU_ENTRY)
    entry.set_label("SPROUT v5 カメラキーを更新")
    entry.set_tool_tip("開いている本編のシーケンスで、自動生成カメラキーを更新する。")
    entry.set_string_command(
        unreal.ToolMenuStringCommandType.PYTHON, "", "import sprout_v5_camera; sprout_v5_camera.rebake_and_preview()"
    )
    menu.add_menu_entry("PosterSprout", entry)
    drift_entry = unreal.ToolMenuEntry(name="PosterSprout.DriftCameraSettings", type=unreal.MultiBlockType.MENU_ENTRY)
    drift_entry.set_label("Drift・カメラ調整")
    drift_entry.set_tool_tip("Driftのカメラの高さ、横位置、通過する時刻を調整する。")
    drift_entry.set_string_command(
        unreal.ToolMenuStringCommandType.PYTHON, "", "import sprout_v5_drift_ui; sprout_v5_drift_ui.edit_camera()"
    )
    menu.add_menu_entry("PosterSprout", drift_entry)
    menus.refresh_all_widgets()

import sprout_flyby_point; sprout_flyby_point.register_menu()
