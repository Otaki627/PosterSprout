# Makes lighter copies of the exported GLB files for the web (run in background Blender):
#   blender -b --factory-startup --python slim_glb.py -- <in.glb> <out.glb> <max texture px> [<max base colour px>]
# Textures are shrunk, written as WebP, emission textures that are (almost) black are dropped, and meshes are
# Draco-compressed. Names, materials, the camera and the node layout stay as they were.
import bpy, sys, os
import numpy as np

argv = sys.argv[sys.argv.index('--') + 1:]
src, dst, max_px = argv[0], argv[1], int(argv[2])
max_base = int(argv[3]) if len(argv) > 3 else max_px

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src)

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
    export_draco_position_quantization=14, export_draco_normal_quantization=10, export_draco_texcoord_quantization=12,
    export_apply=False, export_yup=True, use_selection=False,
)
print('SLIMDONE', os.path.basename(src), os.path.getsize(src), '->', os.path.getsize(dst), 'images', kept_imgs, 'emission dropped', dropped)
