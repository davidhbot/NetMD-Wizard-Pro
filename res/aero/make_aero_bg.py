# Builds aero_bg.jpg (the theme background) from a source picture:
# python make_aero_bg.py <source image>
# Resizes it to 2560 px wide. (The glass band at the bottom is a QFrame, #bottomBar in aero.qss.)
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

img.convert("RGB").save(os.path.join(HERE, "aero_bg.jpg"), quality=88)
print(W, H)
