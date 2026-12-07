# Reads (read-only) every setting of the PosterRainManager in /Game/NewMap_Rain, plus the fog and the camera's
# post-process, and writes them to Web/tools/settings_dump.json. Property names come from PosterRain.h.
import unreal, json, re
ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip("/")   # this project, wherever it is
OUT = ROOT + "/Web/tools/settings_dump.json"
unreal.EditorLoadingAndSavingUtils.load_map('/Game/NewMap_Rain')

def snake(n):
    if re.match(r'^b[A-Z]', n): n = n[1:]
    s = re.sub(r'(?<=[a-z0-9])([A-Z])', r'_\1', n)
    s = re.sub(r'(?<=[A-Z])([A-Z][a-z])', r'_\1', s)
    return s.lower()

def plain(val, depth=0):
    if isinstance(val, (int, float, str, bool)) or val is None: return val
    if isinstance(val, unreal.Name) or isinstance(val, unreal.Text): return str(val)
    if isinstance(val, (unreal.Array, list, tuple, unreal.Set)): return [plain(x, depth + 1) for x in val]
    if isinstance(val, unreal.Map): return {str(k): plain(x, depth + 1) for k, x in val.items()}
    if isinstance(val, unreal.Object): return val.get_path_name()
    if isinstance(val, unreal.StructBase) and depth < 3:
        out = {}
        for attr in dir(val):
            if attr.startswith('_'): continue
            try:
                x = val.get_editor_property(attr)
            except Exception:
                continue
            out[attr] = plain(x, depth + 1)
        return out if out else str(val)
    return str(val)

src = open(ROOT + "/Source/MyProject4/PosterRain.h", encoding='utf-8').read()
# Each class's UPROPERTY names, in order.
classes = {}
cur = None
lines = src.splitlines()
for i, line in enumerate(lines):
    m = re.match(r'^(?:class|struct)\s+(?:\w+_API\s+)?(\w+)', line)
    if m: cur = m.group(1)
    if 'UPROPERTY' in line and cur:
        for j in range(i + 1, min(i + 4, len(lines))):
            mm = re.search(r'(\w+)\s*(?:=[^;]*)?;\s*(?://.*)?$', lines[j])
            if mm and not lines[j].strip().startswith('//'):
                classes.setdefault(cur, []).append(mm.group(1)); break

result = {'manager': {}, 'manager_errors': [], 'fog': {}, 'camera_pp': {}, 'shape_shifters': [], 'other': {}}
mgr = None
for a in unreal.EditorLevelLibrary.get_all_level_actors():
    cn = a.get_class().get_name()
    if 'PosterRainManager' in cn or 'PosterManager' in cn: mgr = a
    if isinstance(a, unreal.ExponentialHeightFog):
        fc = a.get_component_by_class(unreal.ExponentialHeightFogComponent)
        for n in ['fog_density', 'fog_height_falloff', 'fog_max_opacity', 'start_distance', 'fog_cutoff_distance', 'fog_inscattering_luminance',
                  'directional_inscattering_luminance', 'directional_inscattering_exponent', 'directional_inscattering_start_distance',
                  'second_fog_data', 'volumetric_fog']:
            try: result['fog'][n] = plain(fc.get_editor_property(n))
            except Exception as ex: result['fog'][n] = 'ERR ' + str(ex)
        result['fog']['label'] = a.get_actor_label()
        result['fog']['loc'] = [a.get_actor_location().x, a.get_actor_location().y, a.get_actor_location().z]
    if isinstance(a, unreal.CineCameraActor):
        cc = a.get_cine_camera_component()
        pp = cc.get_editor_property('post_process_settings')
        keep = {}
        for attr in dir(pp):
            if not attr.startswith('override_'): continue
            try:
                if pp.get_editor_property(attr):
                    n = attr[len('override_'):]
                    keep[n] = plain(pp.get_editor_property(n))
            except Exception:
                pass
        fs = cc.get_editor_property('focus_settings')
        result['camera_pp'] = {'label': a.get_actor_label(), 'pp': keep, 'aperture': cc.get_editor_property('current_aperture'),
                               'focus_method': str(fs.get_editor_property('focus_method')),
                               'manual_focus_distance': fs.get_editor_property('manual_focus_distance'),
                               'pp_blend_weight': cc.get_editor_property('post_process_blend_weight')}
    if 'ShapeShifter' in cn:
        result['shape_shifters'].append({'label': a.get_actor_label(), 'loc': [a.get_actor_location().x, a.get_actor_location().y, a.get_actor_location().z]})
    if isinstance(a, unreal.SkyLight) or isinstance(a, unreal.SkyAtmosphere) or 'PostProcessVolume' in cn:
        result['other'][a.get_actor_label()] = cn

if mgr:
    for name in classes.get('APosterRainManager', []):
        sn = snake(name)
        try:
            result['manager'][name] = plain(mgr.get_editor_property(sn))
        except Exception as ex:
            result['manager_errors'].append(name + ' -> ' + sn + ': ' + str(ex)[:120])
json.dump(result, open(OUT, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
print('SETTINGSDONE', len(result['manager']), len(result['manager_errors']))
