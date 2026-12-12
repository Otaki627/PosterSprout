# -*- coding: utf-8 -*-
# SPROUT floor: verification in a real (offscreen) editor so shaders and the texture really build. Saves nothing.
# 確認専用（保存しない）。オフスクリーンのエディタでシェーダーとテクスチャを実際にビルドして確認する。
# Run: UnrealEditor.exe <uproject> /Engine/Maps/Entry -ExecutePythonScript="<this>" -unattended -RenderOffscreen -nosplash
import unreal, json, time
mel = unreal.MaterialEditingLibrary
T0 = time.time()
S = {"done": False, "listed": 0}
def log(*a): unreal.log_warning("[SPROUT_VERIFY] " + " ".join(str(x) for x in a))
tex = unreal.load_asset("/Game/Sprout/Textures/T_SproutRainbowDist")
mats = {"new": unreal.load_asset("/Game/Sprout/Materials/M_SproutRainbowFloor"),
        "new_mi": unreal.load_asset("/Game/Sprout/Materials/MI_SproutRainbowFloor"),
        "src": unreal.load_asset("/Game/Artwork/Tex/Bitworld3_Mat")}
def stats(m):
    st = mel.get_statistics(m)
    return {p: st.get_editor_property(p) for p in ["num_vertex_shader_instructions", "num_pixel_shader_instructions", "num_samplers", "num_pixel_texture_samples"]}
def tick(dt):
    t = time.time() - T0
    if S["done"]:
        return
    if t > 8 and S["listed"] == 0:
        S["listed"] = 1
        for k, m in mats.items():
            try:
                log("STATS", k, json.dumps(stats(m)))
            except Exception as e:
                log("STATS_ERR", k, e)
        unreal.SystemLibrary.execute_console_command(None, "ListTextures")
    if t > 25:
        unreal.SystemLibrary.execute_console_command(None, "ListTextures")
        for k, m in mats.items():
            try:
                log("STATS2", k, json.dumps(stats(m)))
            except Exception as e:
                log("STATS_ERR", k, e)
        S["done"] = True
        unreal.unregister_slate_post_tick_callback(H)
        unreal.SystemLibrary.quit_editor()
H = unreal.register_slate_post_tick_callback(tick)
log("registered")
