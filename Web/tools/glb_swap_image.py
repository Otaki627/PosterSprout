# python glb_swap_image.py <in.glb> <out.glb> <material name> <new webp>
import json, struct, sys
src, dst, matname, newimg = sys.argv[1:5]
b = open(src, 'rb').read()
jl = struct.unpack_from('<I', b, 12)[0]; j = json.loads(b[20:20 + jl])
off = 20 + jl; bl = struct.unpack_from('<I', b, off)[0]; binc = b[off + 8: off + 8 + bl]
mat = next(m for m in j['materials'] if m.get('name') == matname)
t = j['textures'][mat['pbrMetallicRoughness']['baseColorTexture']['index']]
srci = t.get('source')
if srci is None: srci = t['extensions']['EXT_texture_webp']['source']
users = [k for k, m in enumerate(j['materials']) for tt in [m.get('pbrMetallicRoughness', {}).get('baseColorTexture')] if tt and (j['textures'][tt['index']].get('source', j['textures'][tt['index']].get('extensions', {}).get('EXT_texture_webp', {}).get('source')) == srci)]
print('image', srci, j['images'][srci].get('mimeType'), 'used by materials', [j['materials'][k]['name'] for k in users])
target_bv = j['images'][srci]['bufferView']
data = open(newimg, 'rb').read()
# rebuild the binary chunk: every bufferView in order of offset, the target replaced (4-byte aligned)
order = sorted(range(len(j['bufferViews'])), key=lambda i: j['bufferViews'][i].get('byteOffset', 0))
out = bytearray(); newoff = {}
for i in order:
    bv = j['bufferViews'][i]
    chunk = data if i == target_bv else binc[bv.get('byteOffset', 0): bv.get('byteOffset', 0) + bv['byteLength']]
    while len(out) % 4: out.append(0)
    newoff[i] = (len(out), len(chunk)); out += chunk
while len(out) % 4: out.append(0)
for i, (o, n) in newoff.items(): j['bufferViews'][i]['byteOffset'] = o; j['bufferViews'][i]['byteLength'] = n
j['buffers'][0]['byteLength'] = len(out)
j['images'][srci]['mimeType'] = 'image/webp'
js = json.dumps(j, separators=(',', ':')).encode()
while len(js) % 4: js += b' '
total = 12 + 8 + len(js) + 8 + len(out)
open(dst, 'wb').write(struct.pack('<III', 0x46546C67, 2, total) + struct.pack('<II', len(js), 0x4E4F534A) + js + struct.pack('<II', len(out), 0x004E4942) + bytes(out))
print(src, len(b), '->', dst, total)
