# Glass bubble icons for the player buttons of the Aero theme:
# green bubble + white play, grey bubble + white pause, clear bubble + white stop.
# Drawn at 4x, then reduced. Run: python make_aero_glyphs.py
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
S, OUT = 128, 32
C = S / 2
R = S / 2 - 6


def bubble(top, mid, bottom, alpha):
    y, x = np.mgrid[0:S, 0:S].astype(float)
    d = np.hypot(x - C, y - C) / R
    t = np.clip((y - (C - R)) / (2 * R), 0, 1)[..., None]
    col = np.where(t < 0.5, top + (mid - top) * (t / 0.5), mid + (bottom - mid) * ((t - 0.5) / 0.5))
    a = np.clip((1 - d) * R, 0, 1) * alpha
    # brighter rim
    rim = np.clip((d - 0.82) / 0.18, 0, 1) * (d <= 1)
    col = col + (255 - col) * rim[..., None] * 0.35
    img = np.dstack([col, a * 255]).clip(0, 255).astype(np.uint8)
    im = Image.fromarray(img, "RGBA")
    # glossy highlight on the top half
    hl = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(hl).ellipse((C - R * 0.72, C - R * 0.92, C + R * 0.72, C - R * 0.05), fill=(255, 255, 255, 120))
    hl = hl.filter(ImageFilter.GaussianBlur(3))
    im.alpha_composite(hl)
    return im


def glyph(im, draw):
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    draw(ImageDraw.Draw(sh), (0, 40, 90, 150), 4)
    im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(4)))
    draw(ImageDraw.Draw(im), (255, 255, 255, 255), 0)
    return im


def save(im, name):
    im.resize((OUT, OUT), Image.LANCZOS).save(os.path.join(HERE, name))


green = [np.array(c, float) for c in ((214, 255, 170), (88, 214, 52), (150, 245, 96))]
grey = [np.array(c, float) for c in ((236, 240, 244), (150, 160, 172), (196, 204, 214))]
clear = [np.array(c, float) for c in ((240, 250, 255), (120, 200, 250), (170, 225, 255))]

play = lambda d, c, o: d.polygon([(50, 38 + o), (50, 90 + o), (94, 64 + o)], fill=c)
pause = lambda d, c, o: (d.rounded_rectangle((42, 40 + o, 58, 88 + o), 4, fill=c),
                         d.rounded_rectangle((70, 40 + o, 86, 88 + o), 4, fill=c))
stop = lambda d, c, o: d.rounded_rectangle((44, 44 + o, 84, 84 + o), 8, fill=c)

save(glyph(bubble(*green, 0.95), play), "aero_play.png")
save(glyph(bubble(*grey, 0.90), pause), "aero_pause.png")
save(glyph(bubble(*clear, 0.45), stop), "aero_stop.png")
print("ok")
