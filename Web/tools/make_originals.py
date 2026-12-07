# Sorts the poster's own objects the way Unreal's APosterRainManager::CollectOriginals does (PosterRain.cpp:2503-2755)
# and writes the result next to export_info.json, so the web page does not have to repeat the camera and floor rules.
#
#   python tools/make_originals.py            (run from the Web folder, or from anywhere: paths are relative to this file)
#
# Reads  tools/scene_dump.json   (every actor: transform and mesh bounds, in UE units)
#        tools/settings_dump.json (the level's real APosterRainManager values)
# Writes assets_web/originals.json
#
# Categories: floater (drops at the start), floor (stays and wanders, replaceable), shifter (shape-shift spot),
# grass (FloorExcludes), globe, ignored (backdrops, lights, anything else).
import json, math, os, struct

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.dirname(HERE)
scene = json.load(open(os.path.join(HERE, 'scene_dump.json'), encoding='utf-8'))
settings = json.load(open(os.path.join(HERE, 'settings_dump.json'), encoding='utf-8'))['manager']
sm = scene['manager']

GROUND_Z = settings['GroundZ']
FLOAT_MIN = settings['FloatingMinHeight']
EDGE_MARGIN = settings['FloatingEdgeMargin']
VIEW_MARGIN = settings['CameraViewMargin']
EXCLUDES = settings['FloorExcludes']
PREFIXES = settings['OriginalNamePrefixes']
SHIFT_NAMES = settings['ShapeShiftMeshNames']
PADDING = settings['ObstaclePadding']
SEED = settings['RandomSeed'] if settings.get('bUseFixedSeed') else None
GLOBE = sm['globe']
WALK = sm['walk_area']          # loc, rot (P, Y, R), extent


# ---------------------------------------------------------------- UE maths
def rot_axes(p, y, r):
    """FRotationMatrix rows: the rotated X, Y and Z axes of FRotator(Pitch, Yaw, Roll) (degrees)."""
    sp, cp = math.sin(math.radians(p)), math.cos(math.radians(p))
    sy, cy = math.sin(math.radians(y)), math.cos(math.radians(y))
    sr, cr = math.sin(math.radians(r)), math.cos(math.radians(r))
    X = (cp * cy, cp * sy, sp)
    Y = (sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp)
    Z = (-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp)
    return X, Y, Z


def transform_position(loc, rot, scale, v):
    X, Y, Z = rot_axes(*rot)
    s = (v[0] * scale[0], v[1] * scale[1], v[2] * scale[2])
    return tuple(loc[i] + s[0] * X[i] + s[1] * Y[i] + s[2] * Z[i] for i in range(3))


def unrotate(rot, v):
    X, Y, Z = rot_axes(*rot)
    dot = lambda a, b: a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
    return (dot(v, X), dot(v, Y), dot(v, Z))


def walk_local(p):
    d = (p[0] - WALK['loc'][0], p[1] - WALK['loc'][1], 0.0)
    l = unrotate(WALK['rot'], d)
    return l[0], l[1]


def inside_walk(p, inset):
    lx, ly = walk_local(p)
    return abs(lx) <= WALK['extent'][0] - inset and abs(ly) <= WALK['extent'][1] - inset


cam = next(a for a in scene['actors'] if a['class'] == 'CineCameraActor')
CAM_LOC, CAM_ROT = cam['loc'], cam['rot']
TAN_H = math.tan(math.radians(cam['camera']['fov']) / 2)
TAN_V = TAN_H / cam['camera']['aspect']


def visible_from_camera(p):
    l = unrotate(CAM_ROT, (p[0] - CAM_LOC[0], p[1] - CAM_LOC[1], p[2] - CAM_LOC[2]))
    if l[0] < 10:
        return False
    limit = max(0.05, 1 - 2 * VIEW_MARGIN)
    return abs(l[1] / (l[0] * TAN_H)) <= limit and abs(l[2] / (l[0] * TAN_V)) <= limit


class FRandomStream:
    """UE FRandomStream (seed * 196314165 + 907633515, mantissa trick), for the seeded shuffle of the floor queue."""
    def __init__(self, seed):
        self.seed = seed & 0xFFFFFFFF

    def frand(self):
        self.seed = (self.seed * 196314165 + 907633515) & 0xFFFFFFFF
        bits = 0x3F800000 | (self.seed >> 9)
        return struct.unpack('<f', struct.pack('<I', bits))[0] - 1.0

    def rand_range(self, lo, hi):
        rng = hi - lo + 1
        f = struct.unpack('<f', struct.pack('<f', self.frand() * float(rng)))[0]   # float32 product, as in C++
        return lo + int(math.trunc(f)) if rng > 0 else lo


# ---------------------------------------------------------------- classify (cpp:2526-2580)
out = []
floating, on_floor, shifters = [], [], []
shifter_used = set()
for a in scene['actors']:
    meshes = a.get('meshes') or []
    entry = {'name': a['name'], 'label': a['label']}
    if a['class'] != 'StaticMeshActor' or not meshes:
        continue
    m = meshes[0]
    mesh = m['mesh'].split('.')[-1]
    loc, rot, scale = m['world_loc'], m['world_rot'], m['world_scale']
    mo, me = m['bounds_origin'], m['bounds_extent']
    center = transform_position(loc, rot, scale, mo)
    ext = [abs(me[i] * scale[i]) for i in range(3)]          # scaled mesh-local half extent (not rotated)
    bottom = center[2] - me[2] * abs(scale[2])
    entry.update({
        'mesh': mesh, 'loc': loc, 'rot': rot, 'scale': scale,
        'mesh_origin': mo, 'mesh_extent': me,
        'center': [round(c, 4) for c in center], 'ext': [round(e, 4) for e in ext],
        'bottom': round(bottom, 4), 'bottom_above_floor': round(bottom - GROUND_Z, 4),
    })
    out.append(entry)

    if a['name'] == GLOBE:
        entry['category'] = 'globe'
        # RefreshObstacles: world AABB half size (all components) + ObstaclePadding. The globe is not rotated.
        X, Y, Z = rot_axes(*rot)
        wx = sum(abs(X[0]) * ext[0] + abs(Y[0]) * ext[1] + abs(Z[0]) * ext[2] for _ in [0])
        wy = sum(abs(X[1]) * ext[0] + abs(Y[1]) * ext[1] + abs(Z[1]) * ext[2] for _ in [0])
        entry['obstacle_r'] = round(max(wx, wy) + PADDING, 4)
        continue
    if a.get('hidden'):
        entry['category'] = 'ignored'
        continue
    if any(e in mesh for e in EXCLUDES):
        entry['category'] = 'grass'
        continue
    if not any(mesh.startswith(p) for p in PREFIXES):
        entry['category'] = 'ignored'
        continue
    ground = (center[0], center[1], GROUND_Z)
    is_floating = bottom > GROUND_Z + FLOAT_MIN
    near_edge = is_floating and EDGE_MARGIN > 0 and inside_walk(ground, -EDGE_MARGIN) and visible_from_camera(center)
    sunken_seen = bottom < GROUND_Z - 50 and visible_from_camera(center)
    if (bottom < GROUND_Z - 50 and not sunken_seen) or not (inside_walk(ground, 0) or near_edge):
        entry['category'] = 'ignored'
        continue
    if mesh in SHIFT_NAMES and mesh not in shifter_used:
        shifter_used.add(mesh)
        entry['category'] = 'shifter'
        # APosterRainShapeShifter: foot = bounds centre at the bottom, foot radius 0.35 * TargetLongest (h:760-761)
        entry['foot'] = [round(center[0], 4), round(center[1], 4), round(bottom, 4)]
        entry['foot_radius'] = round(0.35 * 2 * max(ext), 4)
        entry['shift_order'] = SHIFT_NAMES.index(mesh)
        shifters.append(entry)
        continue
    spot = [round(center[0], 4), round(center[1], 4), GROUND_Z]
    entry['spot'] = spot
    if is_floating:
        entry['category'] = 'floater'
        floating.append(entry)
    else:
        entry['category'] = 'floor'
        entry['radius'] = round(max(5.0, 0.45 * (ext[0] + ext[1])), 4)    # FPosterPushedOriginal.Radius
        on_floor.append(entry)

# ---------------------------------------------------------------- order (cpp:2581-2588)
key = lambda e: e['name'].lower()
floating.sort(key=key)
on_floor.sort(key=key)
if SEED is not None:
    rs = FRandomStream(SEED)
    for i in range(len(on_floor) - 1, 0, -1):
        j = rs.rand_range(0, i)
        on_floor[i], on_floor[j] = on_floor[j], on_floor[i]
for i, e in enumerate(on_floor):
    e['queue_order'] = i

# ---------------------------------------------------------------- floater start point (DropFloatingOriginal, cpp:4053-4111)
E = WALK['extent']
for i, e in enumerate(floating):
    e['drop_order'] = i
    s = max(abs(v) for v in e['scale'])
    me = e['mesh_extent']
    c = e['center']
    foot = [c[0], c[1], c[2] - me[2] * s]
    lx, ly = walk_local(foot)
    if abs(lx) > E[0] or abs(ly) > E[1]:
        rad = min(max(me[0], me[1]) * s, 0.5 * min(E[0], E[1]))
        lx = max(-max(0, E[0] - rad), min(max(0, E[0] - rad), lx))
        ly = max(-max(0, E[1] - rad), min(max(0, E[1] - rad), ly))
        yaw = math.radians(WALK['rot'][1])
        foot[0] = WALK['loc'][0] + lx * math.cos(yaw) - ly * math.sin(yaw)
        foot[1] = WALK['loc'][1] + lx * math.sin(yaw) + ly * math.cos(yaw)
    e['drop_scale'] = s
    e['foot'] = [round(v, 4) for v in foot]
    e['spot'] = [round(foot[0], 4), round(foot[1], 4), GROUND_Z]

result = {
    'source': 'tools/make_originals.py (UE CollectOriginals rules on scene_dump.json + settings_dump.json)',
    'ground_z': GROUND_Z,
    'walk_area': {'x': WALK['loc'][0], 'y': WALK['loc'][1], 'yaw': WALK['rot'][1], 'ex': E[0], 'ey': E[1]},
    'camera': {'loc': CAM_LOC, 'rot': CAM_ROT, 'hfov': cam['camera']['fov'], 'aspect': cam['camera']['aspect']},
    'floor_target': len(on_floor) + len(floating),
    'counts': {'floor': len(on_floor), 'floater': len(floating), 'shifter': len(shifters)},
    'actors': out,
}
dst = os.path.join(WEB, 'assets_web', 'originals.json')
with open(dst, 'w', encoding='utf-8') as f:
    json.dump(result, f, ensure_ascii=False, indent=1)

print('wrote', dst)
print('floor (queue order):', ', '.join(f"{e['label']}({e['name'].split('_')[-1]})" for e in on_floor))
print('floaters (drop order):', ', '.join(f"{e['label']}[{e['bottom_above_floor']:.3f}]" for e in floating))
print('shifters:', ', '.join(e['label'] for e in shifters))
print('ignored:', ', '.join(e['label'] for e in out if e['category'] == 'ignored'))
print('globe r:', next(e['obstacle_r'] for e in out if e['category'] == 'globe'))
print('floor target:', result['floor_target'])
