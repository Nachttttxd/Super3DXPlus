"""The game folder's mods/ (build.py package and setup): the folders mods are put in, each with its README.txt and template.

    python tools/modkit.py <game folder> [<data folder>]

mods/nameplate/: a picture there takes the race's name plate's place (src/hud.c nameplate_mod). template.png is an outline of the plate's
shape and of where the game draws on it (class, title, name, speed, power), on a transparent background, four times the plate's size; the
plate's own picture is not in it. The game skips any file whose name starts with "template". Files the player put there are never touched.
"""
import os
import struct
import sys

SCALE = 4
PLATE = (204, 64)  # cons_p_speed_waku
# what src/hud.c draw_plate puts on the plate, in the plate's pixels: (label, x0, y0, x1, y1)
AREAS = [
    ("CLASS", 20, 3, 68, 19),
    ("TITLE", 71, 3, 184, 19),
    ("SPEED", 7, 24, 85, 60),
    ("km/h", 72, 40, 108, 56),
    ("NAME", 71, 22, 167, 40),
    ("POWER / GRADE", 110, 40, 186, 56),
]

README = """NAMEPLATE MOD
=============

Replace the name plate shown at the bottom right of the screen during races
(the one with your class, title, name, speed and horsepower) with your own picture.

How to:
1. Make a picture 816 x 256 pixels (any size works, but it is stretched to that shape).
   PNG keeps transparency; JPG works too.
2. Use template.png in this folder as a guide: it shows the plate's outline and where
   the game draws the class, title, name, speed and power on top of your picture.
   Draw on a new layer and leave the template out of the final picture.
3. Save it in this folder with any name that does not start with "template",
   for example my_plate.png.
4. Start the game. Your picture is used in every race.

If there are several pictures here, the first by name is used.
To go back to the normal plate, move your picture out of this folder.
log.txt (in the save folder) says which picture was loaded, or why one was not.
"""


def plate_mask(data_dir):
    """the plate's opacity (204 x 64, 0..255) from data/hud.bin, or None"""
    path = os.path.join(data_dir, "hud.bin") if data_dir else ""
    if not path or not os.path.isfile(path):
        return None
    with open(path, "rb") as f:
        if f.read(4) != b"WHD1":
            return None
        n = struct.unpack("<I", f.read(4))[0]
        for _ in range(n):
            name = f.read(32).split(b"\0")[0]
            w, h = struct.unpack("<2I", f.read(8))
            px = f.read(w * h * 4)
            if name == b"cons_p_speed_waku" and len(px) == w * h * 4:
                return w, h, px[3::4]
    return None


def nameplate_template(out, data_dir=None):
    from PIL import Image, ImageDraw, ImageFilter, ImageFont
    W, H = PLATE[0] * SCALE, PLATE[1] * SCALE
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    m = plate_mask(data_dir)
    if m:  # the plate's edge alone: where its opacity crosses half, a line (none of its picture)
        mw, mh, alpha = m
        mask = Image.frombytes("L", (mw, mh), bytes(alpha)).resize((W, H), Image.BILINEAR).point(lambda a: 255 if a >= 128 else 0)
        line = mask.filter(ImageFilter.MaxFilter(5))  # (grown by 2, less the shrunk: a ring 4 pixels wide on the edge)
        line.paste(0, mask=mask.filter(ImageFilter.MinFilter(5)))
        img.paste((255, 255, 255, 255), mask=line)
    else:
        ImageDraw.Draw(img).rectangle([1, 1, W - 2, H - 2], outline=(255, 255, 255, 255), width=3)
    d = ImageDraw.Draw(img)
    try:
        font = ImageFont.truetype("arial.ttf", 18)
    except Exception:
        font = ImageFont.load_default()
    for label, x0, y0, x1, y1 in AREAS:
        r = [x0 * SCALE, y0 * SCALE, x1 * SCALE - 1, y1 * SCALE - 1]
        for i in range(r[0], r[2], 12):  # dashed edges
            d.line([i, r[1], min(i + 6, r[2]), r[1]], fill=(0, 220, 255, 255), width=2)
            d.line([i, r[3], min(i + 6, r[2]), r[3]], fill=(0, 220, 255, 255), width=2)
        for j in range(r[1], r[3], 12):
            d.line([r[0], j, r[0], min(j + 6, r[3])], fill=(0, 220, 255, 255), width=2)
            d.line([r[2], j, r[2], min(j + 6, r[3])], fill=(0, 220, 255, 255), width=2)
        d.text((r[0] + 6, r[1] + 4), label, fill=(255, 230, 0, 255), font=font)
    img.save(out)


def make_mods(game_dir, data_dir=None):
    """mods/nameplate/ with README.txt and template.png (made again; the player's own files stay)"""
    np_dir = os.path.join(game_dir, "mods", "nameplate")
    os.makedirs(np_dir, exist_ok=True)
    open(os.path.join(np_dir, "README.txt"), "w", newline="\r\n" if os.name == "nt" else "\n").write(README)
    nameplate_template(os.path.join(np_dir, "template.png"), data_dir)
    return np_dir


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    print("made", make_mods(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else os.path.join(sys.argv[1], "data")))
