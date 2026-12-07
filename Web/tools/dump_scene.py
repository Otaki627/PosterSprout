# Reads the Poster Rain level (read-only) and writes its layout and settings to Web/tools/scene_dump.json.
import unreal, json
OUT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip("/") + "/Web/tools/scene_dump.json"   # this project, wherever it is
unreal.EditorLoadingAndSavingUtils.load_map('/Game/NewMap_Rain')
def v(x): return [x.x, x.y, x.z]
def r(x): return [x.pitch, x.yaw, x.roll]
actors = []
manager = None
for a in unreal.EditorLevelLibrary.get_all_level_actors():
    e = {'name': a.get_name(), 'label': a.get_actor_label(), 'class': a.get_class().get_name(),
         'loc': v(a.get_actor_location()), 'rot': r(a.get_actor_rotation()), 'scale': v(a.get_actor_scale3d()),
         'hidden': a.is_hidden_ed() if hasattr(a, 'is_hidden_ed') else False}
    root = a.root_component
    if root: e['mobility'] = str(root.get_editor_property('mobility'))
    comps = []
    for c in a.get_components_by_class(unreal.StaticMeshComponent):
        m = c.get_editor_property('static_mesh')
        if m:
            o, ext = m.get_bounds().origin, m.get_bounds().box_extent
            comps.append({'mesh': m.get_path_name(), 'tris': m.get_num_triangles(0), 'world_loc': v(c.get_world_location()),
                          'world_rot': r(c.get_world_rotation()), 'world_scale': v(c.get_world_scale()),
                          'bounds_origin': v(o), 'bounds_extent': v(ext)})
    if comps: e['meshes'] = comps
    if 'PosterManager' in e['class'] or 'PosterRainManager' in e['class']: manager = a
    if isinstance(a, unreal.CineCameraActor):
        cc = a.get_cine_camera_component()
        fb = cc.get_editor_property('filmback')
        e['camera'] = {'sensor_w': fb.sensor_width, 'sensor_h': fb.sensor_height, 'focal': cc.get_editor_property('current_focal_length'),
                       'fov': cc.get_editor_property('field_of_view'), 'aspect': cc.get_editor_property('aspect_ratio')}
    for lc in a.get_components_by_class(unreal.LightComponent):
        e.setdefault('lights', []).append({'type': lc.get_class().get_name(), 'intensity': lc.get_editor_property('intensity'),
            'color': [lc.get_editor_property('light_color').r, lc.get_editor_property('light_color').g, lc.get_editor_property('light_color').b],
            'rot': r(lc.get_world_rotation()), 'loc': v(lc.get_world_location())})
    actors.append(e)
mgr = {}
if manager:
    for n in ['ground_z','auto_size_range','size_min','size_max','small_share','motion_time_scale','feather_share','feather_share_small','feather_seconds',
              'travel_share','wander_radius','globe_degrees_per_second','max_ground_items','max_active_items','model_folder','model_name_prefixes',
              'model_name_excludes','spawn_interval','small_spawn_interval','size_steps','bounce_weight','walk_weight','flutter_weight','removal_style',
              'favorite_mesh_names','favorite_chance','favorite_large_share','floor_excludes','original_name_prefixes','shape_shift_mesh_names']:
        try:
            val = manager.get_editor_property(n)
            if hasattr(val, 'x') and hasattr(val, 'y'): val = [val.x, val.y] + ([val.z] if hasattr(val, 'z') else [])
            elif isinstance(val, unreal.Array): val = [str(x) for x in val]
            elif not isinstance(val, (int, float, str, bool)): val = str(val)
            mgr[n] = val
        except Exception as ex:
            mgr[n] = 'ERR ' + str(ex)
    for n in ['spawn_area', 'walk_area']:
        b = manager.get_editor_property(n)
        if b: mgr[n] = {'loc': v(b.get_world_location()), 'rot': r(b.get_world_rotation()), 'extent': v(b.get_scaled_box_extent())}
    for n in ['globe', 'fixed_camera']:
        x = manager.get_editor_property(n)
        mgr[n] = x.get_name() if x else None
    mgr['spawn_points'] = [p.get_name() for p in manager.get_editor_property('spawn_points') if p]
    mgr['walk_obstacles'] = [p.get_name() for p in manager.get_editor_property('walk_obstacles') if p]
    mgr['models_in_map'] = len(manager.get_editor_property('models'))
assets = unreal.EditorAssetLibrary.list_assets('/Game/ClayAssets/Meshes', recursive=True, include_folder=False)
models = []
for p in assets:
    d = unreal.EditorAssetLibrary.find_asset_data(p)
    if d.asset_class_path.asset_name == 'StaticMesh':
        m = d.get_asset()
        b = m.get_bounds()
        models.append({'path': m.get_path_name(), 'name': m.get_name(), 'tris': m.get_num_triangles(0), 'extent': v(b.box_extent)})
json.dump({'actors': actors, 'manager': mgr, 'models': models}, open(OUT, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
print('DUMPDONE', len(actors), len(models))
