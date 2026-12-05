# Generates the "skin" themes of NetMD Wizard PRO (textures, 9-slice bevel
# frames, buttons, knobs, style sheets and skins.qrc).
# All graphics are synthesized here (numpy + Pillow), no third-party artwork.
# Run: python make_skins.py
import os
from string import Template
import numpy as np
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
BW, BH = 1920, 1200
rng = np.random.default_rng(1997)


# ----------------------------------------------------------------- helpers
def fblur(a, r, passes=3):
    """float box blur (3 passes ~ gaussian)"""
    k = np.ones(2 * r + 1) / (2 * r + 1)
    for _ in range(passes):
        a = np.apply_along_axis(lambda v: np.convolve(np.pad(v, r, mode="edge"), k, "valid"), 1, a)
        a = np.apply_along_axis(lambda v: np.convolve(np.pad(v, r, mode="edge"), k, "valid"), 0, a)
    return a


def smooth_noise(h, w, scale, seed=None):
    r = np.random.default_rng(seed) if seed is not None else rng
    sh, sw = max(2, h // scale), max(2, w // scale)
    small = Image.fromarray((r.random((sh, sw)) * 255).astype(np.uint8), "L")
    return np.asarray(small.resize((w, h), Image.BICUBIC), dtype=np.float64) / 255.0


def fbm(h, w, scales=(400, 160, 64, 24), seed=0):
    acc, amp, tot = np.zeros((h, w)), 1.0, 0.0
    for i, s in enumerate(scales):
        acc += smooth_noise(h, w, s, seed + i) * amp
        tot += amp
        amp *= 0.5
    return acc / tot


def shade(height, light=(-0.55, -0.7, 1.0), strength=1.0):
    gy, gx = np.gradient(height * strength)
    n = np.dstack([-gx, -gy, np.ones_like(height)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    L = np.array(light, dtype=np.float64)
    L /= np.linalg.norm(L)
    return np.clip((n * L).sum(axis=2), 0, 1)


def rr_depth(w, h, r):
    """distance from the edge, inside a rounded rect (negative outside)"""
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float64)
    cx, cy = (w - 1) / 2, (h - 1) / 2
    qx = np.abs(xx - cx) - (w / 2 - r)
    qy = np.abs(yy - cy) - (h / 2 - r)
    outside = np.sqrt(np.maximum(qx, 0) ** 2 + np.maximum(qy, 0) ** 2) + np.minimum(np.maximum(qx, qy), 0) - r
    return -outside


def colorize(sh, base, contrast, spec, spec_pow):
    base = np.array(base, dtype=np.float64)
    col = base[None, None, :] * (1 - contrast + contrast * 1.25 * sh[..., None])
    col += 255 * spec * (sh ** spec_pow)[..., None]
    return col


def save_rgba(rgb, alpha, path, ss=1):
    arr = np.dstack([np.clip(rgb, 0, 255), np.clip(alpha, 0, 255)]).astype(np.uint8)
    im = Image.fromarray(arr, "RGBA")
    if ss > 1:
        im = im.resize((im.width // ss, im.height // ss), Image.LANCZOS)
    im.save(path)


def bevel(path, w, h, r, border, base, kind="rim", center=None, contrast=0.8,
          spec=0.35, spec_pow=18, noise=0.0, invert=False, rivets=None, ss=4):
    """9-slice friendly bevel: 'rim' = raised frame around a flat center,
       'pillow' = raised button, 'dome' = round knob"""
    W, H, R, B = w * ss, h * ss, r * ss, border * ss
    d = rr_depth(W, H, R)
    t = np.clip(d / B, 0, 1)
    if kind == "rim":
        height = np.sin(np.pi * t) * (d < B)
    elif kind == "pillow":
        height = 0.5 - 0.5 * np.cos(np.pi * t)
    else:  # dome
        rad = np.clip(1 - d / (min(W, H) / 2), 0, 1)
        height = np.sqrt(np.clip(1 - rad ** 2, 0, 1))
    if invert:
        height = -height
    sh = shade(height * B * 0.9, strength=1.0)
    rgb = colorize(sh, base, contrast, spec, spec_pow)
    if noise:
        n = (rng.random((H, W)) - 0.5) * noise
        n = np.asarray(Image.fromarray(((n + 0.5) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(ss * 0.4)),
                       dtype=np.float64) / 255 - 0.5
        rgb += n[..., None] * 90
    alpha = np.clip(d + 1, 0, 1) * 255
    if kind == "rim" and center is not None:
        inner = d >= B
        c = np.array(center, dtype=np.float64)
        rgb[inner] = rgb[inner] * 0.15 + c[:3] * 0.85
        alpha = np.where(inner, c[3], alpha)
        # thin dark line where the frame meets the center (recess)
        edge = (d >= B - ss * 1.2) & (d < B)
        rgb[edge] *= 0.45
    if rivets:
        for (rx, ry) in rivets:
            px, py = rx * ss, ry * ss
            yy, xx = np.mgrid[0:H, 0:W]
            rr = np.sqrt((xx - px) ** 2 + (yy - py) ** 2) / (2.6 * ss)
            m = rr < 1
            dome = np.sqrt(np.clip(1 - rr ** 2, 0, 1))
            s2 = shade(dome * 3 * ss)
            rc = colorize(s2, base, 0.9, 0.6, 12)
            rgb[m] = rc[m]
    save_rgba(rgb, alpha, path, ss)


def arrow(path, color):
    ss = 4
    im = Image.new("RGBA", (24 * ss, 24 * ss), (0, 0, 0, 0))
    from PIL import ImageDraw
    ImageDraw.Draw(im).polygon([(6 * ss, 9 * ss), (18 * ss, 9 * ss), (12 * ss, 16 * ss)], fill=color)
    im.resize((24, 24), Image.LANCZOS).save(path)


def metaballs(h, w, balls):
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float64)
    f = np.zeros((h, w))
    for (bx, by, br) in balls:
        f += br ** 2 / ((xx - bx) ** 2 + (yy - by) ** 2 + 1)
    return f


# ----------------------------------------------------------- backgrounds
def bg_industrial(path):
    H, W = BH, BW
    streak = smooth_noise(H, W // 24, 1, 11)
    streak = np.asarray(Image.fromarray((streak * 255).astype(np.uint8)).resize((W, H), Image.BILINEAR),
                        dtype=np.float64) / 255
    fine = rng.random((H, W))
    fine = np.asarray(Image.fromarray((fine * 255).astype(np.uint8)).filter(ImageFilter.BoxBlur(0)).resize(
        (W // 6, H)).resize((W, H), Image.BILINEAR), dtype=np.float64) / 255
    grime = fbm(H, W, (500, 200, 60), 5)
    v = 0.72 + 0.25 * streak + 0.15 * fine - 0.35 * (grime - 0.5)
    col = np.array([92, 95, 88])[None, None, :] * v[..., None]
    # plates with seams and rivets
    yy, xx = np.mgrid[0:H, 0:W]
    for sx in range(0, W, 480):
        col[:, sx:sx + 3] *= 0.35
        col[:, sx + 3:sx + 5] *= 1.35
    for sy in range(0, H, 400):
        col[sy:sy + 3] *= 0.35
        col[sy + 3:sy + 5] *= 1.35
    for sx in range(0, W + 1, 480):
        for sy in range(0, H + 1, 400):
            for (ox, oy) in [(14, 14), (-14, 14), (14, -14), (-14, -14)]:
                px, py = sx + ox, sy + oy
                if 0 < px < W and 0 < py < H:
                    y0, y1, x0, x1 = max(0, py - 9), min(H, py + 9), max(0, px - 9), min(W, px + 9)
                    ry = (yy[y0:y1, x0:x1] - py) / 6.0
                    rx = (xx[y0:y1, x0:x1] - px) / 6.0
                    rr = np.sqrt(rx ** 2 + ry ** 2)
                    m = rr < 1
                    lit = np.clip(0.6 - 0.5 * (rx + ry), 0, 1.4)
                    patch = col[y0:y1, x0:x1]
                    patch[m] = (np.array([150, 150, 140])[None, :] * lit[m][:, None])
    # vignette
    d = np.sqrt(((xx / W) - 0.5) ** 2 + ((yy / H) - 0.5) ** 2)
    col *= (1.05 - 0.6 * d)[..., None]
    Image.fromarray(np.clip(col, 0, 255).astype(np.uint8)).save(path, quality=90)


def chrome_surface(f, thr, base, contrast=1.0):
    height = np.tanh(np.clip(f - thr, 0, None) * 0.45)
    height = fblur(height, 4)
    sh = shade(height * 70)
    # chrome: banded environment reflection
    env = 0.5 + 0.5 * np.sin(sh * 7.5 - 1.2)
    col = np.array(base)[None, None, :] * (0.25 + 0.95 * env[..., None]) + 255 * 0.5 * (sh ** 30)[..., None]
    mask = np.clip((f - thr) * 25, 0, 1)
    return col, mask


def bg_matrix(path):
    H, W = BH, BW
    yy, xx = np.mgrid[0:H, 0:W]
    col = np.zeros((H, W, 3))
    # faint green grid / scan lines
    col[..., 1] += 10 * ((yy % 4) == 0) + 22 * ((xx % 48) == 0) + 22 * ((yy % 48) == 0)
    glow = np.exp(-(((xx - W * 0.5) / (W * 0.45)) ** 2 + ((yy - H * 0.5) / (H * 0.4)) ** 2))
    col[..., 1] += 30 * glow
    # chrome blobs along the top and the bottom
    balls = []
    for i in range(14):
        balls.append((rng.uniform(-100, W + 100), rng.uniform(-80, 90), rng.uniform(70, 150)))
        balls.append((rng.uniform(-100, W + 100), rng.uniform(H + 40, H + 110), rng.uniform(50, 90)))
    for i in range(3):
        balls.append((rng.uniform(-80, 0), rng.uniform(0, H * 0.6), rng.uniform(50, 90)))
        balls.append((rng.uniform(W, W + 80), rng.uniform(0, H * 0.6), rng.uniform(50, 90)))
    f = metaballs(H, W, balls)
    c, m = chrome_surface(f, 1.0, [215, 220, 222])
    col = col * (1 - m[..., None]) + c * m[..., None]
    Image.fromarray(np.clip(col, 0, 255).astype(np.uint8)).save(path, quality=90)


def bg_mint(path):
    H, W = BH, BW
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float64)
    t = yy / H
    col = (np.array([176, 222, 190]) * (1 - t)[..., None] + np.array([92, 158, 116]) * t[..., None])
    # brushed sheen
    sheen = smooth_noise(H, W // 30, 1, 21)
    sheen = np.asarray(Image.fromarray((sheen * 255).astype(np.uint8)).resize((W, H), Image.BILINEAR),
                       dtype=np.float64) / 255
    col *= (0.9 + 0.12 * sheen)[..., None]
    # diagonal light bands
    for off, wdt, a in [(0.25, 0.06, 40), (0.55, 0.12, 25), (0.8, 0.04, 35)]:
        dd = (xx / W + yy / H * 0.6) - off * 1.6
        col += (a * np.exp(-(dd / wdt) ** 2))[..., None]
    balls = [(rng.uniform(0, W), rng.uniform(H - 60, H + 60), rng.uniform(80, 140)) for _ in range(10)]
    balls += [(rng.uniform(W * 0.7, W + 50), rng.uniform(-60, 60), rng.uniform(80, 150)) for _ in range(6)]
    f = metaballs(H, W, balls)
    c, m = chrome_surface(f, 1.0, [200, 235, 212])
    col = col * (1 - m[..., None] * 0.85) + c * m[..., None] * 0.85
    Image.fromarray(np.clip(col, 0, 255).astype(np.uint8)).save(path, quality=90)


def bg_biomech(path):
    H, W = BH, BW
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float64)
    warp = fbm(H, W, (600, 260, 90), 31)
    warp2 = fbm(H, W, (500, 180), 41)
    # bundles of organic tubes / ribs
    u = xx / W * 9 + warp * 7
    v = yy / H * 14 + warp2 * 9
    tubes = np.abs(np.sin(u * np.pi)) ** 0.6
    ribs = np.abs(np.sin(v * np.pi + np.sin(u * 2) * 1.2)) ** 0.5
    height = tubes * 0.7 + ribs * 0.45 + fbm(H, W, (60, 24, 10), 51) * 0.25
    sh = shade(height * 26)
    bronze = np.array([150, 118, 84])
    teal = np.array([70, 110, 122])
    mix = np.clip(smooth_noise(H, W, 300, 61) * 1.6 - 0.3, 0, 1)
    base = bronze[None, None, :] * (1 - mix[..., None]) + teal[None, None, :] * mix[..., None]
    col = base * (0.18 + 0.95 * sh[..., None]) + 255 * 0.35 * (sh ** 25)[..., None]
    d = np.sqrt(((xx / W) - 0.5) ** 2 + ((yy / H) - 0.5) ** 2)
    col *= (1.0 - 0.7 * d)[..., None]
    Image.fromarray(np.clip(col * 0.85, 0, 255).astype(np.uint8)).save(path, quality=90)


# ----------------------------------------------------------------- themes
THEMES = {
    "industrial": dict(
        bg=bg_industrial,
        metal=[140, 142, 132], btn=[156, 156, 146], noise=0.35, contrast=0.75, spec=0.25, spec_pow=14,
        center=[44, 48, 42, 238], rivets=True,
        vars=dict(font="Segoe UI", lcd_font="Consolas", text="#d9d6c3", btn_text="#1c1c18",
                  btn_text_dis="#6c6d66", lcd_bg="#1b231b", lcd_text="#a9c48f", lcd_alt="#202a20",
                  sel_bg="#4d6b3c", sel_text="#eaf6d6", accent="#c8b07a", hdr1="#6b6d64", hdr2="#45473f",
                  hdr_text="#e6e2cc", input_bg="#161d16", input_text="#b9d39c", disabled="#7c7d74",
                  dlg1="#5b5d55", dlg2="#3c3e38", chunk1="#b5d27c", chunk2="#5d7a35", groove="#141914",
                  title_bg="#1b231b", border="#2a2c27")),
    "matrix": dict(
        bg=bg_matrix,
        metal=[205, 210, 214], btn=[70, 74, 78], noise=0.0, contrast=1.0, spec=0.55, spec_pow=10,
        center=[3, 9, 3, 240], rivets=False, chrome=True,
        vars=dict(font="Segoe UI", lcd_font="Lucida Console", text="#3cff28", btn_text="#46ff3a",
                  btn_text_dis="#3f9a37", lcd_bg="#000000", lcd_text="#33ff33", lcd_alt="#031203",
                  sel_bg="#0c4d0c", sel_text="#b4ffaa", accent="#46ff3a", hdr1="#2a2d2e", hdr2="#0e0f10",
                  hdr_text="#46ff3a", input_bg="#020802", input_text="#46ff3a", disabled="#2f6b2a",
                  dlg1="#1a1c1d", dlg2="#050605", chunk1="#b4ff9a", chunk2="#139813", groove="#000000",
                  title_bg="#000000", border="#9aa0a4")),
    "mint": dict(
        bg=bg_mint,
        metal=[180, 220, 194], btn=[196, 230, 206], noise=0.0, contrast=0.85, spec=0.5, spec_pow=12,
        center=[126, 180, 145, 215], rivets=False, chrome=True,
        vars=dict(font="Segoe UI", lcd_font="Segoe UI", text="#12301c", btn_text="#1d3d28",
                  btn_text_dis="#7f9c88", lcd_bg="#4f8f63", lcd_text="#f2fff5", lcd_alt="#58996c",
                  sel_bg="#2a6340", sel_text="#ffffff", accent="#0f4d26", hdr1="#e0f4e6", hdr2="#a9d4b6",
                  hdr_text="#1d3d28", input_bg="#eaf8ee", input_text="#12301c", disabled="#6f8f79",
                  dlg1="#d4eddd", dlg2="#9fcfb0", chunk1="#e4fff0", chunk2="#3f9a5c", groove="#2e5a3c",
                  title_bg="#2f6b43", title_text="#eafff1", border="#5c8f6c")),
    "biomech": dict(
        bg=bg_biomech,
        metal=[150, 120, 86], btn=[118, 104, 86], noise=0.25, contrast=0.85, spec=0.4, spec_pow=16,
        center=[14, 22, 26, 232], rivets=False,
        vars=dict(font="Segoe UI", lcd_font="Segoe UI", text="#a9c6d4", btn_text="#e2eef4",
                  btn_text_dis="#a39d90", lcd_bg="#0b1316", lcd_text="#9cc3d5", lcd_alt="#101b1f",
                  sel_bg="#2e4c5c", sel_text="#e2f2fa", accent="#d0a878", hdr1="#4a3d2e", hdr2="#241d15",
                  hdr_text="#d8c4a4", input_bg="#0d1619", input_text="#a9c6d4", disabled="#5b6a70",
                  dlg1="#3a3129", dlg2="#17130f", chunk1="#a8e2f5", chunk2="#2f6f88", groove="#081012",
                  title_bg="#0b1316", border="#5a4632")),
}

QSS = Template(open(os.path.join(HERE, "skin_template.qss"), encoding="utf-8").read())


def build(name, t):
    out = os.path.join(HERE, name)
    os.makedirs(out, exist_ok=True)
    t["bg"](os.path.join(out, "bg.jpg"))
    rv = [(9, 9), (55, 9), (9, 55), (55, 55)] if t.get("rivets") else None
    common = dict(contrast=t["contrast"], spec=t["spec"], spec_pow=t["spec_pow"], noise=t["noise"])
    # panel frame: 64x64, 16 px border
    bevel(os.path.join(out, "panel.png"), 64, 64, 12, 14, t["metal"], "rim", center=t["center"],
          rivets=rv, **common)
    # buttons: 48x28, 8 px border
    bevel(os.path.join(out, "button.png"), 48, 28, 7, 8, t["btn"], "pillow", **common)
    lit = [min(255, c * 1.18 + 12) for c in t["btn"]]
    bevel(os.path.join(out, "button_hover.png"), 48, 28, 7, 8, lit, "pillow", **common)
    dark = [c * 0.8 for c in t["btn"]]
    bevel(os.path.join(out, "button_pressed.png"), 48, 28, 7, 8, dark, "pillow", invert=True, **common)
    dis = [c * 0.7 + 30 for c in t["btn"]]
    bevel(os.path.join(out, "button_disabled.png"), 48, 28, 7, 8, dis, "pillow",
          contrast=0.4, spec=0.05, spec_pow=8, noise=0)
    bevel(os.path.join(out, "knob.png"), 18, 18, 9, 9, t["metal"], "dome", **common)
    arrow(os.path.join(out, "down.png"), t["vars"]["btn_text"])
    v = dict(t["vars"])
    v.setdefault("title_text", v["accent"])
    v["p"] = ":/skins/" + name
    with open(os.path.join(out, "theme.qss"), "w", encoding="utf-8", newline="\n") as f:
        f.write(QSS.substitute(v))


files = ["bg.jpg", "panel.png", "button.png", "button_hover.png", "button_pressed.png",
         "button_disabled.png", "knob.png", "down.png", "theme.qss"]
qrc = ["<RCC>"]
for name, t in THEMES.items():
    build(name, t)
    qrc.append('    <qresource prefix="/skins/%s">' % name)
    for f in files:
        alias = f.split(".")[0] if f != "theme.qss" else f
        qrc.append('        <file alias="%s">%s/%s</file>' % (alias, name, f))
    qrc.append("    </qresource>")
    print("built", name)
qrc.append("</RCC>")
open(os.path.join(HERE, "skins.qrc"), "w", newline="\n").write("\n".join(qrc) + "\n")
