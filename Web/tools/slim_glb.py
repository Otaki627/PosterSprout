# Makes lighter copies of the exported GLB files for the web (run in background Blender):
#   blender -b --factory-startup --python slim_glb.py -- <in.glb> <out.glb> <max texture px> [<max base colour px>] [<decimate>] [<quant>]
#   blender -b --factory-startup --python slim_glb.py -- --batch <in dir> <out dir> <max texture px> [<max base colour px>] [<decimate>] [<quant>]
# Textures are shrunk, written as WebP, emission textures that are (almost) black are dropped, and meshes are
# Draco-compressed. Names, materials, the camera and the node layout stay as they were.
# <decimate> (2026-12-12, for a faster start): keep this share of the triangles of every mesh with more than
# DECIMATE_MIN triangles (1 = keep all). Shared meshes stay shared.
import bpy, sys, os, glob
import numpy as np

DECIMATE_MIN = 600

argv = sys.argv[sys.argv.index('--') + 1:]
BATCH = argv[0] == '--batch'
if BATCH: argv = argv[1:]
src, dst, max_px = argv[0], argv[1], int(argv[2])
max_base = int(argv[3]) if len(argv) > 3 else max_px
ratio = float(argv[4]) if len(argv) > 4 else 1.0
# <quant> (optional): Draco quantization bits "position,normal,texcoord" (default 14,10,12).
QP, QN, QT = (int(v) for v in (argv[5] if len(argv) > 5 else '14,10,12').split(','))


def decimate_meshes(ratio):
    if ratio >= 0.999: return 0
    done = 0
    dg = bpy.context.evaluated_depsgraph_get()
    for me in list(bpy.data.meshes):
        users = [o for o in bpy.data.objects if o.data == me]
        if not users: continue
        tris = sum(len(p.vertices) - 2 for p in me.polygons)
        if tris <= DECIMATE_MIN: continue
        o = users[0]
        mod = o.modifiers.new('slim', 'DECIMATE')
        mod.decimate_type = 'COLLAPSE'
        mod.ratio = max(ratio, DECIMATE_MIN / tris)
        mod.use_collapse_triangulate = False
        dg.update()
        new = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
        o.modifiers.remove(mod)
        name = me.name
        for u in users: u.data = new
        bpy.data.meshes.remove(me)
        new.name = name
        done += 1
    return done


def slim(src, dst):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=src)
    dec = decimate_meshes(ratio)
    _slim_rest(src, dst, dec)


def _slim_rest(src, dst, dec):

    def image_role(img):
        roles = set()
        for mat in bpy.data.materials:
            if not mat.use_nodes: continue
            for n in mat.node_tree.nodes:
                if n.type == 'TEX_IMAGE' and n.image == img:
                    for l in n.outputs[0].links:
                        roles.add(l.to_socket.name)
                    for l in n.outputs[0].links:
                        if l.to_node.type == 'SEPARATE_COLOR': roles.add('MR')
                        if l.to_node.type == 'NORMAL_MAP': roles.add('Normal')
        return roles

    # Drop emission textures that are close to black.
    dropped = 0
    for mat in bpy.data.materials:
        if not mat.use_nodes: continue
        nt = mat.node_tree
        bsdf = next((n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED'), None)
        if not bsdf: continue
        sock = bsdf.inputs.get('Emission Color')
        if not sock or not sock.is_linked: continue
        tex = sock.links[0].from_node
        if tex.type != 'TEX_IMAGE' or not tex.image: continue
        px = np.empty(len(tex.image.pixels), dtype=np.float32)
        tex.image.pixels.foreach_get(px)
        rgb = px.reshape(-1, 4)[:, :3]
        if float(np.percentile(rgb.max(axis=1), 99.5)) < 0.03:
            nt.links.remove(sock.links[0])
            sock.default_value = (0, 0, 0, 1)
            bsdf.inputs['Emission Strength'].default_value = 0.0
            dropped += 1

    kept_imgs = 0
    for img in bpy.data.images:
        if img.size[0] == 0: continue
        roles = image_role(img)
        if not roles: continue
        kept_imgs += 1
        limit = max_base if ('Base Color' in roles) else max_px
        w, h = img.size
        if max(w, h) > limit:
            k = limit / max(w, h)
            img.scale(max(1, int(round(w * k))), max(1, int(round(h * k))))

    bpy.ops.export_scene.gltf(
        filepath=dst, export_format='GLB', export_cameras=True, export_lights=False,
        export_image_format='WEBP', export_image_quality=80,
        export_draco_mesh_compression_enable=True, export_draco_mesh_compression_level=7,
        export_draco_position_quantization=QP, export_draco_normal_quantization=QN, export_draco_texcoord_quantization=QT,
        export_apply=False, export_yup=True, use_selection=False,
    )
    print('SLIMDONE', os.path.basename(src), os.path.getsize(src), '->', os.path.getsize(dst), 'images', kept_imgs, 'emission dropped', dropped, 'decimated', dec)


if BATCH:
    os.makedirs(dst, exist_ok=True)
    for f in sorted(glob.glob(os.path.join(src, '*.glb'))):
        slim(f, os.path.join(dst, os.path.basename(f)))
else:
    slim(src, dst)
