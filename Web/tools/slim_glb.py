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
# <min tris> (optional, 2026-12-13 phone set): meshes with at most this many triangles are not decimated (default 600).
if len(argv) > 6: DECIMATE_MIN = int(argv[6])


# 2026-12-13: the exported meshes are not welded (their vertices are split at UV seams and hard edges), and decimating
# them as they are tears the surface into shards (the "kasukasu" look). So every mesh is welded first, then decimated,
# and the original's normals are copied back onto the result (soft fuzz stays soft, hard cubes stay hard). A mesh that
# would keep 95 % or more of its triangles is left exactly as exported.
# SLIM_KEEP="NameA,NameB" (environment): the heroes (the globe, Geidai-kun): objects (or, in a batch, files) whose name
# starts with one of these keep SLIM_KEEP_RATIO of their triangles (default 1 = mesh untouched) and their images up to
# SLIM_KEEP_PX (default 1024).
# SLIM_DROP="NodeA,NodeB": objects with exactly these names are left out of the file (the phone scene: the 12 floor
# objects and floaters that touch devices never show; js/main.js skips nodes that are not in the file).
import bmesh, math
KEEP = [k for k in os.environ.get('SLIM_KEEP', '').split(',') if k]
KEEP_PX = int(os.environ.get('SLIM_KEEP_PX', '1024'))
KEEP_RATIO = float(os.environ.get('SLIM_KEEP_RATIO', '1'))
DROP = set(k for k in os.environ.get('SLIM_DROP', '').split(',') if k)
SHARP = math.radians(float(os.environ.get('SLIM_SHARP', '60')))
SHELL_TRIS = int(os.environ.get('SLIM_SHELL_TRIS', '24'))


def is_kept(name):
    return any(name.startswith(k) for k in KEEP)


def decimate_meshes(base_ratio, keep_all=False):
    done = 0
    dg = bpy.context.evaluated_depsgraph_get()
    for me in list(bpy.data.meshes):
        users = [o for o in bpy.data.objects if o.data == me]
        if not users: continue
        ratio = KEEP_RATIO if (keep_all or any(is_kept(u.name) for u in users)) else base_ratio
        if ratio >= 0.999: continue
        tris = sum(len(p.vertices) - 2 for p in me.polygons)
        if tris <= DECIMATE_MIN: continue
        o = users[0]
        # A welded working copy (UVs live on the face corners, so the seams stay). The original mesh stays as it is:
        # its normals are copied back after the decimation.
        size = max(o.dimensions) / max(1e-9, max(abs(v) for v in o.scale)) or 1.0
        bm = bmesh.new(); bm.from_mesh(me)
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=size * 1e-5)
        # Loose parts (shells): a mesh made of many tiny parts (a head of small balls) keeps SHELL_TRIS triangles a part
        bm.verts.index_update()
        seen, shells = set(), 0
        for v in bm.verts:
            if v.index in seen: continue
            shells += 1
            stack = [v]; seen.add(v.index)
            while stack:
                for e in stack.pop().link_edges:
                    for w in e.verts:
                        if w.index not in seen: seen.add(w.index); stack.append(w)
        eff = min(1.0, max(ratio, DECIMATE_MIN / tris, SHELL_TRIS * shells / tris))
        if eff >= 0.95:                    # (almost) nothing to gain: the mesh stays exactly as exported
            bm.free(); continue
        work = me.copy()
        bm.to_mesh(work); bm.free()
        if 'custom_normal' in work.attributes: work.attributes.remove(work.attributes['custom_normal'])
        work.shade_smooth()
        work.update()
        # the original, at the same place, as the source of the normals
        src = bpy.data.objects.new('slim_src', me)
        bpy.context.scene.collection.objects.link(src)
        src.parent = o.parent; src.matrix_world = o.matrix_world.copy()
        o.data = work
        mod = o.modifiers.new('slim', 'DECIMATE')
        mod.decimate_type = 'COLLAPSE'
        mod.ratio = eff
        mod.use_collapse_triangulate = False
        nrm = None
        if 'custom_normal' in me.attributes:
            nrm = o.modifiers.new('slim_nrm', 'DATA_TRANSFER')
            nrm.object = src
            nrm.use_loop_data = True
            nrm.data_types_loops = {'CUSTOM_NORMAL'}
            nrm.loop_mapping = 'POLYINTERP_NEAREST'
        bpy.context.view_layer.update()
        dg = bpy.context.evaluated_depsgraph_get()
        new = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
        o.modifiers.remove(mod)
        if nrm: o.modifiers.remove(nrm)
        else:
            new.shade_smooth()
            new.set_sharp_from_angle(angle=SHARP)
        bpy.data.objects.remove(src, do_unlink=True)
        name = me.name
        for u in users: u.data = new
        o.data = new
        bpy.data.meshes.remove(work)
        bpy.data.meshes.remove(me)
        new.name = name
        done += 1
    return done


def drop_extra_uvs():
    # The second UV set (TEXCOORD_1) is not used by any material here: leave it out (smaller files, less GPU memory).
    for mat in bpy.data.materials:
        if not mat.use_nodes: continue
        for n in mat.node_tree.nodes:
            if n.type in ('UVMAP', 'ATTRIBUTE', 'NORMAL_MAP') and getattr(n, 'uv_map', '') not in ('', 'UVMap'): return 0
            if n.type == 'ATTRIBUTE' and n.attribute_name not in ('', 'UVMap'): return 0
    n = 0
    for me in bpy.data.meshes:
        while len(me.uv_layers) > 1:
            me.uv_layers.remove(me.uv_layers[len(me.uv_layers) - 1]); n += 1
    return n


def slim(src, dst):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=src)
    hero = is_kept(os.path.basename(src))
    if DROP:
        def tree(o):
            r = [o]
            for c in o.children: r += tree(c)
            return r
        gone = [x for o in list(bpy.data.objects) if o.name in DROP for x in tree(o)]
        for o in set(gone): bpy.data.objects.remove(o, do_unlink=True)
        for me in [m for m in bpy.data.meshes if m.users == 0]: bpy.data.meshes.remove(me)
        print('DROPPED', len(set(gone)), 'objects')
    dec = decimate_meshes(ratio, keep_all=hero)
    if os.environ.get('SLIM_KEEP_UV2', '') != '1': print('UV2 dropped', drop_extra_uvs())
    _slim_rest(src, dst, dec, hero)


def _slim_rest(src, dst, dec, hero=False):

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

    def img_is_kept(img):
        if not KEEP: return False
        for o in bpy.data.objects:
            if o.type != 'MESH' or not is_kept(o.name): continue
            for slot in o.material_slots:
                m = slot.material
                if m and m.use_nodes and any(n.type == 'TEX_IMAGE' and n.image == img for n in m.node_tree.nodes): return True
        return False

    kept_imgs = 0
    for img in bpy.data.images:
        if img.size[0] == 0: continue
        roles = image_role(img)
        if not roles: continue
        kept_imgs += 1
        # the glow image carries colour as well (these materials glow strongly): it gets the colour limit too,
        # or its own limit (SLIM_EMIT_PX) where the download size matters more (the phone set)
        if 'Base Color' in roles: limit = max_base
        elif 'Emission Color' in roles: limit = int(os.environ.get('SLIM_EMIT_PX', max_base))
        else: limit = max_px
        if hero or img_is_kept(img): limit = max(limit, KEEP_PX)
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
