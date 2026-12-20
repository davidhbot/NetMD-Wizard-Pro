# Builds aero_bg.jpg (the theme background) from a source picture:
# python make_aero_bg.py <source image>
# Resizes it to 2560 px wide and adds the glass bar behind the progress area.
import os
import sys
import numpy as np
from PIL import Image, ImageEnhance

HERE = os.path.dirname(os.path.abspath(__file__))
src = Image.open(sys.argv[1]).convert("RGB")
src = ImageEnhance.Brightness(src).enhance(1.15)   # a bit lighter behind the tinted panels
W = 2560
H = round(src.height * W / src.width)
img = src.resize((W, H), Image.LANCZOS).convert("RGBA")

BAR = int(H * 0.845)
tt = np.linspace(0, 1, H - BAR)[:, None]
gb = np.zeros((H - BAR, W, 4))
gb[..., 0] = 15 + 30 * (1 - tt)
gb[..., 1] = 100 + 45 * (1 - tt)
gb[..., 2] = 195 + 30 * (1 - tt)
gb[..., 3] = 150
gb[:3, :, :3] = 255
gb[:3, :, 3] = 170
gb[..., :3] = np.clip(gb[..., :3] + (np.exp(-tt / 0.08) * 70)[..., None], 0, 255)
img.alpha_composite(Image.fromarray(gb.astype(np.uint8), "RGBA"), (0, BAR))
img.convert("RGB").save(os.path.join(HERE, "aero_bg.jpg"), quality=88)
print(W, H)
