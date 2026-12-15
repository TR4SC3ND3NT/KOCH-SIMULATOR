# Recolours the CC0 Grab3D city bus to KOCH dark blue and writes a new GLB (in: city-bus.glb, out: koch-bus.glb).
import io, json, struct, sys
import numpy as np
from PIL import Image

src, dst = sys.argv[1], sys.argv[2]
b = open(src, 'rb').read()
jl, _ = struct.unpack('<II', b[12:20]); js = json.loads(b[20:20 + jl])
o = 20 + jl; bl, _ = struct.unpack('<II', b[o:o + 8]); binary = b[o + 8:o + 8 + bl]
views = [binary[v.get('byteOffset', 0):v.get('byteOffset', 0) + v['byteLength']] for v in js['bufferViews']]

NAVY = np.array([0.105, 0.165, 0.270])  # sRGB ~ #1B2A45
rng = np.random.default_rng(7)
for im in js['images']:
    if 'basecolor' not in (im.get('name') or ''):
        continue
    img = Image.open(io.BytesIO(views[im['bufferView']])).convert('RGB')
    a = np.asarray(img).astype(np.float32) / 255.0
    r, g, bb = a[..., 0], a[..., 1], a[..., 2]
    blue = (bb > r + 0.15) & (bb > g + 0.05)            # the sky-blue paint, not the white roof or black trim
    lum = (0.3 * r + 0.59 * g + 0.11 * bb)[..., None]
    shade = lum / max(lum[blue].mean(), 1e-3)            # keep the panel shading
    painted = np.clip(NAVY * shade, 0, 1)
    out = a.copy(); out[blue] = painted[blue]
    # light grime: low-frequency noise darkening, stronger low on the panels (v grows downward in UV space here)
    h, w = out.shape[:2]
    noise = np.asarray(Image.fromarray((rng.random((h // 256, w // 256)) * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC)) / 255.0
    out *= (0.96 + 0.04 * noise)[..., None]
    white = (r > 0.85) & (g > 0.85) & (bb > 0.85)
    out[white] *= 0.93                                   # paint-white, not pure white
    buf = io.BytesIO(); Image.fromarray((np.clip(out, 0, 1) * 255).astype(np.uint8)).save(buf, 'JPEG', quality=92)
    views[im['bufferView']] = buf.getvalue()
    Image.fromarray((np.clip(out, 0, 1) * 255).astype(np.uint8)).resize((512, 512)).save(dst + '.preview.jpg')

for m in js['materials']:
    pbr = m.get('pbrMetallicRoughness', {})
    if 'paint_sky' in m.get('name', '') and 'baseColorFactor' in pbr:
        pbr['baseColorFactor'] = [0.011, 0.023, 0.063, 1.0]   # linear navy for the hub caps / panels without texture

# rebuild the binary chunk with the new view sizes (4-byte aligned)
blob = bytearray()
for i, data in enumerate(views):
    while len(blob) % 4:
        blob.append(0)
    js['bufferViews'][i]['byteOffset'] = len(blob)
    js['bufferViews'][i]['byteLength'] = len(data)
    blob += data
while len(blob) % 4:
    blob.append(0)
js['buffers'][0]['byteLength'] = len(blob)
jb = json.dumps(js, separators=(',', ':')).encode()
while len(jb) % 4:
    jb += b' '
total = 12 + 8 + len(jb) + 8 + len(blob)
with open(dst, 'wb') as f:
    f.write(struct.pack('<4sII', b'glTF', 2, total))
    f.write(struct.pack('<II', len(jb), 0x4E4F534A)); f.write(jb)
    f.write(struct.pack('<II', len(blob), 0x004E4942)); f.write(blob)
print('wrote', dst, total)

