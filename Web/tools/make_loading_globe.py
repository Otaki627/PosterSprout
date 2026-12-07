# ロード画面の「回る地球」を作る（Blender をバックグラウンドで動かす）
#   "C:\Program Files\Blender Foundation\Blender 5.0\blender.exe" -b --factory-startup -P tools/make_loading_globe.py
# assets/scene.glb の地球（SM_EarthRound_Mic）だけを、縦の軸で 1 回転させて FRAMES 枚撮り、
# 横一列につないだ 1 枚の画像 assets_web/loading_globe.webp にする（style.css が順番に見せてアニメにする）。
import bpy, math, os, sys
import numpy as np
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.dirname(HERE)
SRC = os.path.join(WEB, 'assets', 'scene.glb')
OUT = os.path.join(WEB, 'assets_web', 'loading_globe.webp')
TMP = os.path.join(os.environ.get('TEMP', HERE), 'loading_globe_frames')
FRAMES = int(os.environ.get('GLOBE_FRAMES', 32))
SIZE = int(os.environ.get('GLOBE_SIZE', 256))
NAME = 'SM_EarthRound_Mic'

os.makedirs(TMP, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=SRC)
sc = bpy.context.scene

keep = [o for o in sc.objects if o.name.startswith(NAME)]
if not keep:
    print('globe not found; objects:', [o.name for o in sc.objects][:50]); sys.exit(1)
globe = keep[0]
# keep the globe (and its children), remove everything else
keepset = set([globe] + list(globe.children_recursive))
for o in list(sc.objects):
    if o not in keepset:
        bpy.data.objects.remove(o, do_unlink=True)
for o in keepset:
    for c in list(o.users_collection):
        pass
# world-space bounds
pts = []
for o in keepset:
    if o.type == 'MESH':
        pts += [o.matrix_world @ Vector(c) for c in o.bound_box]
lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
hi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
ctr = (lo + hi) / 2
rad = max((p - ctr).length for p in pts)

# spin pivot at the centre (world up = Z)
piv = bpy.data.objects.new('pivot', None)
sc.collection.objects.link(piv)
piv.location = ctr
bpy.context.view_layer.update()      # the pivot's matrix must be current before parenting
mw = globe.matrix_world.copy()
globe.parent = piv
globe.matrix_world = mw

# camera: front view, slightly from above (like the site's camera), orthographic so the whole globe fits
cam_d = bpy.data.cameras.new('cam'); cam_d.type = 'ORTHO'; cam_d.ortho_scale = rad * 2.15
cam = bpy.data.objects.new('cam', cam_d); sc.collection.objects.link(cam); sc.camera = cam
direction = Vector((0, -1, 0.35)).normalized()
cam.location = ctr + direction * rad * 6
cam.rotation_euler = (-direction).to_track_quat('-Z', 'Y').to_euler()
cam_d.clip_end = rad * 20

# light: a soft sun from upper left plus a bright white world
sun_d = bpy.data.lights.new('sun', 'SUN'); sun_d.energy = 3.0; sun_d.angle = math.radians(20)
sun = bpy.data.objects.new('sun', sun_d); sc.collection.objects.link(sun)
sun.rotation_euler = (math.radians(50), math.radians(-30), math.radians(-30))
world = bpy.data.worlds.new('w'); sc.world = world; world.use_nodes = True
bg = next(n for n in world.node_tree.nodes if n.type == 'BACKGROUND')
bg.inputs[0].default_value = (1, 1, 1, 1); bg.inputs[1].default_value = 1.0

for eng in ('BLENDER_EEVEE_NEXT', 'BLENDER_EEVEE'):
    try:
        sc.render.engine = eng; break
    except TypeError:
        pass
sc.render.film_transparent = False       # white backdrop, same as the loading cover
sc.render.resolution_x = sc.render.resolution_y = SIZE
sc.render.resolution_percentage = 100
sc.view_settings.view_transform = 'Standard'
sc.render.image_settings.file_format = 'PNG'
sc.render.image_settings.color_mode = 'RGB'

strip = np.zeros((SIZE, SIZE * FRAMES, 4), dtype=np.float32)
for k in range(FRAMES):
    piv.rotation_euler = (0, 0, 2 * math.pi * k / FRAMES)
    path = os.path.join(TMP, f'f{k:03d}.png')
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)
    img = bpy.data.images.load(path)
    px = np.array(img.pixels[:], dtype=np.float32).reshape(SIZE, SIZE, 4)
    strip[:, k * SIZE:(k + 1) * SIZE, :] = px
    bpy.data.images.remove(img)
    print('frame', k + 1, '/', FRAMES, flush=True)

out = bpy.data.images.new('strip', SIZE * FRAMES, SIZE, alpha=False)
out.pixels[:] = strip.ravel()
out.filepath_raw = OUT
out.file_format = 'WEBP'
out.save(quality=82) if 'quality' in bpy.types.Image.bl_rna.functions['save'].parameters else out.save()
print('wrote', OUT, os.path.getsize(OUT))
