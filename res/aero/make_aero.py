# Generates the "Frutiger Aero" theme background (aero_bg.jpg) and a few
# glossy helper images. Run: python make_aero.py  (needs numpy + Pillow)
#
# Look (solarpunk Frutiger Aero): vivid azure sky with cumulus and cirrus,
# sun flare, a hazy glass city with rooftop gardens and wind turbines on the
# horizon, a lake mirroring it, a grassy meadow with a late-90s beige
# computer in the bottom left, glossy 3D bubbles and fresh green leaves.
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
W, H = 1920, 1200
rng = np.random.default_rng(2007)

y = np.linspace(0, 1, H)[:, None]
x = np.linspace(0, 1, W)[None, :]
HORIZON = 0.64


def smooth(e0, e1, v):
    t = np.clip((v - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def fractal_noise(w, h, octaves, seed):
    r = np.random.default_rng(seed)
    acc = np.zeros((h, w))
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        cells = 3 * 2 ** o
        small = r.random((cells, int(cells * w / h) + 1)).astype(np.float32)
        big = np.asarray(Image.fromarray(small, "F").resize((w, h), Image.BICUBIC))
        acc += big * amp
        tot += amp
        amp *= 0.5
    return acc / tot


def lerp3(a, b, t):
    return np.array(a) * (1 - t) + np.array(b) * t


# --- sky --------------------------------------------------------------------
ts = np.clip(y / HORIZON, 0, 1)
sky = np.where(ts < 0.55,
               lerp3((6, 82, 196), (40, 150, 236), ts / 0.55),
               lerp3((40, 150, 236), (170, 228, 255), (ts - 0.55) / 0.45))
img = np.broadcast_to(sky[:, None, :] if sky.ndim == 2 else sky, (H, W, 3)).astype(np.float64).copy()

# --- clouds -----------------------------------------------------------------
# puffy cumulus built from clusters of round puffs: each puff is lit from the
# sun (top left) and the cluster gets a flat, bluish-grey base
cover = np.zeros((H, W))
light = np.zeros((H, W))
CLOUDS = [  # centre x, base y (fractions), width px, height px
    (0.10, 0.62, 520, 190), (0.36, 0.635, 300, 110), (0.70, 0.63, 560, 210),
    (0.95, 0.60, 420, 170), (0.55, 0.30, 260, 90), (0.83, 0.22, 200, 70)]
for cx, base_y, cw, ch in CLOUDS:
    bx, by = cx * W, base_y * H
    for _ in range(int(cw / 9)):
        px = bx + rng.uniform(-0.5, 0.5) * cw
        edge = 1 - (2 * abs(px - bx) / cw) ** 2          # taller in the middle
        pr = rng.uniform(0.25, 0.55) * ch * (0.45 + 0.55 * edge)
        py = by - pr * rng.uniform(0.3, 1.0) - edge * ch * rng.uniform(0.0, 0.45)
        x0, x1 = int(max(0, px - pr - 2)), int(min(W, px + pr + 2))
        y0, y1 = int(max(0, py - pr - 2)), int(min(H, py + pr + 2))
        if x1 <= x0 or y1 <= y0:
            continue
        yy, xx = np.mgrid[y0:y1, x0:x1].astype(np.float64)
        dd = np.sqrt((xx - px) ** 2 + (yy - py) ** 2) / pr
        disc = np.clip((1 - dd) * pr / 3, 0, 1) * np.clip((by - yy) / 3 + 0.5, 0, 1)   # flat base
        lit = np.clip(1 - np.sqrt((xx - (px - pr * 0.35)) ** 2 + (yy - (py - pr * 0.45)) ** 2) / (pr * 1.25), 0, 1)
        cover[y0:y1, x0:x1] = np.maximum(cover[y0:y1, x0:x1], disc)
        light[y0:y1, x0:x1] = np.where(disc > 0.5, np.maximum(lit * disc, light[y0:y1, x0:x1] * 0.6), light[y0:y1, x0:x1])
cover = np.asarray(Image.fromarray((cover * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.6))) / 255.0
light = np.asarray(Image.fromarray((np.clip(light, 0, 1) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(6))) / 255.0
# slight wispy texture on the cloud edges
tex = fractal_noise(W, H, 5, 11)
cover *= np.clip(0.75 + (tex - 0.5) * 1.2 + cover * 0.4, 0, 1)
cover *= (y < HORIZON + 0.003)
shade = np.clip(light * 1.6, 0, 1)
cloud_col = lerp3((172, 200, 232), (255, 255, 255), shade[..., None])
img = img * (1 - cover[..., None]) + cloud_col * cover[..., None]

# --- sun + flare (top left) ------------------------------------------------
sx, sy = 0.50, 0.035
d = np.sqrt(((x - sx) * 1.6) ** 2 + (y - sy) ** 2)
img += (np.exp(-d * 9) * 255 + np.exp(-d * 2.6) * 70)[..., None] * np.array([1.0, 1.0, 0.96])
ang = np.arctan2(y - sy, (x - sx) * 1.6)
rays = (np.sin(ang * 18) * 0.5 + 0.5) ** 6 * np.exp(-d * 2.2) * 60
img += rays[..., None]

# --- high wispy cirrus streaks ----------------------------------------------
wisp_n = np.asarray(Image.fromarray((fractal_noise(W // 8, H, 5, 5) * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC)) / 255.0
wisps = smooth(0.56, 0.80, wisp_n) * np.exp(-((y - 0.22) / 0.13) ** 2) * 0.55
img = img * (1 - wisps[..., None]) + 255 * wisps[..., None]

img = np.clip(img, 0, 255).astype(np.uint8)
base = Image.fromarray(img, "RGB").convert("RGBA")
HY = int(HORIZON * H)          # horizon line in pixels


# --- solarpunk glass city on the horizon -------------------------------------
def city_layer():
    lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    towers = []
    for _ in range(46):
        cx = rng.normal(0.56, 0.13) * W
        if cx < 0.22 * W or cx > 0.92 * W:
            continue
        centre = np.exp(-((cx / W - 0.56) / 0.12) ** 2)
        h = rng.uniform(40, 110) + centre * rng.uniform(60, 250)
        w = rng.uniform(16, 44)
        towers.append((h, cx, w))
    towers.sort(key=lambda t: -t[0] * 0 - rng.random())   # random overlap order
    for h, cx, w in towers:
        x0, x1, top = cx - w / 2, cx + w / 2, HY - h
        tone = rng.uniform(0, 1)
        # white frame ...
        f_top, f_bot = (252, 254, 255), (212, 226, 238)
        for yy in range(int(top), HY + 1):
            t = (yy - top) / max(1, h)
            c = tuple(int(f_top[i] * (1 - t) + f_bot[i] * t) for i in range(3))
            d.line([(x0, yy), (x1, yy)], fill=c + (255,))
        # ... around a blue glass curtain wall
        c_top = (int(170 + 40 * tone), int(220 + 20 * tone), 255)
        c_bot = (int(60 + 40 * tone), int(140 + 30 * tone), int(205 + 20 * tone))
        gx0, gx1 = x0 + w * 0.14, x1 - w * 0.14
        for yy in range(int(top + 4), HY + 1):
            t = (yy - top) / max(1, h)
            c = tuple(int(c_top[i] * (1 - t) + c_bot[i] * t) for i in range(3))
            d.line([(gx0, yy), (gx1, yy)], fill=c + (255,))
        # lime green neon edges
        d.line([(x0, top), (x0, HY)], fill=(160, 255, 90, 255), width=2)
        d.line([(x1, top), (x1, HY)], fill=(160, 255, 90, 200), width=1)
        shape = rng.integers(0, 4)
        if shape == 0:   # rounded dome top
            d.ellipse([x0, top - w / 2, x1, top + w / 2], fill=(245, 250, 255, 255), outline=(160, 255, 90, 255))
        elif shape == 1:  # spire
            d.polygon([(cx - w * 0.15, top), (cx + w * 0.15, top), (cx, top - h * 0.18)], fill=(235, 250, 255, 255))
        elif shape == 2:  # rooftop garden
            for _ in range(6):
                rx, rr = rng.uniform(x0, x1), rng.uniform(3, 7)
                d.ellipse([rx - rr, top - rr * 1.3, rx + rr, top + rr * 0.4], fill=(70, 170, 70, 255))
        # glossy vertical highlight + faint floor lines
        d.rectangle([x0 + w * 0.15, top, x0 + w * 0.28, HY], fill=(255, 255, 255, 90))
        for fy in np.arange(top + 6, HY, 7):
            d.line([(x0, fy), (x1, fy)], fill=(255, 255, 255, 35))
        # green terraces hanging on some towers
        if rng.random() < 0.3:
            for ty in np.arange(top + rng.uniform(10, 30), HY - 8, rng.uniform(30, 55)):
                d.rectangle([x0 - 2, ty, x1 + 2, ty + 3], fill=(150, 240, 80, 235))
    # "ring garden" towers: a white column carrying stacked planted rings
    for rx, rh, rw in [(0.31, 300, 150), (0.82, 240, 120)]:
        cx = rx * W
        top = HY - rh
        d.rectangle([cx - rw * 0.12, top, cx + rw * 0.12, HY], fill=(232, 242, 250, 255))
        d.rectangle([cx - rw * 0.05, top, cx + rw * 0.05, HY], fill=(110, 175, 230, 255))
        for k, (scale, dy) in enumerate([(1.0, 0), (0.85, -34), (0.7, -64)]):
            ew, eh, ey = rw * scale, rw * scale * 0.22, top + dy
            d.ellipse([cx - ew / 2, ey - eh / 2, cx + ew / 2, ey + eh / 2 + 10], fill=(225, 238, 248, 255))
            d.ellipse([cx - ew / 2, ey - eh / 2, cx + ew / 2, ey + eh / 2], fill=(250, 253, 255, 255),
                      outline=(160, 255, 90, 255), width=2)
            for _ in range(int(ew / 7)):
                px = rng.uniform(cx - ew * 0.42, cx + ew * 0.42)
                pr = rng.uniform(4, 9)
                d.ellipse([px - pr, ey - pr * 1.6, px + pr, ey + pr * 0.2], fill=(int(rng.uniform(50, 110)), int(rng.uniform(150, 200)), 60, 255))
    # wind turbines on both sides
    for tx, th in [(0.17, 120), (0.205, 95), (0.94, 110), (0.97, 85)]:
        bx, by = tx * W, HY
        hx, hy = bx, by - th
        d.line([(bx, by), (hx, hy)], fill=(245, 250, 255, 255), width=3)
        a0 = rng.uniform(0, 2 * np.pi)
        for k in range(3):
            a = a0 + k * 2 * np.pi / 3
            d.line([(hx, hy), (hx + np.cos(a) * th * 0.45, hy + np.sin(a) * th * 0.45)], fill=(250, 252, 255, 255), width=3)
        d.ellipse([hx - 4, hy - 4, hx + 4, hy + 4], fill=(255, 255, 255, 255))
    lay = lay.filter(ImageFilter.GaussianBlur(0.7))
    # atmospheric haze: blend the city toward the sky colour
    arr = np.asarray(lay).astype(np.float64)
    arr[..., :3] = arr[..., :3] * 0.72 + np.array([185, 225, 252]) * 0.28
    return Image.fromarray(arr.astype(np.uint8), "RGBA")


city = city_layer()
base.alpha_composite(city)
img = np.asarray(base.convert("RGB")).astype(np.float64)

# --- lake in front of the city, with the city mirrored in it ---------------------
LAKE_END = 0.70
lake = (y >= HORIZON) & (y < LAKE_END + 0.03)
lt = np.clip((y - HORIZON) / (LAKE_END - HORIZON), 0, 1)
lake_col = lerp3((175, 225, 250), (70, 165, 215), lt[..., None])
refl = np.asarray(city.transpose(Image.FLIP_TOP_BOTTOM)).astype(np.float64)
shift = H - 2 * HY
refl = np.roll(refl, -shift, axis=0)
ra = refl[..., 3:4] / 255.0 * 0.45 * (1 - lt[..., None])
ripple = (np.sin(x * 900 + np.sin(y * 300) * 2) * 0.5 + 0.5)[..., None] * 0.25 + 0.75
lake_img = lake_col * (1 - ra) + refl[..., :3] * ra * ripple
img = np.where(lake[..., None], lake_img, img)
img += (np.exp(-((y - HORIZON) / 0.0025) ** 2) * 70)[..., None]

# --- grassy meadow in the foreground -------------------------------------------
gline = LAKE_END - 0.012 * np.sin(x * np.pi * 2.2 + 0.4) - 0.02 * np.exp(-((x - 0.1) / 0.18) ** 2)
gm = smooth(-0.002, 0.002, y - gline)
gt = np.clip((y - gline) / (1 - LAKE_END), 0, 1)
grass_col = lerp3((175, 225, 90), (60, 150, 45), (gt ** 0.7)[..., None])
gnoise = fractal_noise(W, H, 5, 23)[..., None]
grass_col = grass_col * (0.85 + gnoise * 0.3)
img = img * (1 - gm[..., None]) + grass_col * gm[..., None]

img = np.clip(img, 0, 255).astype(np.uint8)
base = Image.fromarray(img, "RGB").convert("RGBA")

# individual grass blades, longer and darker toward the viewer, plus flowers
gl = Image.new("RGBA", (W, H), (0, 0, 0, 0))
dg = ImageDraw.Draw(gl)
for _ in range(26000):
    bx = rng.uniform(0, W)
    t = rng.uniform(0, 1) ** 1.6
    by = (LAKE_END + t * (1 - LAKE_END) + 0.01) * H
    ln = 4 + t * 46 * rng.uniform(0.6, 1.2)
    lean = rng.normal(0.25, 0.35) * ln
    g = rng.uniform(0, 1)
    col = (int(80 + 110 * g), int(160 + 70 * g), int(40 + 40 * g), 210)
    dg.line([(bx, by), (bx + lean, by - ln)], fill=col, width=1 if t < 0.5 else 2)
for _ in range(220):
    t = rng.uniform(0.1, 1) ** 1.3
    fx, fy = rng.uniform(0, W), (LAKE_END + t * (1 - LAKE_END)) * H
    fr = 1.5 + t * 4
    dg.ellipse([fx - fr, fy - fr, fx + fr, fy + fr], fill=(255, 255, 240, 230) if rng.random() < 0.6 else (255, 225, 70, 230))
base.alpha_composite(gl)

# --- lens flare ghosts along the sun diagonal --------------------------------
fl = Image.new("RGBA", (W, H), (0, 0, 0, 0))
df = ImageDraw.Draw(fl)
for t, r, col in [(0.28, 40, (255, 255, 200, 40)), (0.42, 18, (180, 255, 200, 55)),
                  (0.55, 70, (150, 210, 255, 28)), (0.68, 26, (255, 200, 240, 40))]:
    cx = int((sx + (0.55 - sx) * t * 2) * W)
    cy = int((sy + (0.62 - sy) * t * 2) * H * 0.55)
    pts = [(cx + r * np.cos(a), cy + r * np.sin(a)) for a in np.linspace(0, 2 * np.pi, 7)[:-1] + 0.3]
    df.polygon(pts, fill=col)
fl = fl.filter(ImageFilter.GaussianBlur(3))
base = Image.alpha_composite(base, fl)


# --- late-90s beige computer sitting in the grass (bottom left) -----------------
def beige_box(d, box, radius, light=(250, 252, 254), dark=(208, 218, 228)):
    x0, y0, x1, y1 = box
    for i in range(int(y1 - y0)):
        t = i / max(1, (y1 - y0))
        c = tuple(int(light[k] * (1 - t) + dark[k] * t) for k in range(3))
        d.line([(x0 + (radius if i < radius else 0), y0 + i), (x1 - (radius if i < radius else 0), y0 + i)], fill=c + (255,))
    d.rounded_rectangle(box, radius=radius, outline=(165, 178, 190, 255), width=2)


def retro_pc():
    S = Image.new("RGBA", (640, 520), (0, 0, 0, 0))
    d = ImageDraw.Draw(S)
    # CRT body (deep back) and front bezel
    beige_box(d, (60, 20, 390, 330), 18, (232, 238, 244), (186, 198, 210))
    beige_box(d, (30, 30, 380, 350), 16)
    # screen: teal desktop, one window, taskbar
    sx0, sy0, sx1, sy1 = 64, 60, 346, 286
    d.rounded_rectangle((sx0 - 8, sy0 - 8, sx1 + 8, sy1 + 8), radius=12, fill=(70, 70, 66, 255))
    d.rectangle((sx0, sy0, sx1, sy1), fill=(0, 128, 128, 255))
    for k in range(4):   # desktop icons
        ix, iy = sx0 + 12, sy0 + 12 + k * 40
        d.rectangle((ix, iy, ix + 18, iy + 16), fill=(250, 250, 250, 255))
        d.rectangle((ix + 3, iy + 3, ix + 15, iy + 9), fill=(40, 90, 200, 255))
        d.line([(ix - 2, iy + 24), (ix + 20, iy + 24)], fill=(255, 255, 255, 255), width=2)
    wx0, wy0, wx1, wy1 = sx0 + 70, sy0 + 34, sx1 - 30, sy1 - 52
    d.rectangle((wx0, wy0, wx1, wy1), fill=(192, 192, 192, 255), outline=(255, 255, 255, 255))
    for xx in range(wx0 + 2, wx1 - 1):
        t = (xx - wx0) / (wx1 - wx0)
        d.line([(xx, wy0 + 2), (xx, wy0 + 15)], fill=(int(0 + 16 * t), int(0 + 132 * t), int(128 + 80 * t), 255))
    for k in range(3):
        bx = wx1 - 16 - k * 15
        d.rectangle((bx, wy0 + 4, bx + 11, wy0 + 13), fill=(192, 192, 192, 255), outline=(255, 255, 255, 255))
    d.rectangle((wx0 + 6, wy0 + 22, wx1 - 6, wy1 - 8), fill=(255, 255, 255, 255), outline=(128, 128, 128, 255))
    for k in range(6):
        d.line([(wx0 + 14, wy0 + 34 + k * 12), (wx0 + 14 + (wx1 - wx0 - 40) * (0.5 + 0.5 * ((k * 37) % 10) / 10), wy0 + 34 + k * 12)],
               fill=(60, 60, 60, 255), width=3)
    d.rectangle((sx0, sy1 - 22, sx1, sy1), fill=(192, 192, 192, 255))
    d.line([(sx0, sy1 - 22), (sx1, sy1 - 22)], fill=(255, 255, 255, 255))
    d.rectangle((sx0 + 4, sy1 - 18, sx0 + 58, sy1 - 4), fill=(200, 200, 200, 255), outline=(90, 90, 90, 255))
    d.line([(sx0 + 12, sy1 - 11), (sx0 + 50, sy1 - 11)], fill=(30, 30, 30, 255), width=3)
    d.rectangle((sx1 - 52, sy1 - 18, sx1 - 4, sy1 - 4), outline=(128, 128, 128, 255))
    # curved glass reflection on the screen
    gl = Image.new("L", S.size, 0)
    ImageDraw.Draw(gl).ellipse((sx0 - 160, sy0 - 230, sx1 + 40, sy0 + 95), fill=70)
    clip = Image.new("L", S.size, 0)
    ImageDraw.Draw(clip).rectangle((sx0, sy0, sx1, sy1), fill=255)
    gl = Image.fromarray((np.asarray(gl).astype(np.uint16) * np.asarray(clip) // 255).astype(np.uint8))
    S.alpha_composite(Image.merge("RGBA", (Image.new("L", S.size, 255),) * 3 + (gl,)))
    # bezel details: logo plate, power button + green LED, vents
    d.rectangle((70, 312, 150, 322), fill=(220, 228, 236, 255))
    d.ellipse((330, 308, 348, 326), fill=(230, 236, 242, 255), outline=(160, 172, 184, 255))
    d.ellipse((310, 314, 316, 320), fill=(90, 230, 90, 255))
    # stand
    beige_box(d, (140, 350, 290, 372), 6)
    beige_box(d, (110, 370, 320, 392), 8)
    # tower case to the right, with floppy and CD drive
    beige_box(d, (420, 120, 560, 470), 10)
    beige_box(d, (436, 146, 544, 176), 4, (236, 242, 248), (206, 216, 226))
    d.line([(446, 162), (534, 162)], fill=(90, 85, 70, 255), width=3)
    beige_box(d, (436, 190, 544, 214), 4, (236, 242, 248), (206, 216, 226))
    d.rectangle((470, 198, 512, 204), fill=(80, 76, 64, 255))
    d.ellipse((480, 250, 500, 270), fill=(230, 236, 242, 255), outline=(160, 172, 184, 255))
    for k in range(8):
        d.line([(448, 330 + k * 12), (532, 330 + k * 12)], fill=(180, 192, 204, 255), width=3)
    # keyboard in front
    beige_box(d, (40, 420, 380, 470), 8)
    for r in range(3):
        for c in range(16):
            kx, ky = 52 + c * 20, 428 + r * 13
            lime = (r + c) % 4 == 0 or (r == 2 and 5 <= c <= 10)
            d.rectangle((kx, ky, kx + 16, ky + 9), fill=(140, 225, 80, 255) if lime else (245, 248, 250, 255),
                        outline=(120, 160, 120, 255) if lime else (180, 190, 200, 255))
    return S


def md_player():
    """portable MiniDisc player, silver, lid with a window showing the disc"""
    S = Image.new("RGBA", (260, 200), (0, 0, 0, 0))
    d = ImageDraw.Draw(S)
    beige_box(d, (10, 30, 250, 190), 26, (238, 242, 248), (170, 182, 196))
    beige_box(d, (22, 20, 238, 168), 24, (250, 252, 255), (200, 210, 222))
    # lid window with a MiniDisc cartridge (square, metal shutter, label)
    d.rounded_rectangle((52, 34, 172, 154), radius=12, fill=(150, 200, 235, 255), outline=(120, 140, 160, 255), width=2)
    d.rounded_rectangle((62, 44, 162, 144), radius=6, fill=(40, 120, 200, 255))
    d.rectangle((92, 44, 132, 96), fill=(205, 212, 220, 255), outline=(140, 150, 160, 255))
    d.rectangle((68, 112, 156, 138), fill=(245, 250, 255, 255))
    d.line([(74, 120), (140, 120)], fill=(80, 170, 60, 255), width=3)
    d.line([(74, 129), (122, 129)], fill=(120, 130, 140, 255), width=2)
    # side LCD and buttons
    d.rounded_rectangle((184, 46, 228, 78), radius=5, fill=(150, 235, 120, 255), outline=(90, 140, 90, 255))
    d.line([(190, 56), (220, 56)], fill=(40, 90, 40, 255), width=2)
    d.line([(190, 66), (210, 66)], fill=(40, 90, 40, 255), width=2)
    for k in range(3):
        d.ellipse((186 + k * 15, 96, 198 + k * 15, 108), fill=(235, 240, 246, 255), outline=(150, 160, 172, 255))
    d.ellipse((196, 118, 216, 138), fill=(140, 225, 80, 255), outline=(90, 150, 60, 255))
    return S


pc = retro_pc()
pc = pc.resize((int(pc.width * 0.66), int(pc.height * 0.66)), Image.LANCZOS)
BAR = int(H * 0.845)          # top of the glass bar at the bottom
px, py = 50, BAR - pc.height - 14
shadow = Image.new("RGBA", (pc.width + 120, 80), (0, 0, 0, 0))
ImageDraw.Draw(shadow).ellipse((0, 10, pc.width + 110, 70), fill=(20, 60, 20, 110))
shadow = shadow.filter(ImageFilter.GaussianBlur(14))
base.alpha_composite(shadow, (px - 40, py + pc.height - 50))
base.alpha_composite(pc, (px, py))
mdp = md_player().rotate(8, expand=True, resample=Image.BICUBIC)
mdp = mdp.resize((int(mdp.width * 0.8), int(mdp.height * 0.8)), Image.LANCZOS)
mx, my = px + pc.width - 10, BAR - mdp.height - 6
sh2 = Image.new("RGBA", (mdp.width + 60, 60), (0, 0, 0, 0))
ImageDraw.Draw(sh2).ellipse((0, 8, mdp.width + 50, 52), fill=(20, 60, 20, 110))
base.alpha_composite(sh2.filter(ImageFilter.GaussianBlur(10)), (mx - 20, my + mdp.height - 40))
base.alpha_composite(mdp, (mx, my))
# a few tall grass blades in front of the computer so it sits *in* the meadow
fg = Image.new("RGBA", (W, H), (0, 0, 0, 0))
dfg = ImageDraw.Draw(fg)
for _ in range(500):
    bx = rng.uniform(px - 30, px + pc.width + 230)
    by = BAR + rng.uniform(-4, 30)
    ln = rng.uniform(15, 55)
    g = rng.uniform(0, 1)
    dfg.line([(bx, by), (bx + rng.normal(0.2, 0.4) * ln, by - ln)], fill=(int(70 + 100 * g), int(150 + 80 * g), int(40 + 30 * g), 235), width=2)
base.alpha_composite(fg)


# --- glossy 3D bubbles ------------------------------------------------------
def bubble(r):
    s = 2 * r + 4
    yy, xx = np.mgrid[0:s, 0:s].astype(np.float64)
    dx, dy = (xx - s / 2) / r, (yy - s / 2) / r
    rr = np.sqrt(dx ** 2 + dy ** 2)
    inside = rr <= 1
    rim = np.clip((rr - 0.55) / 0.45, 0, 1) ** 2.2
    alpha = (0.10 + rim * 0.75) * inside
    # iridescent tint around the rim
    ang = np.arctan2(dy, dx)
    tint = np.stack([0.85 + 0.15 * np.sin(ang * 2 + 1),
                     0.92 + 0.08 * np.sin(ang * 2 + 3),
                     1.0 + 0 * ang], -1)
    rgb = 255 * tint
    # main highlight top left
    hl = np.exp(-(((dx + 0.38) / 0.28) ** 2 + ((dy + 0.42) / 0.18) ** 2))
    # small secondary highlight bottom right
    hl2 = np.exp(-(((dx - 0.45) / 0.12) ** 2 + ((dy - 0.5) / 0.09) ** 2)) * 0.7
    alpha = np.clip(alpha + (hl + hl2) * inside, 0, 1)
    rgb = rgb * (1 - hl[..., None]) + 255 * hl[..., None]
    # antialias edge
    alpha *= np.clip((1 - rr) * r, 0, 1)
    arr = np.dstack([np.clip(rgb, 0, 255), alpha * 255]).astype(np.uint8)
    return Image.fromarray(arr, "RGBA")


for _ in range(55):
    r = int(rng.choice([rng.uniform(6, 22), rng.uniform(22, 50), rng.uniform(50, 95)], p=[0.55, 0.33, 0.12]))
    # keep big bubbles near the edges, leave the middle calmer
    while True:
        cx, cy = rng.uniform(0, W), rng.uniform(0, H)
        if r < 30 or abs(cx / W - 0.5) > 0.28 or abs(cy / H - 0.5) > 0.32:
            break
    b = bubble(r)
    blur = 0 if r < 50 else 1.2   # big = closer = slightly out of focus
    if r < 10:
        blur = 0.6
    if blur:
        b = b.filter(ImageFilter.GaussianBlur(blur))
    a = rng.uniform(0.55, 1.0)
    b.putalpha(b.getchannel("A").point(lambda p: int(p * a)))
    base.alpha_composite(b, (int(cx - r - 2), int(cy - r - 2)))


# --- close-up grass blades with dew drops (right side) -------------------------
cg = Image.new("RGBA", (W, H), (0, 0, 0, 0))
dc = ImageDraw.Draw(cg)
drops = []
for _ in range(140):
    bx = rng.uniform(0.50, 1.05) * W
    ln = rng.uniform(160, 460) * (0.5 + 0.5 * (bx / W))
    wd = rng.uniform(6, 16)
    bend = rng.normal(-0.35, 0.25) * ln
    t = np.linspace(0, 1, 24)
    cxs = bx + bend * t ** 2
    cys = H + 10 - ln * t
    half = wd * (1 - t) ** 0.9 / 2 + 0.5
    pts = [(cx - hw, cy) for cx, cy, hw in zip(cxs, cys, half)] + \
          [(cx + hw, cy) for cx, cy, hw in zip(cxs[::-1], cys[::-1], half[::-1])]
    g = rng.uniform(0, 1)
    dc.polygon(pts, fill=(int(60 + 90 * g), int(150 + 80 * g), int(30 + 40 * g), 245))
    dc.line(list(zip(cxs - half * 0.3, cys)), fill=(220, 255, 170, 110), width=1)   # light edge
    if rng.random() < 0.35:
        k = int(rng.uniform(6, 18))
        drops.append((cxs[k], cys[k], rng.uniform(4, 10)))
cg = cg.filter(ImageFilter.GaussianBlur(0.6))
base.alpha_composite(cg)
for dx, dy, dr in drops:
    b = bubble(int(dr))
    base.alpha_composite(b, (int(dx - dr - 2), int(dy - dr - 2)))


# --- fresh green leaves ------------------------------------------------------
def leaf(length, width):
    s = int(length * 1.1)
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    t = np.linspace(0, 1, 80)
    half = np.sin(np.pi * t) ** 0.8 * width / 2
    xs = 0.05 * s + t * length
    top = [(px, s / 2 - h) for px, h in zip(xs, half)]
    bot = [(px, s / 2 + h) for px, h in zip(xs[::-1], half[::-1])]
    mask = Image.new("L", (s, s), 0)
    ImageDraw.Draw(mask).polygon(top + bot, fill=255)
    yy, xx = np.mgrid[0:s, 0:s].astype(np.float64)
    g = np.clip((yy - s / 2) / (width / 2) * 0.5 + 0.5, 0, 1)   # light on top, dark below
    col = lerp3((170, 240, 90), (40, 150, 40), g[..., None])
    gloss = np.exp(-((yy - (s / 2 - width * 0.2)) / (width * 0.12)) ** 2) * 0.55
    col = col * (1 - gloss[..., None]) + 255 * gloss[..., None]
    arr = np.dstack([np.clip(col, 0, 255), np.asarray(mask)]).astype(np.uint8)
    im = Image.fromarray(arr, "RGBA")
    d = ImageDraw.Draw(im)
    d.line([(0.05 * s, s / 2), (0.05 * s + length * 0.97, s / 2)], fill=(225, 255, 190, 170), width=max(2, int(width / 22)))
    for k in range(1, 7):
        px = 0.05 * s + length * k / 7.5
        hw = np.sin(np.pi * k / 7.5) ** 0.8 * width / 2 * 0.8
        for sgn in (-1, 1):
            d.line([(px, s / 2), (px + length * 0.08, s / 2 + sgn * hw)], fill=(210, 255, 170, 90), width=2)
    return im


for (cx, cy, ln, wd, rot, blur) in [(W - 210, -40, 420, 150, -140, 1.5), (W - 60, 150, 300, 110, -105, 0.5),
                                     (W - 330, 110, 230, 85, -165, 0),
                                     (W + 40, H - 300, 380, 135, 160, 1.5), (W - 110, H - 150, 260, 95, 185, 0.4)]:
    lf = leaf(ln, wd).rotate(rot, expand=True, resample=Image.BICUBIC)
    lf = lf.filter(ImageFilter.GaussianBlur(max(blur, 0.7)))
    sh = Image.new("RGBA", lf.size, (0, 40, 80, 0))
    sh.putalpha(lf.getchannel("A").point(lambda p: p // 4))
    sh = sh.filter(ImageFilter.GaussianBlur(10))
    base.alpha_composite(sh, (int(cx - lf.width / 2 + 12), int(cy - lf.height / 2 + 16)))
    base.alpha_composite(lf, (int(cx - lf.width / 2), int(cy - lf.height / 2)))

# --- glass "player bar" along the bottom (behind the progress bars) ------------
gb = np.zeros((H - BAR, W, 4))
tt = np.linspace(0, 1, H - BAR)[:, None]
gb[..., 0] = 20 + 20 * (1 - tt)
gb[..., 1] = 70 + 50 * (1 - tt)
gb[..., 2] = 150 + 50 * (1 - tt)
gb[..., 3] = 195
gb[:3, :, :3] = 255
gb[:3, :, 3] = 170
glow = np.exp(-tt / 0.08) * 70
gb[..., :3] = np.clip(gb[..., :3] + glow[..., None], 0, 255)
base.alpha_composite(Image.fromarray(gb.astype(np.uint8), "RGBA"), (0, BAR))

base.convert("RGB").save(os.path.join(HERE, "aero_bg_scene.jpg"), quality=90)   # alternative drawn scene (aero_bg.jpg is the photo)

# small glossy arrow for combo boxes
arr = Image.new("RGBA", (24, 24), (0, 0, 0, 0))
da = ImageDraw.Draw(arr)
da.polygon([(6, 9), (18, 9), (12, 16)], fill=(255, 255, 255, 255))
arr.save(os.path.join(HERE, "aero_down.png"))


# glossy check box / radio indicators (drawn at 4x, then reduced)
def indicator(name, round_, checked):
    S = 64
    yy, xx = np.mgrid[0:S, 0:S].astype(np.float64) / S
    g = yy[..., None]
    col = lerp3((255, 255, 255), (178, 222, 248), np.clip(g * 1.4, 0, 1))
    if checked:
        col = lerp3((150, 230, 255), (20, 130, 210), g)
    gloss = (yy < 0.48) * 0.55
    col = col * (1 - gloss[..., None]) + 255 * gloss[..., None]
    mask = Image.new("L", (S, S), 0)
    dm = ImageDraw.Draw(mask)
    edge = Image.new("L", (S, S), 0)
    de = ImageDraw.Draw(edge)
    if round_:
        dm.ellipse([3, 3, S - 4, S - 4], fill=255)
        de.ellipse([3, 3, S - 4, S - 4], outline=255, width=4)
    else:
        dm.rounded_rectangle([3, 3, S - 4, S - 4], radius=14, fill=255)
        de.rounded_rectangle([3, 3, S - 4, S - 4], radius=14, outline=255, width=4)
    e = np.asarray(edge)[..., None] / 255.0
    col = col * (1 - e) + np.array((30, 110, 180)) * e
    im = Image.fromarray(np.dstack([np.clip(col, 0, 255), np.asarray(mask)]).astype(np.uint8), "RGBA")
    d = ImageDraw.Draw(im)
    if checked and round_:
        d.ellipse([22, 22, 42, 42], fill=(255, 255, 255, 255))
    elif checked:
        d.line([(16, 33), (28, 45), (49, 18)], fill=(255, 255, 255, 255), width=8, joint="curve")
    im.resize((16, 16), Image.LANCZOS).save(os.path.join(HERE, name))


for nm, rd, ck in [("aero_check_off.png", False, False), ("aero_check_on.png", False, True),
                   ("aero_radio_off.png", True, False), ("aero_radio_on.png", True, True)]:
    indicator(nm, rd, ck)
print("ok")
