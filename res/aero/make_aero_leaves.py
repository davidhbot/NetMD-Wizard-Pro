# Wait animation of the Aero theme: three glossy leaves whirling around.
# Writes a strip of frames side by side (PNG: soft edges on the glass band,
# a GIF has none). Drawn at 4x, then reduced. Run: python make_aero_leaves.py
import math
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
FRAMES, OUT, K = 24, 96, 4      # the leaves are alike: 1/3 turn closes the loop
S = OUT * K


def leaf(length, width):
    """one leaf, tip up, with a darker half, a vein and a gloss"""
    w, h = int(length * 1.2), int(length * 1.2)
    n = 60
    ts = [i / n for i in range(n + 1)]
    half = [width / 2 * math.sin(math.pi * t ** 0.8) ** 0.9 if 0 < t < 1 else 0 for t in ts]
    ys = [h / 2 + length / 2 - length * t for t in ts]
    left = [(w / 2 - x, y) for x, y in zip(half, ys)]
    right = [(w / 2 + x, y) for x, y in zip(half, ys)]
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).polygon(left + right[::-1], fill=255)

    y, x = np.mgrid[0:h, 0:w].astype(float)
    t = np.clip((h / 2 + length / 2 - y) / length, 0, 1)[..., None]
    base, tip = np.array((46, 158, 30.)), np.array((196, 246, 84.))
    col = base + (tip - base) * t
    col = np.where((x > w / 2)[..., None], col * 0.80, col)
    im = Image.fromarray(np.dstack([col, np.array(mask)]).clip(0, 255).astype(np.uint8), "RGBA")

    d = ImageDraw.Draw(im)
    d.line([(w / 2, h / 2 + length * 0.56), (w / 2, h / 2 - length * 0.36)], fill=(240, 255, 205, 255), width=int(length * 0.035))
    gloss = Image.new("L", (w, h), 0)
    ImageDraw.Draw(gloss).ellipse((w / 2 - width * 0.38, h / 2 - length * 0.28, w / 2 - width * 0.08, h / 2 + length * 0.18), fill=150)
    gloss = gloss.filter(ImageFilter.GaussianBlur(length * 0.03))
    im.alpha_composite(Image.merge("RGBA", [Image.new("L", (w, h), 255)] * 3 + [gloss]))
    return im


LEAF = leaf(S * 0.44, S * 0.25)
strip = Image.new("RGBA", (OUT * FRAMES, OUT), (0, 0, 0, 0))
for f in range(FRAMES):
    part = f / FRAMES
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    # each leaf tumbles while it flies: it gets narrower and wider again
    flip = 0.72 + 0.28 * math.cos(2 * math.pi * part)
    one = LEAF.resize((max(1, int(LEAF.width * flip)), LEAF.height), Image.LANCZOS)
    for k in range(3):
        a = 120 * (k + part)                                # clockwise from the top
        r = S * 0.265
        cx = S / 2 + r * math.sin(math.radians(a))
        cy = S / 2 - r * math.cos(math.radians(a))
        rot = one.rotate(-(a + 62), Image.BICUBIC, expand=True)   # tip leads the flight
        im.alpha_composite(rot, (int(cx - rot.width / 2), int(cy - rot.height / 2)))
    sh = Image.new("RGBA", (S, S), (0, 40, 70, 0))
    sh.putalpha(im.getchannel("A").filter(ImageFilter.GaussianBlur(S * 0.015)).point(lambda v: v * 0.45))
    full = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    full.alpha_composite(sh, (0, int(S * 0.015)))
    full.alpha_composite(im)
    strip.paste(full.resize((OUT, OUT), Image.LANCZOS), (f * OUT, 0))

strip.save(os.path.join(HERE, "aero_leaves.png"), optimize=True)
print("ok")
