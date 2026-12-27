#!/usr/bin/env python3
"""menu_extra.bin: the port's own menu art, baked in seconds (menu.bin takes up to 45 minutes).

The player (src/anm.c extra_load) reads it after menu.bin: same sprite table ("WMN3", count, then id / w / h / zsize / pixels), no
animations. A sprite whose id menu.bin already has takes its place ("extras win"); the others are added. Without the file, or a
sprite, menu.c falls back to its drawn discs and text. It is checked against the menu.bin beside it, which must be the same version's: an update
(build.py seed_work_data) puts the build's own there first. (Changed with that, issue 155: every build makes this file again on its next update.)

  EX_DISC_BASE + k   the selectors' discs (256 x 256, in the mode discs' style, tools/vsdiscs.py): the pictogram box and title
  EX_TITLE_BASE + k  the selectors' top bar titles (512 x 64, the arcade's title layout, tools/headline.py)
  OPTION_TEXT_BASE + 10   "Game options" (replaces the title menu.bin has until it is regenerated)

  NAME_GLYPH1_BASE + k  the card's name characters in the game's font 1 (white, 20 px cells: the race plates' name), from the arcade's own
                        sheets: the build's game folder is needed for these (its `main` and sprites)

    python3 tools/extrapack.py <the build's game folder> <out menu_extra.bin> [font.otf]
"""
import json
import math
import os
import struct
import sys
import zlib

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import headline  # noqa: E402
from wmmtaddr import lang  # noqa: E402
import vsdiscs  # noqa: E402

EX_DISC_BASE, EX_TITLE_BASE, OPTION_TEXT_BASE, NAME_GLYPH1_BASE = 116000, 116100, 101900, 108100  # (EX_DISC and EX_TITLE were 110000 and 110100: the Japan build's title glyphs, TITLE_GLYPH1_BASE + k up to 1573, covered them, and the titles' キ and グ drew as the red C and S of an English picture, issue 38; src/menu.c ex_at takes either)
# main menu, settings, tuning option (menu.c draw_selmenu TEXT[][])
DISCS = ["Play", "Settings", "Exit", "Game", "Controls", "Sound", "Stock", "Hell's\nTuning",
         # the mode select (8..10), the car's settings (11..14) and the delete question (15, 16)
         "Solo", "Versus\nbattle", "Car\nsettings", "Transmission", "Customize", "Meter\n& BGM", "Delete\ncar", "Keep", "Delete",
         # the customize select (17, 18), the online lobby's GARAGE (19, 20), the PAINT discs (21..23, issue 120)
         "Dress-up\nparts", "Paint\ncolor", "Change\ncar", "Customize\ncar", "Body color\n(Factory)", "Body color\n(Special)", "Roll cage\ncolor",
         # the main menu's EXTRAS (24: menu.c EX_DISC_EXTRAS), the open box (box)
         "Extras"]
# index = menu.c's sel_menu - 1 (main, settings, starting point, transmission, mode, car settings, delete), then the solo game select's
TITLES = ["Please select an option", "Settings", "Select your starting point", "Select transmission", "Please select an option", "Car settings",
          "Delete this car?", "Customize", "Select game mode"]
# the versus select's three discs (menu.c VS_DISC, VS_DISC_LINE): LAN, Direct connect (a room code, the old "Server"), Server browser (the online
# services' list of public games), in vsdiscs.py's style, and the line under each; EX_DISC_BASE + 40 + k and + 50 + k
# (text only, left to right: menu.h MENU_VS_DISC_KIND)
VS_DISCS = [("LAN\nversus", 1, "Race players on the same Wi-Fi network."),
            ("Server\nbrowser", 4, "Find a public game online and join it."),
            ("Direct\nconnect", 3, "Host a game, or join one by its room code.")]
CLASS_BASE = 107200  # (menu.c CARD_CLASS; CARD_CLASSP is 100 on)
TEN_BGM_BASE = 116200  # (the 10 out run's soundtracks' names, menu.c EX_TENBGM)
OPTION_TITLE_ID = OPTION_TEXT_BASE + 10
# the roll cage's colours (issue 120: src/menu.c EX_CAGE_NAME, EX_CAGE_SWATCH; render.c CAGE_RGB, the same order): names in font 0 as the colour select's,
# swatches the arcade's silver chip (the Evo III's third colour) in each colour, or the arcade's own chip of the R32 special paint it is; the first is the
# body's own (its swatch the car's colour)
CAGE_NAME_BASE, CAGE_SWATCH_BASE = 116300, 116320
CAGE_COLORS = [("Body color", None), ("Black", (22, 22, 24)), ("Gray", (115, 118, 122)), ("White", (228, 228, 226)), ("Red", (172, 18, 20)),
               ("Orange metallic", (255, 143, 18), "menu_p_car_col_bnr32_09.png"), ("Yellow", (226, 176, 12)),
               ("Green 3 metallic", (42, 162, 116), "menu_p_car_col_bnr32_13.png"), ("Light teal", (0, 255, 234)),
               ("Light purple", (114, 5, 176), "menu_p_car_col_bnr32_11.png")]
CAGE_CHIP = "menu_p_car_col_ce9a_03.png"


def cage_swatch(src, rgb):
    """the silver chip recoloured: its shading about its body's middle grey kept, the highlights toward white"""
    path = os.path.join(src, CAGE_CHIP)
    if not os.path.isfile(path):  # (a dump without it: a plain rounded chip)
        im = Image.new("RGBA", (128, 64), (0, 0, 0, 0))
        ImageDraw.Draw(im).rounded_rectangle((32, 17, 95, 48), radius=5, fill=rgb + (255,))
        return im
    chip = Image.open(path).convert("RGBA")
    lum = sorted((p[0] + p[1] + p[2]) / 3 for p in list(zip(*[iter(chip.tobytes())] * 4)) if p[3] > 250)
    mid = lum[len(lum) // 2] if lum else 150.0
    out = Image.new("RGBA", chip.size)
    px = []
    for r, g, b, a in list(zip(*[iter(chip.tobytes())] * 4)):
        L = (r + g + b) / 3
        if L <= mid:
            px.append(tuple(min(255, round(c * L / mid)) for c in rgb) + (a,))
        else:
            t = (L - mid) / max(1.0, 255 - mid)
            px.append(tuple(min(255, round(c + (255 - c) * t)) for c in rgb) + (a,))
    out.putdata(px)
    return out
OPTION_TITLE = "Game options"
SS = vsdiscs.SS


def car(d, w, h, tuned):
    """a car in side view, black: the body, the window cut out, wheels; tuned: a wing and speed lines"""
    s = min(w / 112.0, h / 48.0)
    ox, oy = (w - 112 * s) / 2, (h - 48 * s) / 2 + 2 * s

    def P(x, y):
        return (ox + x * s, oy + y * s)
    body = [(6, 36), (8, 27), (26, 23), (40, 10), (74, 10), (88, 23), (104, 26), (107, 36)]
    d.polygon([P(*p) for p in body], fill=0)
    d.polygon([P(*p) for p in ((43, 14), (72, 14), (82, 23), (36, 23))], fill=255)
    d.line([P(58, 14), P(58, 23)], fill=0, width=int(2 * s))
    for cx in (28, 86):
        r = 9 * s
        c = P(cx, 36)
        d.ellipse((c[0] - r - 2 * s, c[1] - r - 2 * s, c[0] + r + 2 * s, c[1] + r + 2 * s), fill=255)
        d.ellipse((c[0] - r, c[1] - r, c[0] + r, c[1] + r), fill=0)
        r2 = 3.4 * s
        d.ellipse((c[0] - r2, c[1] - r2, c[0] + r2, c[1] + r2), fill=255)
    if tuned:
        d.line([P(100, 25), P(102, 11)], fill=0, width=int(3 * s))
        d.rectangle((P(90, 7)[0], P(90, 7)[1], P(111, 11)[0], P(111, 11)[1]), fill=0)
        for y, x1 in ((15, 14), (23, 9)):  # (speed lines behind it)
            d.line([P(0, y), P(x1, y)], fill=0, width=int(2.2 * s))


def box(d, w, h):
    """EXTRAS: an open box seen from above at an angle (black sides, its open top white in a black rim), three strokes bursting from it, and its
    lid standing on end behind its right corner (a slab: its face a black rim round a white inside, its thickness on the right and top)"""
    X0, Y0, X1, Y1 = -3.0, 0.0, 69.0, 60.0  # (what it covers)
    s = min(w / (X1 - X0), h / (Y1 - Y0)) * 0.98
    ox, oy = (w - (X1 - X0) * s) / 2 - X0 * s, (h - (Y1 - Y0) * s) / 2 - Y0 * s

    def P(x, y):
        return (ox + x * s, oy + y * s)

    def poly(pts, fill):
        d.polygon([P(*q) for q in pts], fill=fill)

    def stroke(a, b, width, fill=0):  # (square ends: a rectangle along a to b)
        lx, ly = b[0] - a[0], b[1] - a[1]
        n = math.hypot(lx, ly) or 1.0
        px, py = -ly / n * width / 2, lx / n * width / 2
        poly([(a[0] + px, a[1] + py), (b[0] + px, b[1] + py), (b[0] - px, b[1] - py), (a[0] - px, a[1] - py)], fill)

    def inset(pts, r):  # (a convex outline moved in by r on every side: the black edge left round the white is r wide all round)
        m = len(pts)
        cx, cy = sum(q[0] for q in pts) / m, sum(q[1] for q in pts) / m
        lines = []
        for i in range(m):
            a, b = pts[i], pts[(i + 1) % m]
            ex, ey = b[0] - a[0], b[1] - a[1]
            n = math.hypot(ex, ey)
            nx, ny = -ey / n, ex / n
            if (cx - a[0]) * nx + (cy - a[1]) * ny < 0:
                nx, ny = -nx, -ny
            lines.append(((a[0] + nx * r, a[1] + ny * r), (ex, ey)))
        out = []
        for i in range(m):
            (p1, d1), (p2, d2) = lines[i - 1], lines[i]
            den = d1[0] * d2[1] - d1[1] * d2[0]
            k = ((p2[0] - p1[0]) * d2[1] - (p2[1] - p1[1]) * d2[0]) / den
            out.append((p1[0] + d1[0] * k, p1[1] + d1[1] * k))
        return out
    EDGE = 2.8  # (the black edge round the box's open top and round the lid's face: one width for both)
    # the lid: its face parallel to the box's left side, standing behind the right corner, taller than the box
    TL, TR, BR, BL = (40, 8), (63, 18.6), (63, 50), (40, 39.4)
    t = (5.6, -2.6)  # (its thickness, towards the back right)

    def add(q):
        return (q[0] + t[0], q[1] + t[1])
    poly([TL, add(TL), add(TR), add(BR), BR, BL], 0)
    poly(inset([TL, TR, BR, BL], EDGE), 255)  # (its inside: white to its black edges)
    # the box, in front: a white halo first, where it covers the lid
    L, B, R, F = (6, 26), (31, 14), (56, 26), (31, 38)
    Lb, Fb, Rb = (6, 47), (31, 59), (56, 47)
    halo = 2.0
    poly([(L[0] - halo, L[1]), (B[0], B[1] - halo), (R[0] + halo, R[1]), (Rb[0] + halo, Rb[1] + halo * 0.5), (Fb[0], Fb[1] + halo), (Lb[0] - halo, Lb[1])], 255)
    poly([L, B, R, Rb, Fb, Lb], 0)
    poly(inset([L, B, R, F], EDGE), 255)  # (the open top, in its rim)
    stroke(F, Fb, 0.9, 255)  # (the front corner between the two sides)
    # the burst over it
    # (spaced along the top's left edge, L to B, each standing off it outwards, fanning a little)
    ex, ey = B[0] - L[0], B[1] - L[1]
    n = math.hypot(ex, ey)
    nx, ny = ey / n, -ex / n  # (the edge's outward normal: up and to the left)
    for f, turn in ((0.2, -18.0), (0.5, 0.0), (0.8, 18.0)):
        a = math.radians(turn)
        dx, dy = nx * math.cos(a) - ny * math.sin(a), nx * math.sin(a) + ny * math.cos(a)
        bx, by = L[0] + ex * f, L[1] + ey * f
        stroke((bx + dx * 4.5, by + dy * 4.5), (bx + dx * 12.5, by + dy * 12.5), 2.4)


def picto(kind, w, h):
    """the black pictogram on white (w x h, SS times over)"""
    im = Image.new("L", (w, h), 255)
    d = ImageDraw.Draw(im)
    cx, cy = w / 2, h / 2
    lw = int(5 * SS)
    r = h * 0.40
    if kind == 0:  # PLAY: a play triangle in a ring
        d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=0, width=lw)
        t = r * 0.5
        d.polygon([(cx - t * 0.7, cy - t * 1.05), (cx - t * 0.7, cy + t * 1.05), (cx + t * 1.2, cy)], fill=0)
    elif kind == 1:  # SETTINGS: a gear
        n = 8
        pts = []
        for i in range(n * 4):
            a = math.pi * 2 * i / (n * 4)
            rr = r if (i % 4) in (1, 2) else r * 0.78
            pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
        d.polygon(pts, fill=0)
        hr = r * 0.40
        d.ellipse((cx - hr, cy - hr, cx + hr, cy + hr), fill=255)
    elif kind == 2:  # EXIT: the power symbol
        rr = r * 0.88
        d.arc((cx - rr, cy - rr, cx + rr, cy + rr), -60, 240, fill=0, width=lw + 2 * SS)
        d.line([(cx, cy - rr * 1.12), (cx, cy)], fill=0, width=lw + 2 * SS)
    elif kind == 3:  # GAME: a steering wheel
        d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=0, width=lw + SS)
        hr = r * 0.30
        d.ellipse((cx - hr, cy - hr, cx + hr, cy + hr), fill=0)
        d.line([(cx - r, cy), (cx - hr, cy)], fill=0, width=lw)
        d.line([(cx + hr, cy), (cx + r, cy)], fill=0, width=lw)
        d.line([(cx, cy + hr), (cx, cy + r)], fill=0, width=lw)
    elif kind == 4:  # CONTROLS: a game pad
        bw, bh = w * 0.62, h * 0.60
        d.rounded_rectangle((cx - bw / 2, cy - bh / 2, cx + bw / 2, cy + bh / 2), radius=bh * 0.42, fill=0)
        pl = bh * 0.20
        px, py = cx - bw * 0.26, cy
        d.rectangle((px - pl, py - pl * 0.35, px + pl, py + pl * 0.35), fill=255)
        d.rectangle((px - pl * 0.35, py - pl, px + pl * 0.35, py + pl), fill=255)
        for dx, dy in ((0.24, -0.12), (0.34, 0.06)):
            br = bh * 0.085
            bx, by = cx + bw * dx, cy + bh * dy
            d.ellipse((bx - br, by - br, bx + br, by + br), fill=255)
    elif kind == 5:  # SOUND: a speaker and waves
        sx = cx - w * 0.14
        d.rectangle((sx - r * 0.55, cy - r * 0.32, sx - r * 0.1, cy + r * 0.32), fill=0)
        d.polygon([(sx - r * 0.12, cy - r * 0.32), (sx + r * 0.5, cy - r * 0.8), (sx + r * 0.5, cy + r * 0.8), (sx - r * 0.12, cy + r * 0.32)], fill=0)
        for i in range(3):
            rr = r * (0.45 + 0.3 * i)
            d.arc((sx + r * 0.5 - rr, cy - rr, sx + r * 0.5 + rr, cy + rr), -45, 45, fill=0, width=int(3.6 * SS))
    elif kind == "box":
        box(d, w, h)
    elif kind == 6:
        car(d, w, h, False)
    else:
        car(d, w, h, True)
    return im


def disc(tg, kind, title, font):
    """vsdiscs.icon with this module's pictograms and the title on the "mode" line's room too"""
    out = Image.new("RGBA", tg.size, (0, 0, 0, 0))
    if kind != "box" and kind >= 6:  # (the starting point's discs: no picture, the words centred in the disc)
        lines = title.split("\n")
        big = Image.new("RGBA", (tg.size[0] * SS, tg.size[1] * SS), (0, 0, 0, 0))
        # (a line in brackets, the PAINT discs' "(Factory)", a size smaller under its words)
        f = min((vsdiscs.fit_font(font, t, (52 if len(lines) == 1 else 44) * SS, 176 * SS) for t in lines if not t.startswith("(")), key=lambda ft: ft.size)
        small = ImageFont.truetype(font, int(f.size * 0.74))
        step = (46 if len(lines) == 1 else 39) * SS
        ys = [0.0]
        for i in range(1, len(lines)):
            ys.append(ys[-1] + (step * 0.86 if lines[i].startswith("(") else step))
        for i, t in enumerate(lines):
            y = 128 * SS + ys[i] - ys[-1] / 2
            vsdiscs.text_edge(big, (128 * SS, y), t, small if t.startswith("(") else f, width=2 * SS)
        # the words' ink centred in the disc whatever the font's metrics (the baseline offsets of one font sat them low)
        bb = big.getchannel("A").getbbox()
        if bb:
            from PIL import ImageChops
            big = ImageChops.offset(big, 0, int(round(128 * SS - (bb[1] + bb[3]) / 2)))
        out.alpha_composite(big.resize(tg.size, Image.LANCZOS))
        return out
    x0, y0, x1, y1 = vsdiscs.BOX
    big = Image.new("RGBA", (tg.size[0] * SS, tg.size[1] * SS), (0, 0, 0, 0))
    ImageDraw.Draw(big).rounded_rectangle((x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1), radius=6 * SS,
                                          fill=(255, 255, 255, 255), outline=(40, 40, 40, 255), width=2 * SS)
    out.alpha_composite(big.resize(tg.size, Image.LANCZOS))
    inner = (x0 + 4, y0 + 4, x1 - 4, y1 - 4)
    w, h = inner[2] - inner[0], inner[3] - inner[1]
    p = picto(kind, w * SS, h * SS).resize((w, h), Image.LANCZOS)
    out.paste(Image.new("RGBA", (w, h), (0, 0, 0, 255)), inner[:2], Image.eval(p, lambda v: 255 - v))
    big = Image.new("RGBA", (tg.size[0] * SS, tg.size[1] * SS), (0, 0, 0, 0))
    vsdiscs.text_edge(big, (128 * SS, 99 * SS), title, vsdiscs.fit_font(font, title, 40 * SS, 170 * SS), width=2 * SS)
    out.alpha_composite(big.resize(tg.size, Image.LANCZOS))
    return out


def vs_picto(kind, w, h):
    """vsdiscs.picto, and two more: 3 two devices joined straight across a globe (Direct connect), 4 a list of games, one locked (Server browser)"""
    if kind < 3:
        return vsdiscs.picto(kind, w, h)
    im = Image.new("L", (w, h), 255)
    d = ImageDraw.Draw(im)
    lw, cy = int(3.2 * SS), h / 2
    if kind == 3:
        cx, r = w / 2, h * 0.30
        d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=0, width=lw)
        d.ellipse((cx - r * 0.45, cy - r, cx + r * 0.45, cy + r), outline=0, width=int(2.2 * SS))
        for k in (-0.5, 0.5):
            hw = r * math.sqrt(1 - k * k)
            d.line([(cx - hw, cy + k * r), (cx + hw, cy + k * r)], fill=0, width=int(2.2 * SS))
        for side in (-1, 1):
            vsdiscs.device(d, cx + side * w * 0.38, cy, w * 0.13, h * 0.62, int(2.2 * SS))
            d.line([(cx + side * r, cy), (cx + side * w * 0.30, cy)], fill=0, width=int(2.6 * SS))
        return im
    # 4: three rows, each a name bar and a player count; the last with a padlock
    x0, x1, rh = w * 0.10, w * 0.90, h * 0.20
    for i in range(3):
        y = h * 0.16 + i * h * 0.26
        d.rounded_rectangle((x0, y, x1, y + rh), radius=rh * 0.2, outline=0, width=int(2.2 * SS))
        d.rectangle((x0 + rh * 0.4, y + rh * 0.38, x0 + (x1 - x0) * 0.52, y + rh * 0.62), fill=0)
        for p in range(4):
            px = x1 - rh * (0.55 + 0.42 * p)
            pr = rh * 0.13
            (d.ellipse if p >= i + 1 else d.rectangle)((px - pr, y + rh / 2 - pr, px + pr, y + rh / 2 + pr), fill=0)
    lx, ly, lr = x1 - w * 0.02, h * 0.16 + 2 * h * 0.26 - h * 0.05, h * 0.07
    d.rectangle((lx - lr, ly, lx + lr, ly + lr * 1.4), fill=0)
    d.arc((lx - lr * 0.7, ly - lr * 0.9, lx + lr * 0.7, ly + lr * 0.5), 180, 360, fill=0, width=int(2.0 * SS))
    return im


def vs_icon(tg, kind, title, sub, font):
    """vsdiscs.icon with vs_picto's pictures"""
    out = Image.new("RGBA", tg.size, (0, 0, 0, 0))
    x0, y0, x1, y1 = vsdiscs.BOX
    big = Image.new("RGBA", (tg.size[0] * SS, tg.size[1] * SS), (0, 0, 0, 0))
    ImageDraw.Draw(big).rounded_rectangle((x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1), radius=6 * SS,
                                          fill=(255, 255, 255, 255), outline=(40, 40, 40, 255), width=2 * SS)
    out.alpha_composite(big.resize(tg.size, Image.LANCZOS))
    inner = (x0 + 4, y0 + 4, x1 - 4, y1 - 4)
    w, h = inner[2] - inner[0], inner[3] - inner[1]
    p = vs_picto(kind, w * SS, h * SS).resize((w, h), Image.LANCZOS)
    out.paste(Image.new("RGBA", (w, h), (0, 0, 0, 255)), inner[:2], Image.eval(p, lambda v: 255 - v))
    big = Image.new("RGBA", (tg.size[0] * SS, tg.size[1] * SS), (0, 0, 0, 0))
    vsdiscs.text_edge(big, (128 * SS, vsdiscs.TITLE_Y * SS), title, vsdiscs.fit_font(font, title, 36 * SS, 170 * SS), width=2 * SS)
    from PIL import ImageFont
    vsdiscs.text_edge(big, (128 * SS, vsdiscs.SUB_Y * SS), sub, ImageFont.truetype(font, 21 * SS), width=int(1.5 * SS))
    out.alpha_composite(big.resize(tg.size, Image.LANCZOS))
    return out


def vs_words(tg, title, sub, font):
    """a disc with words only (no picture box): the title's lines (and sub under them, smaller, if any), in the middle of the disc"""
    from PIL import ImageFont
    out = Image.new("RGBA", tg.size, (0, 0, 0, 0))
    big = Image.new("RGBA", (tg.size[0] * SS, tg.size[1] * SS), (0, 0, 0, 0))
    lines = title.split("\n")
    f = min((vsdiscs.fit_font(font, l, 44 * SS, 176 * SS) for l in lines), key=lambda f: f.size)
    lh = f.size * 0.87  # (the lines close together and the block on the disc's middle: the user's mockup of Dec 19)
    top = 128 * SS - (lh * len(lines) + (30 * SS if sub else 0)) / 2
    for i, l in enumerate(lines):
        vsdiscs.text_edge(big, (128 * SS, top + lh * (i + 0.5)), l, f, width=int(2.5 * SS))
    if sub:
        vsdiscs.text_edge(big, (128 * SS, top + lh * len(lines) + 16 * SS), sub, ImageFont.truetype(font, 22 * SS), width=int(1.5 * SS))
    out.alpha_composite(big.resize(tg.size, Image.LANCZOS))
    return out


def vs_select(src, tg, font):
    """the versus select's discs and their lines (VS_DISCS)"""
    out = [(EX_DISC_BASE + 40 + k, vs_words(tg, title, None, font)) for k, (title, kind, _) in enumerate(VS_DISCS)]
    band = os.path.join(src, "menu_p_mode_txt_tg.png")
    if os.path.isfile(band):
        band = Image.open(band).convert("RGBA")
        f = min((vsdiscs.fit_font(font, line, 18 * SS, vsdiscs.LINE_W * SS) for _, _, line in VS_DISCS), key=lambda f: f.size)
        out += [(EX_DISC_BASE + 50 + k, vsdiscs.txt(band, line, f)) for k, (_, _, line) in enumerate(VS_DISCS)]
    return out


def registration_labels(elf, names, root):
    """The machine registration page's label column (menu_p_card_1_menu, and the R35's) without its last two rows, "Mileage password" and
    "Card life", and their underlines: the rows after the sixth underline made clear. Where the column is not as expected, left out."""
    import sprids
    out = []
    for jid in (0x846, 0x11ED):
        sid = sprids.J(jid)
        if sid is None or not names.get(sid):
            continue
        im = Image.open(f"{root}/{names[sid]}").convert("RGBA")
        a = im.getchannel("A")
        full = [sum(1 for x in range(im.width) if a.getpixel((x, y)) > 8) for y in range(im.height)]
        top = max(full)
        ends, run = [], False
        for y, n in enumerate(full):  # (the underlines: rows as wide as the sprite's widest)
            if n >= 0.9 * top and not run:
                run = True
            elif n < 0.9 * top and run:
                run = False
                ends.append(y)
        if len(ends) != 8:
            print("registration labels", sid, "not as expected, left as they are:", len(ends), "underlines")
            continue
        im.paste((255, 255, 255, 0), (0, ends[5], im.width, im.height))
        out.append((sid, im))
    return out


# arcade animations the port draws from this file (their records name sprites by id; those menu.bin lacks come with them): the bottom
# bar's variants with the animated key glyphs, the card check's pages
EXTRA_ANIMS = [
    "menu_layout_wait_1", "menu_layout_wait_2",  # (the "Please wait!" screens: waiting on the others, the black one)
    "menu_g_finish_vs",  # (the versus' place at the goal: 1st/4)
    # the race's route choice (clJunctionSelectConsole) and the last stretch's call (clFinishConsole)
    "cons_g_bunki_select", "cons_g_bunki_mes_select", "cons_g_bunki_mes_next", "cons_g_bunki_flash",
    "cons_g_last_000m", "cons_g_last_tonikaku", "cons_g_last_saigo", "cons_g_last_hasire", "cons_g_last_nokori",
    "cons_g__flash_orvis",  # (the speed camera's flash in a Time Attack: clOrvis, its anime 0x23, played at clOrvis::awake)
    "menu_layout_or_result_B", "menu_g_or_result_B_icon", "menu_g_or_result_B_ring",  # (the 10-in-a-row's STAGE CLEAR: clSeqTenClearLevelThread)
    # the R35's tuning screen and the work after it, told in steps (issue 121: clMenuLayoutStTuneR35Anime, clSeqStTuneEffThread)
    "menu_layout_st_tune_r35", "menu_layout_st_instal_result_step", "menu_layout_st_install_step20", "menu_layout_st_install_stepup",
    "cons_g_totaltime_tg",  # (the 10-in-a-row's TOTAL TIME: clStandardConsole's clTotalTimeConsole of game mode 7, issue 108)
    "menu_g_bottombar_bb_gd", "menu_g_bottombar_bb_hs_gd", "menu_g_bottombar_bp_gc", "menu_g_bottombar_bp_gc_vk_hs", "menu_g_bottombar_bp_gc_vs",
    "menu_g_bottombar_gc", "menu_g_bottombar_gd", "menu_g_bottombar_hc_gd", "menu_g_bottombar_hs_bb_gd", "menu_g_bottombar_hs_bb_gd_sc",
    "menu_g_bottombar_hs_bc_gd", "menu_g_bottombar_hs_bc_gd2", "menu_g_bottombar_hs_gd", "menu_g_bottombar_vp_gc_bk_hs",
    # the card check's pages 2 to 9 (src/menu.c, CARD PAGES): their frames, and the animated choices of the two settings pages
    "menu_g_cardcheck_2_waku", "menu_g_cardcheck_2_chara", "menu_g_cardcheck_2_line", "menu_layout_cardcheck_2",
    "menu_g_cardcheck_3_waku", "menu_layout_cardcheck_3_crown",
    "menu_layout_cardcheck_14_waku", "menu_layout_cardcheck_14_2_waku",
    "menu_g_cardcheck_4_waku", "menu_g_cardcheck_4_lv",
    "menu_g_cardcheck_5_waku", "menu_g_cardcheck_5_point",
    "menu_g_cardcheck_6_waku", "menu_g_cardcheck_6_time", "menu_g_cardcheck_6_mask", "menu_g_cardcheck_6_scrollstop",
    "menu_g_cardcheck_7_waku", "menu_g_cardcheck_7_title_transmission", "menu_g_cardcheck_7_sel_transmission", "menu_g_cardcheck_7_title_retire",
    "menu_g_cardcheck_7_sel_retire", "menu_g_cardcheck_7_title_meter", "menu_g_cardcheck_7_sel_meter", "menu_g_cardcheck_7_sel_meter1",
    "menu_g_cardcheck_7_sel_meter2",
    "menu_g_cardcheck_8_waku", "menu_g_cardcheck_8_title_volume", "menu_g_cardcheck_8_sel_volume", "menu_g_cardcheck_8_title_sound",
    "menu_g_cardcheck_8_sound_sel", "menu_g_cardcheck_8_sound_sel_2", "menu_g_cardcheck_8_sound_sel_no", "menu_g_cardcheck_8_title_password",
    "menu_g_cardcheck_8_sel_password",
    # Ghost Versus Battle (src/ghostmenu.h): the search, the strips of levels, areas and rivals, the rival's data, the race's title page and what follows it
    "menu_layout_tg_search", "menu_layout_tg_search_2", "menu_layout_tg_search_3", "menu_layout_tg_search_grayout", "menu_layout_tg_tutorial",
    "menu_layout_tg_lv", "menu_layout_tg_lv_arrow", "menu_layout_tg_lv_yourlv", "menu_layout_tg_rival", "menu_layout_tg_rival_ring", "menu_layout_tg_rival_ring2",
    "menu_layout_tg_vs_sel", "menu_layout_tg_rival_sel", "menu_layout_tg_area_sel", "menu_layout_tg_rireki", "menu_layout_tg_revenge_sel", "menu_layout_tg_vs_sel_saikyo",
    "menu_layout_tg_rival_3D", "menu_layout_tg_rival_crown", "menu_layout_tg_rival_challenge",
    "menu_layout_tg_vs", "menu_layout_tg_area", "menu_layout_tg_name", "menu_layout_tg_vs_course", "menu_layout_tg_vs_course2",
    "menu_layout_car_tg_decide", "menu_g_car_tg_decide_crown", "menu_g_car_tg_decide_startramp", "menu_g_topbar_mes_tg_decide",
    "menu_layout_challenge_bg", "menu_layout_challenge_mail", "menu_layout_tg_revenge_yn", "menu_layout_tg_revenge_yn_area", "menu_layout_tg_revenge_yn_car",
    "menu_layout_tg_revenge_yn_crown", "menu_layout_tg_revenge_yn_ring",
    "menu_layout_pre_tg", "menu_p_pre_tg_rival_vs", "menu_p_pre_tg_rival_vs_2", "menu_p_pre_tg_rival_vs_3", "menu_p_pre_tg_rival_crown", "menu_p_pre_tg_rival_revenge", "menu_p_pre_tg_rival_car",
    "menu_g_finish_tg_result", "menu_g_finish_tg_result_2", "menu_g_finish_tg_bar", "menu_g_finish_tg_moji", "menu_g_tg_bar_1", "menu_g_finish_tg_revenge_title",
    "menu_g_crown_bg", "menu_g_crown_waku", "menu_g_crown_get_title", "menu_layout_crown_get_a", "menu_layout_crown_get_b", "menu_layout_crown_saikyo", "menu_layout_crown_saikyo_all",
    "menu_g_mx_coin_bg", "menu_g_mx_coin_finish_1", "menu_g_mx_coin_finish_100", "menu_g_mx_coin_finish_1000", "menu_g_mx_coin_finish_10000", "menu_g_mx_coin_keta_b_1",
    "menu_layout_mx_coin_title", "menu_layout_mx_coin_logo", "menu_layout_mx_coin_car",
    "cons_g_R_tg", "cons_g_R_tg_crown", "menu_layout_tg_target_make", "menu_p_tutorial_bunsin00", "menu_p_tutorial_bunsin01_07", "menu_p_tutorial_bunsin_txt",
    "menu_layout_name_tg_bar", "menu_layout_name_tg_bar_name", "menu_layout_name_tg_gaito", "menu_layout_name_tg_name",
]
# sprites to take whole from the arcade (over menu.bin's: the card check's title with its page number, which menu.bin has without)
# (950: menu_p_yn_waku, the black disc the pause menu's grey EXIT is made of)
EXTRA_WHOLE = [0x1DB2 + k for k in range(7)] + [1385, 2005, 2006, 3346, 3347, 3348, 3350, 950]  # (+ the route console walls: divergence_frame, _arrow01, _arrow02; the ranking plates' class letters A, B, C, S)  # (the arcade's JP ids: sprids.J gives the build's)
# sprites the card pages draw themselves, by picture name (taken whole): the page 5 graph and other single pictures
EXTRA_NAMED = ["menu_p_setting_step", "menu_g_topbar_step", "menu_p_topbar_mes_st_tuning_r35", "menu_p_st_tune_complete_step30",
               "menu_p_t_tuning_gall_0", "menu_p_t_tuning_gall_1", "menu_p_topbar_mes_t_tuning_gall",  # (the gem cars' gull wing change: its places, top bar)
               *("st_tuning_step_%d" % k for k in range(10)),  # (the R35's: STEP in the car setting, the tuning screens' top bars and numbers)
               "menu_p_or_medal_black", "menu_p_or_medal_copper", "menu_p_or_medal_silver", "menu_p_or_medal_gold",  # (the STAGE CLEAR's medals)
               "menu_p_card_8_sound_1_1", "menu_p_card_8_sound_2_1", "menu_p_card_8_sound_3_2",  # (the Meter & BGM's sound logos lit: the selected one)
               "menu_p_yn_waku_blue", "menu_p_yn_waku_red", "menu_p_yn_waku_backlight_blue", "menu_p_yn_waku_backlight_red", "menu_p_yn_waku_light_blue",
               "menu_p_yn_mission_at", "menu_p_yn_mission_mt", "menu_p_topbar_mes_carsel_transmission_no_card",  # (the new car's Select transmission)
               "menu_p_carsel_maker_waku", "menu_p_carsel_maker_mitsubishi_name",  # (the maker select's Special Vehicles button)
               "menu_p_card_5_graph","menu_p_card_5_menu", "menu_p_card_6_bar", "menu_p_card_6_password", "menu_p_card_3_menu",
               "menu_p_card_3_menu_1", "menu_p_card_3_menu_2", "menu_p_card_3_menu_3", "menu_p_card_3_menu_4", "menu_p_card_3_menu_5",
               "menu_p_card_4_lv_gold", "menu_p_card_4_lv_none", "menu_p_card_4_lv_bronze", "menu_p_card_4_lv_silver", "menu_p_card_2_chara_xxx_00",
               "menu_p_card_2_chara_waku", "menu_p_card_2_chara_hatena", "menu_p_card_2_clear_kai", "menu_p_card_2_clear", "menu_p_card_2_clear_shu",
               "menu_p_card_2_clear_wa", "menu_p_card_2_chara_ramp_12", "menu_p_card_2_chara_ramp_14"] + ["menu_p_milage_bg", "menu_p_milage_title_bar", "menu_p_milage_km", "menu_p_milage_comma"] + ["cons_p_last_remaining"] + ["menu_p_demo_14_continued", "menu_p_demo_14_continued2"] + [  # (issue 73's three cards: their pictures, names, pre-race pictures and names)
    "menu_p_course_image_03B", "menu_p_course_image_06A", "menu_p_course_image_11A", "menu_p_course_image_13A", "menu_p_course_name_05", "menu_p_course_name_07", "menu_p_course_name_10", "menu_p_course_name_11",
    "menu_p_pre_back_06A", "menu_p_pre_back_06A_n", "menu_p_pre_back_11A", "menu_p_pre_back_11A_n", "menu_p_pre_back_13A", "menu_p_pre_back_13A_n",
    "menu_p_pre_course_s05", "menu_p_pre_course_s08", "menu_p_pre_course_s10", "menu_p_pre_course_s11"] + ["menu_p_milage_%d" % k for k in range(10)] + ["menu_p_card_2_st%02d" % k for k in range(1, 100)] + ["menu_p_card_2_st%d" % k for k in range(100, 111)] + [
    "menu_p_card_2_chara_ramp_" + k for k in ("01A", "02A", "03A", "04A", "05A", "06A", "07A", "08A", "09A", "10A", "11A", "13A", "13B", "13c")] + ["menu_p_card_4_lv%02d" % k for k in range(1, 11)] + ["menu_p_card_4_stage%02d" % k for k in range(1, 16)] + [
    # (what src/ghostmenu.h swaps into the ghost battle's layouts)
    "menu_p_tg_%s" % k for k in ("bariki_300", "bariki_400", "bariki_500", "bariki_600", "bariki_700", "bariki_800", "bariki_810", "bariki_815", "bariki_820", "lv_great", "lvhatena", "lv_lock",
                                 "lv_lock_tut1", "lv_lock_tut2", "lv_lock_tut3", "tut_lock", "crown_lock", "yourself", "rireki", "name", "omakase", "revenge", "lv", "com")] + [
    "menu_p_tg_lv%02d" % k for k in range(1, 11)] + ["menu_p_tg_yourlv_%d" % k for k in range(5)] + ["menu_p_tg_saikyo_area_" + k for k in ("c1", "sk", "wg", "yk", "ng", "os", "hk", "fk")] + [
    "menu_p_%s_%s" % (a, k) for a in ("R_crown", "crown_L", "crown_M", "crown_S", "crown_S_waku", "card_crown_S", "crown_mes", "crown_atract") for k in ("C1", "c1", "sk", "wg", "yk", "ng", "os", "hk", "fk")] + [
    "cons_p_R_crown_" + k for k in ("c1", "sk", "wg", "yk", "ny", "os", "hk", "fk")] + ["menu_p_car_date_" + k for k in (*map(str, range(10)), "period", "colon")] + [
    "menu_p_yn_coin_%d" % k for k in range(10)] + ["menu_p_area_%d" % k for k in range(1, 9)] + ["menu_p_finish_%d" % k for k in range(10)] + ["menu_p_finish_minus"] + [
    "menu_p_topbar_mes_" + k for k in ("tg_search", "tg_lv", "tg_area", "tg_area_2", "tg_rival", "tg_great", "tg_rireki", "tg_revenge", "tg_revenge_yn", "tg_decide", "name_tg", "name_tg2")] + [
    "menu_p_pre_day_morning", "menu_p_pre_day_night", "menu_p_pre_title_target", "menu_p_mx_coin_1", "menu_p_mx_coin_L_1", "menu_p_mx_coin_100", "menu_p_mx_coin_L_100",
    "menu_p_mx_coin_1000", "menu_p_mx_coin_L_1000", "menu_p_mx_coin_10000", "menu_p_mx_coin_L_10000", "coinflare", "coinflare02", "kirakira01",  # (the Maxi Coin screen: the coins held, the drop's flash and sparks)
    "menu_p_mode_icon_tg", "menu_p_mode_image_tg", "menu_p_mode_txt_tg", "menu_p_mode_txt_tg_r35", "menu_p_crown_mes", "menu_p_crown_mes1", "menu_p_crown_mes2", "menu_p_crown_mes_all"] + [
    "menu_p_pre_decide_area_%d" % k for k in range(1, 10)] + ["menu_p_pre_%sramp_%s" % (a, k) for a in ("", "decide_") for k in (
        "01ab", "02a", "03b", "04a", "05b", "06a", "07b", "08ab", "09b", "10a", "11ab", "12", "13a", "13b", "14", "15", "16", "17", "18")] + [
    "menu_p_tutorial_bunsin%s" % k for k in ("01", "02", "03", "04", "05", "06", "07", "08", "09", "09_r35", "0a", "0b", "10", "11", "12", "13", "14")] + [
    "bg_fire_%02d" % k for k in range(1, 91)]  # (the ghost battle's re-match: the fire behind the cars coming in, a picture a frame)
# the arcade's own fonts as ASCII glyphs (src/menu.c EXF): id EXF_BASE + 100 * font + (char - 32)
EXF_BASE, EXF_FONTS = 120000, (1, 2, 5)


def menu_bin_ids(path):
    """the sprite ids menu.bin holds (its table walked by seeks)"""
    ids = set()
    if not os.path.isfile(path):
        return ids
    with open(path, "rb") as f:
        if f.read(4) != b"WMN3":
            return ids
        n, = struct.unpack("<I", f.read(4))
        for _ in range(n):
            sid, w, h, z = struct.unpack("<iHHI", f.read(12))
            ids.add(sid)
            f.seek(z if z else w * h * 4, 1)
    return ids


def strip_red_edge(im):
    """some of the English pictures (cons_p_last_remaining, cons_p_finish_hasire...) have a 1 px solid red frame round them, an edge marker the arcade's
    own drawing leaves out: without it the picture is not boxed in red"""
    w, h = im.size
    if w < 4 or h < 4:
        return im
    px = im.load()
    edge = [px[x, 0] for x in range(w)] + [px[x, h - 1] for x in range(w)] + [px[0, y] for y in range(h)] + [px[w - 1, y] for y in range(h)]
    if all(p == (255, 0, 0, 255) for p in edge):
        return im.crop((1, 1, w - 1, h - 1))
    return im


def arcade_sprite(mp, elf, names, root, sid):
    """a sprite as menupack.py packs it (its table size), or None"""
    name = names.get(sid, "")
    if not name:
        return None
    try:
        im = Image.open(f"{root}/{name}").convert("RGBA")
    except OSError:
        return None
    orig = im.size
    im = strip_red_edge(im)
    if sid in mp.ON_BLACK:
        im = mp.unblend_black(im)
    size = tuple(round(v) for v in struct.unpack_from("<2f", elf.d, elf.off(mp.TABLE_VA + 44 * sid + 16)))
    if size != im.size and min(size) > 0 and not (size == orig and im.size != orig):  # (the table counts the red frame in: the picture inside it is the picture)
        im = im.resize(size, Image.LANCZOS)
    return im


def pack_anims(mp, elf, names, root, have, more=(), pictures=None):
    """(sprites missing from menu.bin, the id table, the animations) for EXTRA_ANIMS, and `more`: (name, path, id map) of animations
    from elsewhere (the Japan build's maker select, its picture ids turned into this build's). pictures: a picture of its own for an id"""
    idpos, idlist, anims, new = {}, [], [], {}
    todo = [(name, next((p for p in (f"{root}/data/anime/{name}.anm", f"{root}/data/anime-us/{name}.anm") if os.path.isfile(p)), ""), None)
            for name in EXTRA_ANIMS] + list(more)
    for name, path, remap in todo:
        if not path:
            print("no animation", name)
            continue
        frames, recs = mp.load_anm(path, 0)
        if remap is not None:
            recs = [(remap.get(r[0], -1) if r[0] >= 0 else r[0],) + tuple(r[1:]) for r in recs]
        packed = b""
        for r in recs:
            sid = r[0]
            if sid >= 0 and sid not in idpos:
                idpos[sid] = len(idlist)
                idlist.append(sid)
                if sid not in have and sid not in new:
                    im = (pictures or {}).get(sid) or arcade_sprite(mp, elf, names, root, sid)
                    if im is not None:
                        new[sid] = im
            packed += struct.pack("<HH6f4h4h", idpos.get(sid, 0xFFFF), mp.BLEND.get(r[15], 0), *r[1:7],
                                  *(max(-32768, min(32767, v)) for v in r[7:15]))
        anims.append((name, frames, len(recs), packed))
    return sorted(new.items()), idlist, anims


UV_BASE = 102000  # (menupack.py: the UV table's cell n)
PAUSE_TEXT_BASE = 123010  # (src/menu.c T_PAUSE_WORD + k: the pause menu's CONTINUE, RESTART, EXIT)
PAUSE_WORDS = ("CONTINUE", "RESTART", "EXIT")
PAUSE_WORD_SCALE = {"EXIT": 1.25}  # (the short word a little bigger than the size the three share)
PAUSE_TITLE_ID = 123013  # (src/menu.c T_PAUSE_TITLE: "Paused" over the pause menu, 160 x 32, in the top bar titles' look)
PAUSE_TITLE = "Paused"
STEP_TEXT_BASE = 123020  # (src/menu.c STEP_TEXT: an R35's tune on its card, nsMenuCheck::getStepHandleStr's words, in font 2)
STEP_WORDS = ("ＳＴＥＰ", "Ｐ：", " ／ Ｈ：")
TUNE_GLYPH_BASE = 123030  # (src/menu.c TUNE_GLYPH: a car's tune in the result screens' title row, "760HP/B" and "P:18/H:16", in font 3 at full width)
GULL_TEXT_BASE = 123050  # (src/menu.c WEAR_GULL + k: the gull wing doors' wear banner, normal put back and the gull, tools/gull_texts.txt from weartexts.py)
TUNE_GLYPHS = "０１２３４５６７８９ＨＰＤＢＧ／："
# the story rivals' cars (tools/cars.json "rivals"): their drivers' names where a colour's name is, in the car and colour selects and on the card
# (menupack.py TEXT_BASE + 2 and CARD_COLOR_BASE, from cars.json's rival_text on), and the name plates menu.bin has not (the Devil Z's, the Blackbird's)
QMARK_ID = 123000  # (src/menu.c T_QMARK: the Special Vehicles button's logo)
BLACKREF_ID = 123001  # (src/menu.c T_BLACKREF: the display options' reference picture, tools/media/black_level_ref.jpg)


def pause_word(text, font_path, fit=PAUSE_WORDS):
    """a word on the pause menu's discs, as the arcade's YES and NO (menu_p_yn_continue_yes / _no: 256 x 256, white letters with a thin
    dark grey edge, centred at (128, 128), 64 px high at most), narrowed to 176 px across to stay inside the disc"""
    from PIL import ImageFont
    s = 4
    size = 88 * s
    while True:
        f = ImageFont.truetype(font_path, size)
        bbs = [ImageDraw.Draw(Image.new("L", (8, 8))).textbbox((0, 0), w, font=f) for w in fit]  # (one size for all three: the longest's)
        if all(b[2] - b[0] <= 176 * s and b[3] - b[1] <= 64 * s for b in bbs) or size <= 20 * s:
            break
        size -= s
    if PAUSE_WORD_SCALE.get(text, 1.0) != 1.0:  # (bigger, still within 176 x 64)
        size = int(size * PAUSE_WORD_SCALE[text])
        while True:
            f = ImageFont.truetype(font_path, size)
            b = ImageDraw.Draw(Image.new("L", (8, 8))).textbbox((0, 0), text, font=f)
            if (b[2] - b[0] <= 176 * s and b[3] - b[1] <= 64 * s) or size <= 20 * s:
                break
            size -= s
    bb = ImageDraw.Draw(Image.new("L", (8, 8))).textbbox((0, 0), text, font=f)
    big = Image.new("RGBA", (256 * s, 256 * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.text((128 * s - (bb[0] + bb[2]) // 2, 128 * s - (bb[1] + bb[3]) // 2), text, font=f, fill=(255, 255, 255, 255), stroke_width=int(1.5 * s),
           stroke_fill=(70, 62, 50, 255))
    return big.resize((256, 256), Image.LANCZOS)


def qmark():
    """a question mark in the makers' grey, 128 x 128 (the Special Vehicles button's logo: the arcade has none)"""
    from PIL import ImageFont, ImageChops, ImageFilter
    s = 4
    from sysdeps import find_font
    font = ImageFont.truetype(find_font("DejaVuSans-Bold.ttf", "arialbd.ttf", "Arial Bold.ttf", "LiberationSans-Bold.ttf"), 100 * s)
    mask = Image.new("L", (128 * s, 128 * s), 0)
    d = ImageDraw.Draw(mask)
    bb = d.textbbox((0, 0), "?", font=font)
    d.text(((128 * s - (bb[2] - bb[0])) // 2 - bb[0], (128 * s - (bb[3] - bb[1])) // 2 - bb[1]), "?", font=font, fill=255)
    mask = mask.resize((128, 128), Image.LANCZOS)
    # grey, darker at the top (the logos' metal), a light edge under it
    out = Image.new("RGBA", (128, 128), (0, 0, 0, 0))
    grad = Image.new("RGBA", (128, 128))
    gp = grad.load()
    for y in range(128):
        v = int(70 + 60 * y / 127)
        for x in range(128):
            gp[x, y] = (v, v, v + 4, 255)
    hi = ImageChops.offset(mask, 0, 2).filter(ImageFilter.GaussianBlur(0.6))
    out.paste((255, 255, 255, 255), (0, 0), hi)
    out.paste(grad, (0, 0), mask)
    return out


# The export build with the Gemballa cars (tools/gemballa.py, issue 79): menu.bin is the standard build's, so what they add is here.
GEM_ANIMS = ("menu_layout_carsel_maker_", "menu_g_carsel_maker_car_image")  # (the maker select: 100 frames a maker, the export build's have five)


def placeholders(root, jp):
    """the export dump's stand-ins for Gemballa pictures: one picture under three names or more, where the Japan dump has different ones
    (the cars' logos, the wheel photos, the rival boxes' car names): {name: the Japan dump's file}"""
    import collections
    import hashlib
    import gemballa
    ex, jd = os.path.join(root, "data", "sprite"), os.path.join(jp, "data", "sprite")

    def md5(p):
        return hashlib.md5(open(p, "rb").read()).hexdigest()

    groups = collections.defaultdict(list)
    for f in os.listdir(ex):
        if gemballa.GEM_PIC.search(f):
            groups[md5(os.path.join(ex, f))].append(f)
    out = {}
    for h, fs in groups.items():
        # (the Japan dump's copies of those it has: a dump without one of them, another version's, still gives the others; issue 146)
        there = [f for f in fs if os.path.isfile(os.path.join(jd, f))]
        jm = [md5(os.path.join(jd, f)) for f in there]
        if len(fs) >= 3 and len(there) >= 2 and len(set(jm)) >= 2 and h not in jm:
            out.update({f: os.path.join(jd, f) for f in there})
    return out


def gemballa_extras(mp, elf, names, root, have):
    """(sprites, pictures by id, animations for pack_anims' `more`) of the restored makers, or empty without them"""
    import json
    here = os.path.dirname(os.path.abspath(__file__))
    cars = json.load(open(os.path.join(here, "cars.json"), encoding="utf-8"))
    restored = [mk for mk in cars["makers"] if mk.get("restored")]
    if not restored:
        return [], {}, []
    try:
        g = json.load(open(os.path.join(here, "gemballa.json"), encoding="utf-8"))
    except (OSError, ValueError):
        raise SystemExit("extrapack.py: cars.json has the Gemballa cars but tools/gemballa.json is missing: run `pipeline.py gen ... --gemballa` again")
    jp = g["jp"]
    by_name = {}
    for sid, n in sorted(names.items()):
        by_name.setdefault(n.split("/")[-1].rsplit(".", 1)[0], sid)
    pictures = {}
    for f, path in placeholders(root, jp).items():
        sid = by_name.get(f.rsplit(".", 1)[0])
        if sid is not None:
            im = Image.open(path).convert("RGBA")
            size = tuple(round(v) for v in struct.unpack_from("<2f", elf.d, elf.off(mp.TABLE_VA + 44 * sid + 16)))
            if size != im.size and min(size) > 0:
                im = im.resize(size, Image.LANCZOS)
            pictures[sid] = im
    want = set(g.get("story_sprites", []))
    for mk in restored:
        for car in mk["cars"]:
            want.update(car[k] for k in ("logo", "drive", "speed", "bglogo", "plate"))
            want.update(c["swatch"] for c in car["colors"])
            want.update(c[k] for c in car["colors"] for k in ("logo", "bglogo", "plate") if c.get(k, 0) > 0)  # (each colour's own, issue 149)
            want.update(c["swatch"] for c in car.get("custom", []))
    sprites = [(sid, im) for sid, im in pictures.items()]  # (over menu.bin's blank ones, whether it has them or not)
    for sid in sorted(want - set(pictures)):
        if sid not in have:
            im = arcade_sprite(mp, elf, names, root, sid)
            if im is not None:
                sprites.append((sid, im))
    # their colour names (font 0, the colour select) and card lines (font 2): numbered after the standard ones (cardb.py)
    for k in range(cars["std_texts"], len(cars["texts"])):
        sprites.append((mp.TEXT_BASE + 2 + k, mp.render_text(elf, names, root, 0, cars["texts"][k])))
        sprites.append((mp.CARD_COLOR_BASE + k, mp.render_text(elf, names, root, 2, cars["texts"][k])))
    for mk in restored:
        for car in mk["cars"]:
            for line in range(2):
                sprites.append((mp.CARD_CAR_BASE + 2 * car["card"] + line, mp.render_text(elf, names, root, 2, car["lines"][line].strip() or " ")))
    # the six-maker select: the Japan build's two animations, their pictures by name in this build
    jnames = {int(k): v for k, v in json.load(open(g["jp_names"], encoding="utf-8")).items()}
    remap = {jid: by_name[n] for jid, n in jnames.items() if n in by_name}
    more = [(n, os.path.join(jp, "data", "anime", n + ".anm"), remap) for n in GEM_ANIMS]
    for n, path, _ in more:
        if not os.path.isfile(path):
            raise SystemExit("extrapack.py: the Japan dump has no %s" % path)
    print("Gemballa: %d pictures (%d of the Japan dump's in place of blank ones), %d colour names, %d cards, the six-maker select" %
          (len(sprites), len(pictures), len(cars["texts"]) - cars["std_texts"], sum(len(mk["cars"]) for mk in restored)))
    return sprites, pictures, more


def main():
    root, out = sys.argv[1], sys.argv[2]
    font = sys.argv[3] if len(sys.argv) > 3 else vsdiscs.FONT or vsdiscs.default_font()
    os.environ.setdefault("WMMT_MAIN", os.path.join(root, "main"))  # (the build's addresses, tools/wmmtaddr.py)
    src = next(d for d in (os.path.join(root, "data", "sprite-us"), os.path.join(root, "data", "sprite"))
               if os.path.isfile(os.path.join(d, "menu_p_mode_icon_tg.png")))
    tg = Image.open(os.path.join(src, "menu_p_mode_icon_tg.png")).convert("RGBA")
    sprites = [(EX_DISC_BASE + k, disc(tg, "box" if t == "Extras" else k, t, font)) for k, t in enumerate(DISCS)]
    sprites += vs_select(src, tg, font)
    sprites += [(EX_TITLE_BASE + k, headline.render_title_sprite(t)) for k, t in enumerate(TITLES)]
    sprites.append((OPTION_TITLE_ID, headline.render_title_sprite(OPTION_TITLE)))
    # the top bars of the port's own screens (menu.c draw_title_bar: 0 key bindings, 1 volume, 2 meter and BGM, 3 HUD options, 4 information, 5 debug options, 6 vibration, 7 display options, 8 network options, 9 graphics, 10 gameplay, 11 music: a data folder from before it has none, and the page has its name in letters)
    sprites += [(EX_TITLE_BASE + 20 + k, headline.render_title_sprite(t)) for k, t in enumerate(("Key bindings", "Volume", "Meter & BGM", "HUD options", "Information", "Debug options", "Vibration", "Display options", "Network options", "Graphics", "Gameplay", "Music", "Garage", "Server selection", "Online services", "Server browser", "Paint color", "Roll cage color", "Extras", "Car viewer"))]
    # the card check's pages ("Card data confirmed (n/8)": the arcade's nine, less the settings pages the discs replaced, and the port's
    # own page 8, the story's progress and the parts: cardpages.h cp_tools)
    sprites += [(EX_TITLE_BASE + 9 + k, headline.render_title_sprite("Card data confirmed (%d/8)" % (k + 1))) for k in range(8)]
    import menupack as mp
    elf = mp.Elf(os.path.join(root, "main"))
    names = mp.sprite_names(elf)
    sprites += registration_labels(elf, names, root)
    sprites += [(STEP_TEXT_BASE + k, mp.render_text(elf, names, root, 2, w)) for k, w in enumerate(STEP_WORDS)]
    sprites += [(TUNE_GLYPH_BASE + k, mp.render_text(elf, names, root, 3, c)) for k, c in enumerate(TUNE_GLYPHS)]
    gull = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gull_texts.txt")
    if os.path.isfile(gull):
        rows = [l.rstrip("\r\n").split("\t") for l in open(gull, encoding="utf-8") if "\t" in l]
        sprites += [(GULL_TEXT_BASE + k, mp.render_any(elf, names, root, int(f), t)) for k, (f, t) in enumerate(rows)]
    sprites.append((QMARK_ID, qmark()))
    sprites += [(PAUSE_TEXT_BASE + k, pause_word(w, font)) for k, w in enumerate(PAUSE_WORDS)]
    sprites.append((PAUSE_TITLE_ID, headline.render_title_centred(PAUSE_TITLE, 160, 32, 24)))
    sprites.append((BLACKREF_ID, Image.open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "media", "black_level_ref.jpg")).convert("RGBA")))
    # the 10 out run's five soundtracks' names for the BGM select (the table's titles of their first loops, in app.c's TEN_LOOP order d, e, a, b, c),
    # in font 0 as the select's other names
    # the card's title rows by class (menu.c CARD_CLASS, CARD_CLASSP): menu.bin's own sit at 105400 and 105450, which the Special Vehicles' colour names
    # (105200 + their text number, up to 105434) run over (a full tuned Corolla's Body color showed "B3 Class /Wangan Beginner"): moved clear of them
    for k, name in enumerate(mp.CLASS_NAMES):
        sprites.append((CLASS_BASE + k, mp.render_text(elf, names, root, 5, name + mp.LANG_TEXT["class"] + "/" + mp.LANG_TEXT["title1"])))
        sprites.append((CLASS_BASE + 100 + k, mp.render_text(elf, names, root, 5, name + mp.LANG_TEXT["class"] + "/")))
    for k, song in enumerate((80, 86, 55, 64, 72)):
        sprites.append((TEN_BGM_BASE + k, mp.render_text(elf, names, root, 0, elf.wstr(elf.u32(mp.BGM_MUSIC + 12 * song + 8)))))
    sprites += [(NAME_GLYPH1_BASE + k, mp.render_text(elf, names, root, 1, c)) for k, c in enumerate(mp.name_chars(elf))]
    sprites += [(CAGE_NAME_BASE + k, mp.render_text(elf, names, root, 0, c[0])) for k, c in enumerate(CAGE_COLORS)]
    for k, c in enumerate(CAGE_COLORS):
        chip = os.path.join(src, c[2]) if len(c) > 2 else ""
        if c[1]:
            sprites.append((CAGE_SWATCH_BASE + k, Image.open(chip).convert("RGBA") if os.path.isfile(chip) else cage_swatch(src, c[1])))
    have = menu_bin_ids(os.path.join(os.path.dirname(os.path.abspath(out)), "menu.bin"))
    import sprids
    for jid in EXTRA_WHOLE:  # (whole, over menu.bin's: the card check's titles with their page numbers)
        sid = sprids.J(jid)
        im = arcade_sprite(mp, elf, names, root, sid) if sid is not None else None
        if im is not None:
            sprites.append((sid, im))
    by_name = {n.split("/")[-1][:-4]: sid for sid, n in names.items()}
    for nm in EXTRA_NAMED + [n for n in by_name if n.startswith("menu_p_card_2_chara_ramp_")]:
        sid = by_name.get(nm)
        im = arcade_sprite(mp, elf, names, root, sid) if sid is not None else None
        if im is not None and sid not in have:
            sprites.append((sid, im))
    cars = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "cars.json"), encoding="utf-8"))
    for k, car in enumerate(cars["rivals"]):  # (the story rivals' cars: see RIVALS in cardb.py)
        sprites.append((mp.TEXT_BASE + 2 + cars["rival_text"] + k, mp.render_text(elf, names, root, 0, car["name"])))
        sprites.append((mp.CARD_COLOR_BASE + cars["rival_text"] + k, mp.render_text(elf, names, root, 2, car["name"])))
    for sid in sorted({car["plate"] for car in cars["rivals"]}):
        im = arcade_sprite(mp, elf, names, root, sid) if sid not in have else None
        if im is not None:
            sprites.append((sid, im))
    for font in EXF_FONTS:
        sprites += [(EXF_BASE + 100 * font + (ord(c) - 32), mp.render_text(elf, names, root, font, c)) for c in map(chr, range(33, 127))]
    # the 10-in-a-row's lines with a full-width space in them (the Japan version's, 39 of 96): menupack.py's cutin_lines split each line of
    # CutInTenRival.txt at any white space, that one too, and kept the words before it (issue 108). Split at the file's own spaces here and
    # rendered whole, over menu.bin's, at the same ids (CUTIN_TEXT_BASE + the line)
    k = 0
    for line in open(f"{root}/{mp.CUTIN_FILE}", encoding="utf-8"):
        f = [w for w in line.strip(" \t\r\n\ufeff").split(" ") if w]
        if len(line.split()) >= 9 and line.split()[0].startswith("ECUTINSERIAL_"):  # (menupack.py's count of the lines)
            if len(f) >= 9 and "\u3000" in f[8]:
                sprites.append((mp.CUTIN_TEXT_BASE + k, mp.render_lines(elf, names, root, mp.CUTIN_FONT, f[8].replace("#", " ").split("\\n"))))
            k += 1
    if lang() != "en":  # the story title page's win streak, 現在 %d 連勝中, around font 2's digits (src/menu.c EXF_JP_STREAK)
        sprites += [(EXF_BASE + 200 + 95 + k, mp.render_text(elf, names, root, 2, t)) for k, t in enumerate(("現在", "連勝中"))]
    # the UV table's cells the race consoles swap in (hud.c UV_BASE + n): the last stretch's big digits and lines (120..139: the km and Remaining of the distance callouts too), the route choice's arrows (218..231), boards and names (246..263), Wrong way (268)
    cells = mp.uv_cells()
    for n in [*range(120, 140), *range(218, 232), *range(246, 264), 268]:
        sid, (u0, v0, u1, v1) = cells[n]
        im = Image.open(f"{root}/{names[sid]}").convert("RGBA")
        w, h = im.size
        sprites.append((UV_BASE + n, im.crop((round(u0 * w), round(v0 * h), round(u1 * w), round(v1 * h)))))
    # the trim colours' own logos and name plates (the Bathurst R, the Evos' RS, the R34 Nur, the GDB spec C, the GC8 type RA: cardb.py, issue 149),
    # which menu.bin (from the cars' own) leaves out
    import json as _json
    cars = _json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "cars.json"), encoding="utf-8"))
    taken = have | {sid for sid, _ in sprites}
    for sid in sorted({c[k] for mk in cars["makers"] if not mk.get("restored") for car in mk["cars"] for c in car["colors"]
                       for k in ("logo", "bglogo", "plate") if c.get(k, 0) > 0} - taken):
        im = arcade_sprite(mp, elf, names, root, sid)
        if im is not None:
            sprites.append((sid, im))
    gem_sprites, gem_pictures, gem_anims = gemballa_extras(mp, elf, names, root, have | {sid for sid, _ in sprites})
    sprites += gem_sprites
    new, idlist, anims = pack_anims(mp, elf, names, root, have | {sid for sid, _ in sprites}, gem_anims, gem_pictures)
    sprites += new
    with open(out, "wb") as f:
        f.write(b"WMN3" + struct.pack("<I", len(sprites)))
        for sid, im in sprites:
            px = im.convert("RGBA").tobytes()
            z = zlib.compress(px, 9)
            f.write(struct.pack("<iHHI", sid, *im.size, len(z)) + z)
        f.write(struct.pack("<I", len(idlist)) + b"".join(struct.pack("<i", i) for i in idlist) + struct.pack("<I", len(anims)))
        for name, frames, nrec, packed in anims:
            f.write(name.encode().ljust(48, b"\0") + struct.pack("<II", len(frames), nrec))
            f.write(b"".join(struct.pack("<II", st, n) for st, n in frames))
            f.write(packed)
    print(f"{len(sprites)} sprites -> {out} ({os.path.getsize(out)} bytes)")
    if os.environ.get("EXTRA_PREVIEW"):
        d = os.environ["EXTRA_PREVIEW"]
        os.makedirs(d, exist_ok=True)
        for sid, im in sprites:
            im.save(os.path.join(d, f"{sid}.png"))


if __name__ == "__main__":
    main()
