# -*- coding: utf-8 -*-
# =============================================================================
# check_sprout_materials_compile.py
# 日本語: /Game/Sprout/Materials のマテリアルが本当にシェーダーとしてコンパイルできるか確認するだけのスクリプト
#         (保存はしません)。-nullrhi では GPU シェーダーが作られないので、下のように
#         -AllowCommandletRendering -RenderOffscreen を付けて実行します。結果は JSON に書き出します。
# English: Verification only (saves nothing). Forces a shader compile of the Sprout materials and writes
#   instruction counts to JSON (env SPROUT_CHECK_OUT, default %TEMP%/sprout_check_compile.json).
#   Run: UnrealEditor-Cmd.exe "<project>" -run=pythonscript -script="<this file>"
#        -unattended -AllowCommandletRendering -RenderOffscreen -nosplash -stdout
#   Errors appear in the log as "LogMaterial: Error" / "Failed to compile".
# =============================================================================
import unreal, json, os, tempfile
mel = unreal.MaterialEditingLibrary
OUT = os.environ.get("SPROUT_CHECK_OUT", os.path.join(tempfile.gettempdir(), "sprout_check_compile.json"))
R = {}
paths = ["/Game/Sprout/Materials/M_SproutEarth", "/Game/Sprout/Materials/M_SproutText", "/Game/Sprout/Materials/M_SproutLogoImage"]
mats = [unreal.load_asset(p) for p in paths]
for m in mats:
    mel.recompile_material(m)
for p, m in zip(paths, mats):
    s = mel.get_statistics(m)
    R[p] = {k: s.get_editor_property(k) for k in ["num_vertex_shader_instructions", "num_pixel_shader_instructions",
                                                  "num_samplers", "num_vertex_texture_samples", "num_pixel_texture_samples"]}
json.dump(R, open(OUT, "w"), indent=1, default=str)
unreal.log_warning("[SPROUT_CHECK] " + json.dumps(R))
