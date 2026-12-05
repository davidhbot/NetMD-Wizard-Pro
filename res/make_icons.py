# Generates the MiniDisc toolbar icons (eject, disconnect, split, import, export).
# Run: python make_icons.py  (needs Pillow). Output: 128x128 RGBA PNGs next to this script.
from PIL import Image, ImageDraw
import os

S = 4            # supersampling
N = 128 * S      # canvas size
HERE = os.path.dirname(os.path.abspath(__file__))
WHITE = (255, 255, 255, 255)


def canvas():
    return Image.new("RGBA", (N, N), (0, 0, 0, 0))


def tile(d, color, shade):
    """rounded square with a darker lower edge (2000s glossy-flat look)"""
    m = 6 * S
    d.rounded_rectangle([m, m + 4 * S, N - m, N - m], radius=26 * S, fill=shade)
    d.rounded_rectangle([m, m, N - m, N - m - 4 * S], radius=26 * S, fill=color)


def p(*xy):
    return [v * S for v in xy]


def save(img, name):
    img.resize((128, 128), Image.LANCZOS).save(os.path.join(HERE, name))


# --- eject: blue tile, white triangle + bar
img = canvas(); d = ImageDraw.Draw(img)
tile(d, (30, 136, 229, 255), (21, 101, 192, 255))
d.polygon(p(64, 28, 102, 72, 26, 72), fill=WHITE)
d.rounded_rectangle(p(26, 82, 102, 98), radius=3 * S, fill=WHITE)
save(img, "eject.png")

# --- disconnect: red tile, two plug halves pulled apart + spark gap
img = canvas(); d = ImageDraw.Draw(img)
tile(d, (229, 57, 53, 255), (183, 28, 28, 255))
# left: plug with pins
d.rounded_rectangle(p(16, 50, 46, 78), radius=5 * S, fill=WHITE)
d.rectangle(p(46, 54, 56, 59), fill=WHITE)
d.rectangle(p(46, 69, 56, 74), fill=WHITE)
d.rectangle(p(6, 60, 16, 68), fill=WHITE)
# right: socket
d.rounded_rectangle(p(76, 50, 106, 78), radius=5 * S, fill=WHITE)
d.rectangle(p(68, 52, 76, 76), fill=WHITE)
d.rectangle(p(106, 60, 122, 68), fill=WHITE)
# gap marks
for (x1, y1, x2, y2) in [(62, 30, 58, 42), (62, 98, 58, 86), (70, 34, 76, 44), (70, 94, 76, 84)]:
    d.line(p(x1, y1, x2, y2), fill=WHITE, width=4 * S)
save(img, "disconnect.png")

# --- split: purple tile, white bar cut into 3 tracks + scissors-like cut marks
img = canvas(); d = ImageDraw.Draw(img)
tile(d, (142, 36, 170, 255), (106, 27, 154, 255))
segs = [(18, 44), (50, 76), (82, 110)]
for (a, b) in segs:
    d.rounded_rectangle(p(a, 52, b, 76), radius=4 * S, fill=WHITE)
for x in (47, 79):
    d.polygon(p(x - 6, 30, x + 6, 30, x, 42), fill=(255, 213, 79, 255))
    d.polygon(p(x - 6, 98, x + 6, 98, x, 86), fill=(255, 213, 79, 255))
save(img, "split.png")


def document(d, color):
    d.polygon(p(30, 18, 76, 18, 98, 40, 98, 110, 30, 110), fill=WHITE)
    d.polygon(p(76, 18, 76, 40, 98, 40), fill=(220, 220, 220, 255))
    for y in (52, 64, 76):
        d.rectangle(p(40, y, 70, y + 5), fill=color)


# --- import: green tile, document + arrow coming in (down)
img = canvas(); d = ImageDraw.Draw(img)
tile(d, (67, 160, 71, 255), (46, 125, 50, 255))
document(d, (165, 214, 167, 255))
arrow = (255, 179, 0, 255)
d.rectangle(p(78, 50, 92, 78), fill=arrow)
d.polygon(p(68, 76, 102, 76, 85, 100), fill=arrow)
save(img, "import.png")

# --- export: orange tile, document + arrow going out (up)
img = canvas(); d = ImageDraw.Draw(img)
tile(d, (251, 140, 0, 255), (230, 81, 0, 255))
document(d, (255, 204, 128, 255))
arrow = (30, 136, 229, 255)
d.rectangle(p(78, 72, 92, 100), fill=arrow)
d.polygon(p(68, 74, 102, 74, 85, 50), fill=arrow)
save(img, "export.png")


# --- player: play / pause / stop (green / amber / grey round tiles)
def round_tile(d, color, shade):
    m = 6 * S
    d.ellipse([m, m + 4 * S, N - m, N - m], fill=shade)
    d.ellipse([m, m, N - m, N - m - 4 * S], fill=color)


img = canvas(); d = ImageDraw.Draw(img)
round_tile(d, (67, 160, 71, 255), (46, 125, 50, 255))
d.polygon(p(48, 34, 96, 62, 48, 90), fill=WHITE)
save(img, "play.png")

img = canvas(); d = ImageDraw.Draw(img)
round_tile(d, (255, 160, 0, 255), (230, 120, 0, 255))
d.rounded_rectangle(p(40, 36, 56, 88), radius=3 * S, fill=WHITE)
d.rounded_rectangle(p(72, 36, 88, 88), radius=3 * S, fill=WHITE)
save(img, "pause.png")

img = canvas(); d = ImageDraw.Draw(img)
round_tile(d, (97, 97, 97, 255), (66, 66, 66, 255))
d.rounded_rectangle(p(40, 38, 88, 86), radius=4 * S, fill=WHITE)
save(img, "stop.png")

# --- download from MD: teal tile, arrow down into a tray
img = canvas(); d = ImageDraw.Draw(img)
tile(d, (0, 151, 167, 255), (0, 105, 120, 255))
d.rectangle(p(56, 22, 72, 62), fill=WHITE)
d.polygon(p(38, 58, 90, 58, 64, 86), fill=WHITE)
d.rounded_rectangle(p(24, 80, 34, 104), radius=3 * S, fill=WHITE)
d.rounded_rectangle(p(94, 80, 104, 104), radius=3 * S, fill=WHITE)
d.rounded_rectangle(p(24, 94, 104, 104), radius=3 * S, fill=WHITE)
save(img, "download.png")

# --- erase MD: dark red tile, white disc with a cross
img = canvas(); d = ImageDraw.Draw(img)
tile(d, (198, 40, 40, 255), (142, 22, 22, 255))
d.ellipse(p(20, 18, 100, 98), fill=WHITE)
d.ellipse(p(50, 48, 70, 68), fill=(198, 40, 40, 255))
cross = (255, 213, 79, 255)
d.ellipse(p(70, 66, 114, 110), fill=(142, 22, 22, 255))
d.line(p(80, 76, 104, 100), fill=cross, width=7 * S)
d.line(p(104, 76, 80, 100), fill=cross, width=7 * S)
save(img, "erase.png")

# --- recorder info: slate tile, white recorder body with a disc slot + "i" badge
img = canvas(); d = ImageDraw.Draw(img)
tile(d, (84, 110, 122, 255), (55, 71, 79, 255))
d.rounded_rectangle(p(16, 34, 100, 94), radius=8 * S, fill=WHITE)
d.rectangle(p(26, 46, 74, 52), fill=(84, 110, 122, 255))
d.ellipse(p(28, 62, 50, 84), fill=(84, 110, 122, 255))
d.ellipse(p(70, 66, 118, 114), fill=(30, 136, 229, 255))
d.ellipse(p(90, 74, 98, 82), fill=WHITE)
d.rounded_rectangle(p(90, 86, 98, 106), radius=2 * S, fill=WHITE)
save(img, "devinfo.png")

# --- clear list: grey tile, white list lines + red cross
img = canvas(); d = ImageDraw.Draw(img)
tile(d, (117, 117, 117, 255), (80, 80, 80, 255))
for y in (30, 50, 70, 90):
    d.rounded_rectangle(p(20, y, 84, y + 10), radius=3 * S, fill=WHITE)
d.ellipse(p(66, 64, 116, 114), fill=(229, 57, 53, 255))
d.line(p(80, 78, 102, 100), fill=WHITE, width=7 * S)
d.line(p(102, 78, 80, 100), fill=WHITE, width=7 * S)
save(img, "clearlist.png")
