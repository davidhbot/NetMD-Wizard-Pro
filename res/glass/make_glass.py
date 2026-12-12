# Converts the "Glass Blue" icon set (by ptiberius, 32x32 .ico) into the
# button icons used with the Frutiger Aero theme.
# Usage: python make_glass.py "<folder with the .ico files>"
import os
import sys
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))

# button icon alias -> source icon
MAP = {
    "settings":   "Default Config",
    "devinfo":    "My Computer",
    "log":        "Default Nfo",
    "help":       "Default Help",
    "about":      "Default Application",
    "clearlist":  "Trash Empty",
    "cd":         "Audio CD",
    "cue":        "Default Text",
    "erase":      "Trash Full",
    "split":      "Phasterporia",
    "import":     "Folder Open",
    "export":     "Default Sysfile",
    "download":   "Folder Audio Files",
    "md":         "Floppy Disk",
    "disconnect": "Network Drive Offline",
    "eject":      "Removable Drive",
    "transfer":   "Default Audio",
    "lookup":     "Search",
}


def load32(path):
    im = Image.open(path)
    best = max(im.info.get("sizes", {(32, 32)}))
    im.size = best
    return im.convert("RGBA")


def main(src):
    qrc = ['<RCC>', '    <qresource prefix="/glass">']
    for alias, name in MAP.items():
        im = load32(os.path.join(src, name + ".ico"))
        im.save(os.path.join(HERE, alias + "_32.png"))
        im.resize((24, 24), Image.LANCZOS).save(os.path.join(HERE, alias + "_24.png"))
        im.resize((64, 64), Image.NEAREST).save(os.path.join(HERE, alias + "_64.png"))
        for s in (24, 32, 64):
            qrc.append('        <file alias="%s_%d">%s_%d.png</file>' % (alias, s, alias, s))
    qrc += ['    </qresource>', '</RCC>']
    with open(os.path.join(HERE, "glass.qrc"), "w", newline="\n") as f:
        f.write("\n".join(qrc) + "\n")
    print("ok", len(MAP))


if __name__ == "__main__":
    main(sys.argv[1])
