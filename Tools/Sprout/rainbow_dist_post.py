# -*- coding: utf-8 -*-
# SPROUT floor: rainbow-line distance field, post-processing.
# 床の虹ラインの「中心ドットからの道のり距離(cm)」を画像・データにまとめるスクリプト。
#   stage "prep": RGBA raw (4096^2) -> 2048^2 alpha / cost grid / seed position
#   stage "post": Dijkstra result -> 16-bit PNG (UE import), RainbowDist.json/.bin (C++), preview PNG, report
# Run with Blender's bundled python (needs numpy):
#   "C:/Program Files/Blender Foundation/Blender 5.0/5.0/python/bin/python.exe" rainbow_dist_post.py <stage> <workdir> [<projectContentSproutDir>]
import numpy as np, zlib, struct, json, sys, os, math

STAGE, WD = sys.argv[1], sys.argv[2].rstrip("/\\") + "/"
W = 2048                      # distance grid resolution / 距離グリッド解像度
CELL_CM = 900.0 / W           # floor = 900 cm square / 床は 900cm 四方
OPAQUE = 0.33                 # opacity clip of Bitworld3_Mat / マスクのしきい値

def world(ci, cj):
    """2048-cell (col,row) -> world XY (floor Plane8: centre (290,-160), yaw 37, 900 cm)."""
    U = (ci + 0.5) / W; V = (cj + 0.5) / W
    lx = 900 * (U - 0.5); ly = 900 * (V - 0.5)
    return (290 + 0.79864 * lx - 0.60182 * ly, -160 + 0.60182 * lx + 0.79864 * ly)

def px4096_to_world(px, py):
    return world((px - 0.5) / 2, (py - 0.5) / 2)

def wpng(path, arr):
    arr = np.ascontiguousarray(arr); h, w = arr.shape[:2]; c = 1 if arr.ndim == 2 else arr.shape[2]
    ct = {1: 0, 3: 2, 4: 6}[c]; bd = 16 if arr.dtype == np.uint16 else 8
    if bd == 16: arr = arr.astype('>u2')
    raw = b''.join(b'\x00' + arr[y].tobytes() for y in range(h))
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, bd, ct, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))

def load_rgba():
    return np.fromfile(WD + "rgba4096.raw", np.uint8).reshape(4096, 4096, 4)

def white_centroid(im, cx, cy, r=150):
    sub = im[cy - r:cy + r, cx - r:cx + r]
    m = (sub[..., 0] > 250) & (sub[..., 1] > 250) & (sub[..., 2] > 250) & (sub[..., 3] > 250)
    ys, xs = np.nonzero(m)
    return float(xs.mean() + cx - r), float(ys.mean() + cy - r)

if STAGE == "prep":
    im = load_rgba()
    a2 = (im[..., 3].astype(np.float32) / 255).reshape(W, 2, W, 2).mean(axis=(1, 3))
    np.save(WD + "a2048.npy", a2)
    # cost: opaque 1, transparent 6. Optional argv[3] = cost of the grey-teal guide lines (default 1 = same as rainbow).
    # コスト: 不透明=1, 透明=6。第3引数でガイド線(灰緑の細線)のコストを変えられる(既定 1)。
    guide_cost = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
    rgb2 = im[..., :3].astype(np.float32).reshape(W, 2, W, 2, 3).mean(axis=(1, 3))
    guide = (np.abs(rgb2 - np.array([146, 179, 177])).max(-1) < 12) & (a2 > OPAQUE)
    cost = np.where(a2 > OPAQUE, 1.0, 6.0); cost[guide] = guide_cost
    cost.astype(np.float32).tofile(WD + "cost2048.f32")
    # seed = white centre of the centre end dot / 中心ドットの白い芯の重心
    sx, sy = white_centroid(im, 2656, 2040)
    lx_, ly_ = white_centroid(im, 640, 2104)
    json.dump({"seed_px4096": [sx, sy], "seed_cell": [(sx - 0.5) / 2, (sy - 0.5) / 2],
               "dot2_px4096": [lx_, ly_]}, open(WD + "seed.json", "w"))
    print("SEED", (sx - 0.5) / 2, (sy - 0.5) / 2)
    sys.exit(0)

# ---------------- post ----------------
OUTDIR = sys.argv[3].rstrip("/\\") + "/"
os.makedirs(OUTDIR + "Data", exist_ok=True)
seed = json.load(open(WD + "seed.json"))
d = np.fromfile(WD + "dist2048.f32", np.float32).reshape(W, W)
par = np.fromfile(WD + "par2048.i32", np.int32)
a2 = np.load(WD + "a2048.npy"); op = a2 > OPAQUE
im = load_rgba()
rgb2 = im[..., :3].astype(np.float32).reshape(W, 2, W, 2, 3).mean(axis=(1, 3))
guide = (np.abs(rgb2 - np.array([146, 179, 177])).max(-1) < 12) & op   # grey-teal guide lines
rain = op & ~guide
dmax = float(d[op].max())
rep = {"DistMaxCm": dmax}

# 1) 16-bit PNG for UE / UE 用 16bit グレースケール PNG
v16 = np.clip(np.round(d / dmax * 65535), 0, 65535).astype(np.uint16)
wpng(WD + "T_SproutRainbowDist.png", v16)

# 2) 512x512 float32 for C++ / C++ 用データ (セルの30%以上が不透明なら最小距離, それ以外 -1)
R = 512; k = 4096 // R
cov = (im[..., 3].astype(np.float32) / 255).reshape(R, k, R, k).mean(axis=(1, 3))
dd = np.where(op, d, np.inf).reshape(R, W // R, R, W // R).min(axis=(1, 3))
dall = d.reshape(R, W // R, R, W // R).min(axis=(1, 3))
dd = np.where(np.isinf(dd), dall, dd)
out512 = np.where(cov >= 0.30, dd, -1.0).astype('<f4')
out512.tofile(OUTDIR + "Data/RainbowDist.bin")
sp = seed["seed_px4096"]
sw = px4096_to_world(*sp)
dot2 = seed["dot2_px4096"]
meta = {"res": R, "dist_max_cm": round(dmax, 3), "seed_world": [round(sw[0], 2), round(sw[1], 2)],
        "seed_px4096": [round(sp[0], 2), round(sp[1], 2)],
        "floor": {"center": [290, -160], "yaw": 37, "size": 900, "z": 290},
        "file": "RainbowDist.bin",
        "layout": "row-major, row 0 = PNG top (V=0), col 0 = U=0, float32 little-endian, value = distance cm at that cell if the cell is >=30% opaque else -1",
        "note": "cell value = smallest distance of the opaque 2048-grid sub-cells inside it (= when the reveal front first enters the cell); world of cell (c,r): U=(c+0.5)/512, V=(r+0.5)/512, lx=900(U-0.5), ly=900(V-0.5), X=290+0.79864lx-0.60182ly, Y=-160+0.60182lx+0.79864ly",
        "dot2_world": [round(v, 2) for v in px4096_to_world(*dot2)]}
json.dump(meta, open(OUTDIR + "Data/RainbowDist.json", "w"), indent=1)
rep["meta"] = meta

def sample(cx, cy, r=3, mask=rain):
    cx, cy = int(round(cx)), int(round(cy))
    sub = np.where(mask[cy - r:cy + r + 1, cx - r:cx + r + 1], d[cy - r:cy + r + 1, cx - r:cx + r + 1], np.nan)
    return float(np.nanmin(sub)) if np.isfinite(sub).any() else float(d[cy, cx])

dc = ((dot2[0] - 0.5) / 2, (dot2[1] - 0.5) / 2)
rep["dot2"] = {"world": meta["dot2_world"], "dist_cm": sample(*dc)}

# open line ends (picked from local maxima + visual check) / 線の切れ端
ends = {"left_edge_end": (0, 1621), "top_right_end": (1904, 577), "bottom_diagonal_end": (624, 1586),
        "top_left_hook_end": (428, 187), "cut_arc_end_near_guides": (952, 1502)}
rep["open_ends"] = {}
for n, (cx, cy) in ends.items():
    win = 12
    sub = np.where(rain[cy - win:cy + win + 1, max(0, cx - win):cx + win + 1], d[cy - win:cy + win + 1, max(0, cx - win):cx + win + 1], -1)
    j, i = np.unravel_index(np.argmax(sub), sub.shape)
    ccx, ccy = max(0, cx - win) + i, cy - win + j
    rep["open_ends"][n] = {"world": [round(t, 1) for t in world(ccx, ccy)], "dist_cm": round(float(d[ccy, ccx]), 1)}

# samples along the longest path (seed -> farthest rainbow texel) / 最長経路上のサンプル
far = int(np.argmax(np.where(rain, d, -1)).item())
path = [far]
while par[path[-1]] >= 0: path.append(int(par[path[-1]]))
path = path[::-1]
pd = d.reshape(-1)[path]
samples = []
for t in np.linspace(0, pd[-1], 10):
    i = int(np.searchsorted(pd, t)); i = min(i, len(path) - 1)
    cy, cx = divmod(path[i], W)
    samples.append({"world": [round(v, 1) for v in world(cx, cy)], "dist_cm": round(float(pd[i]), 1),
                    "on": "rainbow" if rain[cy, cx] else ("guide" if guide[cy, cx] else "gap(transparent)")})
rep["path_samples_to_farthest"] = samples

# preview / プレビュー画像 (色 = 距離, 50cm ごとの縞, 暗い所 = 透明)
t = np.clip(d / dmax, 0, 1)
stops = np.array([[48, 18, 59], [40, 120, 240], [30, 210, 180], [160, 240, 60], [250, 190, 40], [220, 50, 20], [122, 4, 3]], float)
x = t * (len(stops) - 1); i = np.clip(x.astype(int), 0, len(stops) - 2); f = (x - i)[..., None]
col = stops[i] * (1 - f) + stops[i + 1] * f
col = col * np.where(np.floor(d / 50) % 2 == 0, 1.0, 0.8)[..., None]
col = np.where(op[..., None], col, col * 0.18 + 20)
img = col.reshape(1024, 2, 1024, 2, 3).mean(axis=(1, 3))
def mark(cx, cy, c):
    y, x = int(cy) // 2, int(cx) // 2
    img[max(0, y - 7):y + 8, max(0, x - 7):x + 8] = c
    img[max(0, y - 3):y + 4, max(0, x - 3):x + 4] = [0, 0, 0]
mark(*seed["seed_cell"], [255, 255, 255]); mark(*dc, [255, 0, 255])
for n, (cx, cy) in ends.items(): mark(cx, cy, [255, 255, 255])
for s_ in path[::max(1, len(path) // 60)]:
    cy, cx = divmod(s_, W); img[cy // 2 - 1:cy // 2 + 2, cx // 2 - 1:cx // 2 + 2] = [255, 255, 255]
wpng(WD + "dist_preview.png", img.astype(np.uint8))
json.dump(rep, open(WD + "report.json", "w"), indent=1)
print(json.dumps(rep, indent=1))
