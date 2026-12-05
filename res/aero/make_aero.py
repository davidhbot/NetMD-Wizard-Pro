# Generates the "Frutiger Aero" theme background (aero_bg.png) and a few
# glossy helper images. Run: python make_aero.py  (needs numpy + Pillow)
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
W, H = 1920, 1200
rng = np.random.default_rng(26)

y = np.linspace(0, 1, H)[:, None]
x = np.linspace(0, 1, W)[None, :]

# sky: deep azure at the top, bright cyan in the middle, aqua-green at the bottom
top = np.array([38, 120, 208])
mid = np.array([150, 214, 246])
bot = np.array([196, 238, 222])
t1 = np.clip(y / 0.55, 0, 1)
t2 = np.clip((y - 0.55) / 0.45, 0, 1)
sky = (top * (1 - t1) + mid * t1) * (y < 0.55) + (mid * (1 - t2) + bot * t2) * (y >= 0.55)
img = np.broadcast_to(sky[:, None, :], (H, W, 3)).astype(np.float64).copy()

# sun glow top right
d = np.sqrt(((x - 0.82) * 1.6) ** 2 + (y - 0.08) ** 2)
img += (np.exp(-d * 4.0) * 120)[..., None] * np.array([1.0, 1.0, 0.95])

# light rays from the sun
ang = np.arctan2(y - 0.08, (x - 0.82) * 1.6)
rays = (np.sin(ang * 14) * 0.5 + 0.5) ** 3 * np.exp(-d * 1.8) * 30
img += rays[..., None]

# green aurora swooshes (curved bands)
for k, (amp, off, width, col, strength) in enumerate([
        (0.10, 0.62, 0.035, (120, 220, 120), 0.55),
        (0.08, 0.70, 0.05, (90, 200, 170), 0.45),
        (0.06, 0.76, 0.02, (255, 255, 255), 0.55)]):
    curve = off + amp * np.sin(x * np.pi * 1.3 + k * 0.9)
    band = np.exp(-((y - curve) / width) ** 2) * strength
    img = img * (1 - band[..., None]) + np.array(col) * band[..., None]

# water at the bottom with soft ripples
water = np.clip((y - 0.82) / 0.18, 0, 1)
ripple = (np.sin(x * 90 + np.sin(y * 40) * 3 + y * 180) * 0.5 + 0.5) * water * 18
img = img * (1 - water[..., None] * 0.35) + np.array([40, 150, 200]) * water[..., None] * 0.35
img += ripple[..., None]

img = np.clip(img, 0, 255).astype(np.uint8)
base = Image.fromarray(img, "RGB").convert("RGBA")

# bokeh bubbles
over = Image.new("RGBA", (W, H), (0, 0, 0, 0))
dr = ImageDraw.Draw(over)
for _ in range(70):
    r = int(rng.uniform(6, 60))
    cx = int(rng.uniform(0, W))
    cy = int(rng.uniform(0, H * 0.95))
    a = int(rng.uniform(18, 60))
    dr.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 255, 255, a // 2), outline=(255, 255, 255, a))
    # highlight
    hr = max(2, r // 3)
    dr.ellipse([cx - r // 2 - hr, cy - r // 2 - hr, cx - r // 2 + hr, cy - r // 2 + hr], fill=(255, 255, 255, a + 30))
over = over.filter(ImageFilter.GaussianBlur(1.5))
base = Image.alpha_composite(base, over)

base = base.filter(ImageFilter.GaussianBlur(0.8))

base.convert("RGB").save(os.path.join(HERE, "aero_bg.jpg"), quality=90)

# small glossy arrow for combo boxes
arr = Image.new("RGBA", (24, 24), (0, 0, 0, 0))
da = ImageDraw.Draw(arr)
da.polygon([(6, 9), (18, 9), (12, 16)], fill=(30, 90, 160, 255))
arr.save(os.path.join(HERE, "aero_down.png"))
print("ok")
