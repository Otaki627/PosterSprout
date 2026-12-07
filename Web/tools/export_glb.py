# Exports the Poster Rain floor scene and the falling models to GLB for the web version (read-only on the UE project).
import unreal, json, os
ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip("/") + "/Web/assets"   # this project, wherever it is
os.makedirs(ROOT + "/models", exist_ok=True)
world = unreal.EditorLoadingAndSavingUtils.load_map('/Game/NewMap_Rain')

def options(scene):
    o = unreal.GLTFExportOptions()
    o.set_editor_property('export_uniform_scale', 0.01)          # cm -> m
    o.set_editor_property('bake_material_inputs', unreal.GLTFMaterialBakeMode.SIMPLE)
    o.set_editor_property('texture_image_format', unreal.GLTFTextureImageFormat.JPEG)
    o.set_editor_property('texture_image_quality', 85)
    o.set_editor_property('default_material_bake_size', unreal.GLTFMaterialBakeSize(512, 512, False))
    o.set_editor_property('use_mesh_quantization', False)
    o.set_editor_property('export_vertex_colors', True)
    o.set_editor_property('export_lights', scene)
    o.set_editor_property('export_cameras', scene)
    o.set_editor_property('export_level_sequences', False)
    o.set_editor_property('export_animation_sequences', False)
    o.set_editor_property('include_copyright_notice', False)
    o.set_editor_property('export_hidden_in_game', False)
    return o

def export(obj, path, opts, actors):
    res = unreal.GLTFExporter.export_to_gltf(obj, path, opts, actors)
    ok, msgs = (res if isinstance(res, tuple) else (res, unreal.GLTFExportMessages()))
    errs = list(msgs.get_editor_property('errors'))
    warns = list(msgs.get_editor_property('warnings'))
    print('EXPORT', ok, path, 'errors', errs[:3], 'warnings', len(warns), warns[:2])
    return ok

manager = None
actors = set()
info = []
for a in unreal.EditorLevelLibrary.get_all_level_actors():
    cls = a.get_class().get_name()
    if 'PosterManager' in cls: manager = a
    if isinstance(a, (unreal.StaticMeshActor, unreal.CineCameraActor, unreal.DirectionalLight, unreal.PointLight)):
        actors.add(a)
        l = a.get_actor_location()
        info.append({'name': a.get_name(), 'label': a.get_actor_label(), 'class': cls, 'loc': [l.x, l.y, l.z]})
export(world, ROOT + "/scene.glb", options(True), actors)

models = []
done = set()
for m in manager.get_editor_property('models'):
    sm = m.get_editor_property('static_mesh')
    if not sm or sm.get_name() in done: continue
    done.add(sm.get_name())
    b = sm.get_bounds()
    rec = {'name': sm.get_name(), 'scale': m.get_editor_property('scale'), 'ground_offset': m.get_editor_property('ground_offset'),
           'forward_yaw_offset': m.get_editor_property('forward_yaw_offset'), 'gait': str(m.get_editor_property('gait')),
           'allow_bounce': m.get_editor_property('allow_bounce'), 'allow_walk': m.get_editor_property('allow_walk'),
           'allow_flutter': m.get_editor_property('allow_flutter'),
           'bounds_origin': [b.origin.x, b.origin.y, b.origin.z], 'bounds_extent': [b.box_extent.x, b.box_extent.y, b.box_extent.z],
           'tris': sm.get_num_triangles(0)}
    if export(sm, ROOT + "/models/" + sm.get_name() + ".glb", options(False), set()):
        models.append(rec)
json.dump({'actors': info, 'models': models, 'globe': manager.get_editor_property('globe').get_name()},
          open(ROOT + "/export_info.json", 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
print('EXPORTDONE', len(models))
