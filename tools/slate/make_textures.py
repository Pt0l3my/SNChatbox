"""Textures of the resonance slate (SNChatbox 1.14.0), drawn from scratch: Dwemer bronze for the body, a dark glass
screen with glowing message rows. Writes uncompressed 32-bit DDS files with a full mip chain, plus PNG previews.

Usage: python3 make_textures.py OUT_TEXTURE_FOLDER [PREVIEW_FOLDER]"""
import math, os, struct, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

OUT = sys.argv[1]
PREV = sys.argv[2] if len(sys.argv) > 2 else None
os.makedirs(OUT, exist_ok=True)
if PREV:
    os.makedirs(PREV, exist_ok=True)
rng = np.random.default_rng(1401)
N = 512


def save_dds(img, path):
    """RGBA PIL image -> DDS (A8R8G8B8, mipmapped)."""
    img = img.convert('RGBA')
    w, h = img.size
    mips = []
    cur = img
    while True:
        a = np.asarray(cur, dtype=np.uint8)
        mips.append(a[:, :, [2, 1, 0, 3]].tobytes())   # BGRA
        if cur.size == (1, 1):
            break
        cur = cur.resize((max(1, cur.size[0] // 2), max(1, cur.size[1] // 2)), Image.LANCZOS)
    flags = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000   # caps, height, width, pitch, pixelformat, mipmapcount
    header = struct.pack('<4sIIIIIII44x', b'DDS ', 124, flags, h, w, w * 4, 0, len(mips))
    pf = struct.pack('<IIIIIIII', 32, 0x41, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)   # RGB | alpha
    caps = struct.pack('<IIII12x', 0x1000 | 0x400000 | 0x8, 0, 0, 0)   # texture, mipmap, complex
    with open(path, 'wb') as f:
        f.write(header + pf + caps)
        for m in mips:
            f.write(m)


def blur(a, r):
    im = Image.fromarray(np.clip(a * 255, 0, 255).astype(np.uint8))
    return np.asarray(im.filter(ImageFilter.GaussianBlur(r)), dtype=np.float32) / 255.0


# ---------------------------------------------------------------- bronze body: height map of the engraving
yy, xx = np.mgrid[0:N, 0:N].astype(np.float32) / (N - 1)
height = Image.new('L', (N, N), 128)
d = ImageDraw.Draw(height)
m = N * 0.06
# a raised frame, a sunken channel inside it, then the field
d.rounded_rectangle([m, m, N - m, N - m], radius=int(N * 0.08), outline=200, width=int(N * 0.02))
d.rounded_rectangle([m * 1.9, m * 1.9, N - m * 1.9, N - m * 1.9], radius=int(N * 0.06), outline=70, width=int(N * 0.012))
cx, cy = N / 2, N / 2
# the resonance seal: rings and spokes, Dwemer-like angular cuts
for r, v, wdt in ((N * 0.30, 190, 7), (N * 0.24, 70, 5), (N * 0.16, 200, 9), (N * 0.08, 60, 6)):
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=v, width=wdt)
for k in range(12):
    a = k * math.pi / 6
    r0, r1 = N * 0.165, N * 0.235
    d.line([cx + math.cos(a) * r0, cy + math.sin(a) * r0, cx + math.cos(a) * r1, cy + math.sin(a) * r1], fill=60, width=6)
for k in range(4):   # chevrons pointing at the seal
    a = k * math.pi / 2 + math.pi / 4
    for s in (0.36, 0.40):
        p = [(cx + math.cos(a) * N * s, cy + math.sin(a) * N * s),
             (cx + math.cos(a + 0.18) * N * (s + 0.05), cy + math.sin(a + 0.18) * N * (s + 0.05)),
             (cx + math.cos(a - 0.18) * N * (s + 0.05), cy + math.sin(a - 0.18) * N * (s + 0.05))]
        d.line([p[1], p[0], p[2]], fill=65, width=5)
for (px, py) in ((m * 1.35, m * 1.35), (N - m * 1.35, m * 1.35), (m * 1.35, N - m * 1.35), (N - m * 1.35, N - m * 1.35)):
    r = N * 0.018   # rivets
    d.ellipse([px - r, py - r, px + r, py + r], fill=230)
# a band of glyph marks along the top (the sides' texture rows)
for i in range(18):
    x0 = N * 0.12 + i * N * 0.042
    h = (i * 7) % 5
    d.rectangle([x0, N * 0.015, x0 + N * 0.018, N * 0.03 + h], fill=70)
hmap = np.asarray(height, dtype=np.float32) / 255.0
hmap = blur(hmap, 1.2)

# brushed metal noise and wear
noise = rng.random((N, N)).astype(np.float32)
brushed = np.asarray(Image.fromarray((noise * 255).astype(np.uint8)).filter(ImageFilter.BoxBlur(1)).resize((N, N)), dtype=np.float32) / 255.0
streak = np.repeat(rng.random((N, 1)).astype(np.float32), N, axis=1)
streak = blur(streak, 0.8)
wear = blur(rng.random((N, N)).astype(np.float32), 12)

groove = np.clip((0.5 - hmap) * 4.0, 0, 1)   # sunken parts
raised = np.clip((hmap - 0.5) * 4.0, 0, 1)
base_dark = np.array([0.20, 0.13, 0.06])
base_light = np.array([0.78, 0.56, 0.30])
tarnish = blur(rng.random((N, N)).astype(np.float32), 40)
scratch = Image.new('L', (N, N), 0)   # fine scratches catch the light
sd = ImageDraw.Draw(scratch)
for _ in range(140):
    x0, y0 = rng.random() * N, rng.random() * N
    a = rng.random() * math.pi
    ln_ = 10 + rng.random() * 60
    sd.line([x0, y0, x0 + math.cos(a) * ln_, y0 + math.sin(a) * ln_], fill=int(60 + rng.random() * 120), width=1)
scratch = np.asarray(scratch, dtype=np.float32) / 255.0
t = 0.30 + 0.22 * brushed + 0.12 * streak + 0.25 * wear - 0.35 * tarnish + 0.35 * raised - 0.55 * groove + 0.25 * scratch
t = np.clip(t, 0, 1)[..., None]
color = base_dark * (1 - t) + base_light * t
patina = np.array([0.20, 0.42, 0.36])
color = color * (1 - 0.45 * groove[..., None]) + patina * (0.45 * groove[..., None]) * (0.6 + 0.4 * wear[..., None])
diffuse = Image.fromarray(np.clip(np.dstack([color, np.ones((N, N))]) * 255, 0, 255).astype(np.uint8), 'RGBA')

# normal map from the height (DirectX convention, green down), specular in alpha
gx = np.zeros_like(hmap)
gy = np.zeros_like(hmap)
gx[:, 1:-1] = hmap[:, 2:] - hmap[:, :-2]
gy[1:-1, :] = hmap[2:, :] - hmap[:-2, :]
strength = 6.0
nx, ny, nz = -gx * strength, gy * strength, np.ones_like(hmap)
ln = np.sqrt(nx * nx + ny * ny + nz * nz)
nx, ny, nz = nx / ln, ny / ln, nz / ln
spec = np.clip(0.55 + 0.25 * raised - 0.35 * groove + 0.1 * brushed, 0, 1)
normal = Image.fromarray(np.clip(np.dstack([(nx + 1) / 2, (ny + 1) / 2, (nz + 1) / 2, spec]) * 255, 0, 255).astype(np.uint8), 'RGBA')

# ---------------------------------------------------------------- screen: dark glass and glowing rows
SW, SH = 256, 512
glass = np.zeros((SH, SW, 3), dtype=np.float32)
gy2, gx2 = np.mgrid[0:SH, 0:SW].astype(np.float32)
v = 1.0 - 0.5 * (((gx2 / SW - 0.5) ** 2) * 2 + ((gy2 / SH - 0.5) ** 2) * 2)
glass[..., 0] = 0.015 * v
glass[..., 1] = 0.05 * v
glass[..., 2] = 0.08 * v
screen_d = Image.fromarray(np.clip(np.dstack([glass, np.ones((SH, SW))]) * 255, 0, 255).astype(np.uint8), 'RGBA')

glow = Image.new('RGB', (SW, SH), (0, 0, 0))
g = ImageDraw.Draw(glow)
cyan, soft, amber = (90, 220, 255), (40, 120, 170), (255, 190, 90)
g.rounded_rectangle([14, 14, SW - 14, 52], radius=10, outline=soft, width=2)   # header with a cog
cxg, cyg = 36, 33
for k in range(8):
    a = k * math.pi / 4
    g.line([cxg + math.cos(a) * 7, cyg + math.sin(a) * 7, cxg + math.cos(a) * 11, cyg + math.sin(a) * 11], fill=cyan, width=3)
g.ellipse([cxg - 6, cyg - 6, cxg + 6, cyg + 6], outline=cyan, width=2)
g.rounded_rectangle([56, 27, 150, 39], radius=5, fill=cyan)
rows = [(0, 150), (1, 110), (0, 190), (0, 90), (1, 160), (0, 120), (1, 70), (0, 175), (1, 130)]
y = 70
for side, length in rows:   # message bubbles: theirs on the left, a reply on the right
    hgt = 30
    if side == 0:
        g.rounded_rectangle([18, y, 18 + length, y + hgt], radius=11, outline=cyan, width=2)
        g.rounded_rectangle([28, y + 9, 28 + length * 0.7, y + 15], radius=3, fill=soft)
        g.rounded_rectangle([28, y + 18, 28 + length * 0.45, y + 22], radius=2, fill=soft)
        g.ellipse([20, y - 8, 30, y + 2], fill=amber)
    else:
        g.rounded_rectangle([SW - 18 - length, y, SW - 18, y + hgt], radius=11, fill=(30, 90, 130), outline=cyan, width=2)
        g.rounded_rectangle([SW - 8 - length, y + 11, SW - 30, y + 17], radius=3, fill=cyan)
    y += hgt + 16
g.rounded_rectangle([14, SH - 46, SW - 14, SH - 16], radius=12, outline=cyan, width=2)   # the line being typed
g.rectangle([28, SH - 36, 30, SH - 26], fill=cyan)
glow = glow.filter(ImageFilter.GaussianBlur(0.6))
halo = glow.filter(ImageFilter.GaussianBlur(5))
glow = Image.fromarray(np.clip(np.asarray(glow, dtype=np.float32) + 0.6 * np.asarray(halo, dtype=np.float32), 0, 255).astype(np.uint8)).convert('RGBA')
flat = Image.new('RGBA', (64, 64), (128, 128, 255, 200))   # the glass is flat and shiny

save_dds(diffuse, os.path.join(OUT, 'slate_d.dds'))
save_dds(normal, os.path.join(OUT, 'slate_n.dds'))
save_dds(screen_d, os.path.join(OUT, 'slate_screen_d.dds'))
save_dds(flat, os.path.join(OUT, 'slate_screen_n.dds'))
save_dds(glow, os.path.join(OUT, 'slate_screen_g.dds'))
if PREV:
    diffuse.save(os.path.join(PREV, 'slate_d.png'))
    normal.save(os.path.join(PREV, 'slate_n.png'))
    screen_d.save(os.path.join(PREV, 'slate_screen_d.png'))
    glow.save(os.path.join(PREV, 'slate_screen_g.png'))
print('textures written to', OUT)
