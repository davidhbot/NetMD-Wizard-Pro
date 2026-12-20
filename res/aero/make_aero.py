# Generates the "Frutiger Aero" theme background (aero_bg.jpg) and a few
# glossy helper images. Run: python make_aero.py  (needs numpy + Pillow)
#
# Look: vivid azure sky with puffy cumulus clouds, sun flare top left,
# soft green hills on the horizon, clear turquoise water with caustics,
# glossy 3D bubbles and a few fresh green leaves in the corners.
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

# --- horizon hills -----------------------------------------------------------
hill = HORIZON - 0.035 * np.exp(-((x - 0.22) / 0.16) ** 2) - 0.022 * np.exp(-((x - 0.74) / 0.12) ** 2) - 0.012
hm = smooth(-0.004, 0.004, y - hill) * (y < HORIZON + 0.02)
hill_col = lerp3((150, 225, 95), (60, 170, 70), np.clip((y - hill) / 0.05, 0, 1)[..., None])
img = img * (1 - hm[..., None]) + hill_col * hm[..., None]

# --- water ------------------------------------------------------------------
wt = np.clip((y - HORIZON) / (1 - HORIZON), 0, 1)
water = (y >= HORIZON)
wcol = lerp3((120, 220, 235), (0, 140, 190), (wt ** 0.8)[..., None])
# sky reflection near the horizon
wcol = wcol * (1 - np.exp(-wt * 8)[..., None] * 0.35) + np.array([210, 245, 255]) * np.exp(-wt * 8)[..., None] * 0.35
u, v = x * 30, (y - HORIZON) * 30 / (0.25 + wt)
c = np.sin(u * 1.3 + np.sin(v * 0.9) * 2.1) + np.sin(v * 1.1 + np.sin(u * 0.7) * 2.3) + np.sin((u + v) * 0.8)
caustic = np.clip(1 - np.abs(c) / 0.55, 0, 1) ** 3 * (0.25 + wt) * 70
wimg = wcol + caustic[..., None]
img = np.where(water[..., None], wimg, img)
# bright surface line
img += (np.exp(-((y - HORIZON) / 0.004) ** 2) * 90)[..., None]

# --- glossy swooshes --------------------------------------------------------
for k, (amp, off, width, col, strength) in enumerate([
        (0.05, 0.80, 0.020, (255, 255, 255), 0.55),
        (0.07, 0.86, 0.045, (130, 235, 150), 0.40),
        (0.04, 0.83, 0.006, (255, 255, 255), 0.85)]):
    curve = off + amp * np.sin(x * np.pi * 1.2 + 0.6 + k * 0.5)
    bnd = np.exp(-((y - curve) / width) ** 2) * strength
    img = img * (1 - bnd[..., None]) + np.array(col) * bnd[..., None]

# soft white haze in the centre so the UI panels read well
haze = np.exp(-(((x - 0.5) / 0.38) ** 2 + ((y - 0.52) / 0.42) ** 2)) * 0.10
img = img * (1 - haze[..., None]) + 255 * haze[..., None]

img = np.clip(img, 0, 255).astype(np.uint8)
base = Image.fromarray(img, "RGB").convert("RGBA")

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
                                     (-60, H - 260, 380, 135, 25, 1.5), (60, H - 120, 260, 95, 5, 0.4)]:
    lf = leaf(ln, wd).rotate(rot, expand=True, resample=Image.BICUBIC)
    lf = lf.filter(ImageFilter.GaussianBlur(max(blur, 0.7)))
    sh = Image.new("RGBA", lf.size, (0, 40, 80, 0))
    sh.putalpha(lf.getchannel("A").point(lambda p: p // 4))
    sh = sh.filter(ImageFilter.GaussianBlur(10))
    base.alpha_composite(sh, (int(cx - lf.width / 2 + 12), int(cy - lf.height / 2 + 16)))
    base.alpha_composite(lf, (int(cx - lf.width / 2), int(cy - lf.height / 2)))

base.convert("RGB").save(os.path.join(HERE, "aero_bg.jpg"), quality=90)

# small glossy arrow for combo boxes
arr = Image.new("RGBA", (24, 24), (0, 0, 0, 0))
da = ImageDraw.Draw(arr)
da.polygon([(6, 9), (18, 9), (12, 16)], fill=(30, 90, 160, 255))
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
