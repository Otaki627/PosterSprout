"""Encodes the SPROUT v2 PNG frames into an MP4 (H.264) with Blender's video output.

日本語:
  Unreal の MP4 書き出し（Windows の H.264 エンコーダ）がこの PC で落ちるようになったため、
  Unreal では PNG 連番（MRQ_Sprout_v2_Frames）を書き出し、このスクリプトで Blender を使って MP4 にします。
  Blender は画面を出さずに動きます。

Run (PowerShell):
  & "C:\\Program Files\\Blender Foundation\\Blender 5.0\\blender.exe" -b --factory-startup `
      --python "<project>\\Tools\\Sprout\\encode_sprout_v2_blender.py" -- <frames folder> <output .mp4>
"""
import glob
import os
import sys

import bpy

args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
frames_dir = args[0] if len(args) > 0 else os.path.expanduser("~/Desktop/Poster/Video/SPROUT/v2/Frames")
out_path = args[1] if len(args) > 1 else os.path.expanduser("~/Desktop/Poster/Video/SPROUT/v2/SPROUT_v2_30s.mp4")
fps = 30

files = sorted(glob.glob(os.path.join(frames_dir, "*.png")))
if not files:
    raise SystemExit("no PNG frames in " + frames_dir)

scene = bpy.context.scene
scene.sequence_editor_create()
strips = scene.sequence_editor.strips if hasattr(scene.sequence_editor, "strips") else scene.sequence_editor.sequences
strip = strips.new_image("frames", files[0], channel=1, frame_start=1)
for f in files[1:]:
    strip.elements.append(os.path.basename(f))
strip.colorspace_settings.name = "sRGB"

scene.frame_start = 1
scene.frame_end = len(files)
scene.render.fps = fps
scene.render.fps_base = 1.0
scene.render.resolution_x = 1080
scene.render.resolution_y = 1920
scene.render.resolution_percentage = 100
scene.render.pixel_aspect_x = scene.render.pixel_aspect_y = 1.0
scene.view_settings.view_transform = "Standard"     # the frames are final colours: no Filmic/AgX on top
scene.view_settings.look = "None"
scene.render.use_sequencer = True
scene.render.use_compositing = False

img = scene.render.image_settings
try:
    img.media_type = "VIDEO"                         # Blender 5.0: image vs video output
except Exception:
    pass
img.file_format = "FFMPEG"
ff = scene.render.ffmpeg
ff.format = "MPEG4"
ff.codec = "H264"
ff.constant_rate_factor = "PERC_LOSSLESS"
ff.ffmpeg_preset = "GOOD"
ff.gopsize = 15
ff.audio_codec = "NONE"
scene.render.filepath = out_path
scene.render.use_file_extension = False

bpy.ops.render.render(animation=True)
print("##SPROUT encoded %d frames -> %s" % (len(files), out_path))
