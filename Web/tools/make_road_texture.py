import bpy, sys, numpy as np
S = sys.argv[sys.argv.index('--')+1]
src = bpy.data.images.load(S+'/Bitworld3_src.png'); src.colorspace_settings.name = 'sRGB'
bk = bpy.data.images.load(S+'/road_ue_baked.png')
P = np.array(src.pixels[:], dtype=np.float32).reshape(4096, 4096, 4)
B = np.array(bk.pixels[:], dtype=np.float32).reshape(512, 512, 4)
# Colour fit: the UE bake applied the material (Contrast 1.4) -> fit each channel src(512 box) -> baked.
D = P.reshape(512, 8, 512, 8, 4).mean(axis=(1, 3))
blk = P.reshape(512, 8, 512, 8, 4); V = blk[..., :3].std(axis=(1, 3)).max(-1)
Bn = np.stack([np.roll(np.roll(B, dy, 0), dx, 1) for dy in (-1, 0, 1) for dx in (-1, 0, 1)])
flat = (V < 0.01) & (D[..., 3] > 0.99) & (Bn[..., :3].std(0).max(-1) < 0.01) & (Bn[..., 3].min(0) > 0.99)
fit = []
for c in range(3):
    m = flat & (B[..., c] > 0.01) & (B[..., c] < 0.99)       # flat band colours, not clipped by the contrast
    x, y = D[..., c][m], B[..., c][m]
    A = np.vstack([x, np.ones_like(x)]).T
    k, b = np.linalg.lstsq(A, y, rcond=None)[0]
    err = np.abs(A @ [k, b] - y).mean(); err0 = np.abs(x - y).mean()
    fit.append((k, b)); print('ch', c, 'k', round(k, 3), 'b', round(b, 3), 'err', round(err, 4), 'raw err', round(err0, 4))
Q = P.copy()
for c, (k, b) in enumerate(fit): Q[..., c] = np.clip(P[..., c] * k + b, 0, 1)
for size in (2048, 1024):
    f = 4096 // size
    R = Q.reshape(size, f, size, f, 4).mean(axis=(1, 3))
    # colour under transparent texels: keep the nearest opaque colour (no dark fringe at the cut edge)
    im = bpy.data.images.new('road%d' % size, size, size, alpha=True)
    im.pixels[:] = R.ravel()
    im.filepath_raw = S + '/road_%d.webp' % size; im.file_format = 'WEBP'
    sc = bpy.context.scene; sc.view_settings.view_transform = 'Standard'; sc.view_settings.look = 'None'; sc.view_settings.exposure = 0; sc.view_settings.gamma = 1
    sc.render.image_settings.file_format = 'WEBP'; sc.render.image_settings.quality = 90
    sc.render.image_settings.color_mode = 'RGBA'
    im.save_render(S + '/road_%d.webp' % size, scene=sc)
    print('saved', size)

for size in (2048, 1024):
    im = bpy.data.images.load(S + '/road_%d.webp' % size)
    X = np.array(im.pixels[:], dtype=np.float32).reshape(size, size, 4)
    f = size // 512
    X5 = X.reshape(512, f, 512, f, 4).mean(axis=(1, 3))
    mm = (X5[..., 3] > 0.95) & (B[..., 3] > 0.95)
    print('check', size, 'rgb err vs UE bake', np.abs(X5[..., :3][mm] - B[..., :3][mm]).mean(0), 'alpha err', np.abs(X5[..., 3] - B[..., 3]).mean())
