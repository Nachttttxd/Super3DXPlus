"""Pack the arcade race HUD sprites the port uses into hud.bin, and every car's meters
into meters.bin (raw RGBA).

usage: hudpack.py <arcade data/sprite dir> <main> <out dir>

hud.bin: "WHD1", u32 count, then per sprite: name[32], u32 w, u32 h, w*h*4 bytes.
meters.bin (tools/meters.json from meterdb.py, by CARDB_PACKS index like src/meterdb.h):
  "WMT2", u32 cars, u32 sprites; cars x 2 views (behind the car, the first person) x 6 zones (3 meters x morning, night) x 9 u16 sprite numbers in
  meterdb's part order (0xffff past the last); sprites x {u32 w, h, file offset}; pixels.
  hud.c loads only the chosen car's. Each car's parts are the meters with the turbo kit's boost dial (meterdb.py KIT: since issue 129 the dial of a
  car with no turbo from the factory is among them, hud.c shows it from the first power tune), so a meters.bin from before no longer matches."""
import json
import os
import struct
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import menupack  # noqa: E402

SPRITES = [
    # shift indicator: the 4/5/6-speed H-patterns, MT/AT tag, gear balls (red = MT, blue = AT; 0 = blank)
    "cons_p_mis_4", "cons_p_mis_5", "cons_p_mis_6", "cons_p_mis_mt", "cons_p_mis_at"] + \
    [f"cons_p_mis_m{i}" for i in range(7)] + [f"cons_p_mis_a{i}" for i in range(7)] + [
    # the own plate under the meters (cons_g_speed.anm): box, class pill, N, 級, km/h, 馬力/,
    # the handling grades (GetHandling's order: DG, D, B, G, HG)
    "cons_p_speed_waku", "cons_p_rank_waku", "cons_p_rank_N", "cons_p_rank_Q", "cons_p_speed_km",
    "cons_p_bariki_bariki", "cons_p_bariki_DG", "cons_p_bariki_D", "cons_p_bariki_B", "cons_p_bariki_G",
    "cons_p_bariki_HG"]

# The plate's digits live in the atlas cons_p_01.png (the per-sprite PNGs for digits are
# placeholders). Rects: name, x, y, w, h (UV entries 55.., 65.. and 77..).
ATLAS = "cons_p_01"
ATLAS_CROPS = [(f"big_{i}", 96 + 40 * i, 4, 40, 36) for i in range(10)] + \
              [(f"big_shadow_{i}", 96 + 40 * i, 40, 40, 36) for i in range(10)] + \
              [(f"small_{i}", 96 + 12 * i, 76, 12, 16) for i in range(10)]

# A player without a card: the title (font 0) and the name (font 1), as clSpriteFont draws them.
TEXTS = [("title", 0, menupack.LANG_TEXT["title1"]),  # 湾岸の新人 / Wangan Beginner
         ("name", 1, menupack.LANG_TEXT["guest"])]  # ＧＵＥＳＴ / GUEST

# The own plate's pieces as clMeterConsole sets them (its constructor, setHandling): entries of the UV table below, rects of
# cons_p_01.png. The sprites' own PNGs are drafts that the game never shows: a single-letter grade stands at the cell's right
# there (a gap after "HP/"), and the export dump's say 馬力/ and 級 (its atlas has "HP/", and nothing for 級).
PLATE_ATLAS = {"cons_p_speed_waku": (124, 168, 204, 64),    # 53
               "cons_p_rank_waku": (424, 76, 48, 16),       # 36
               "cons_p_rank_Q": (492, 92, 16, 16),          # 52
               "cons_p_speed_km": (472, 76, 36, 16),        # 54
               "cons_p_bariki_bariki": (216, 76, 28, 16),   # 76
               "cons_p_bariki_B": (244, 76, 20, 16),        # 87
               "cons_p_bariki_D": (264, 76, 20, 16),        # 88
               "cons_p_bariki_DG": (284, 76, 20, 16),       # 89
               "cons_p_bariki_G": (304, 76, 20, 16),        # 90
               "cons_p_bariki_HG": (324, 76, 20, 16)}       # 91

# The time attack's column (clTimeAttackConsole, clTotalTimeConsole, clSectionTimeConsole,
# clTimeConsole). Its labels "till goal" and "TIME" are sprites of their own; the rest comes
# from the atlas the way the consoles set it, clSpriteAnime::setImageReplaceUV(slot, n):
# entry n of the UV table that the static constructor 0x8a10cc8 builds at 0x9803c80, here
# as pixel rects (x, y, w, h) of cons_p_01.png.
TA_SPRITES = ["cons_p_finish_made", "cons_p_ltime_time"]
_FINISH = [(4, 260), (60, 260), (116, 260), (172, 260), (228, 260), (324, 260), (380, 260), (436, 260), (4, 308), (60, 308)]
TA_CROPS = [("ta_total", 4, 232, 96, 20),        # 21 TOTAL TIME
            ("ta_quote1", 300, 232, 20, 20),     # 32 '
            ("ta_quote2", 320, 232, 20, 20),     # 33 "
            ("ta_section", 244, 136, 92, 16),    # 114 SECTION TIME
            ("ta_pill", 4, 928, 160, 32),        # 182 the red strip under TOTAL TIME
            ("map_waku", 4, 4, 92, 140),         # 75 the minimap's frame
            ("time_extend", 508, 48, 256, 32),   # 211 TIME EXTEND
            ("goal_dot", 156, 308, 40, 48),      # 131
            ("goal_km", 112, 308, 40, 48),       # 132
            ("goal_m", 284, 260, 40, 48)] + \
    [(f"ta_{i}", 100 + 20 * i, 232, 20, 20) for i in range(10)] + \
    [(f"ltime_{i}", 4 + 24 * i, 144, 24, 24) for i in range(10)] + \
    [(f"ltime_s_{i}", 4 + 24 * (i % 5), 168 + 24 * (i // 5), 24, 24) for i in range(10)] + \
    [(f"goal_{i}", x, y, 56, 48) for i, (x, y) in enumerate(_FINISH)] + \
    [(f"map_name_{k}", x, y, 128, 16) for k, (x, y) in enumerate(  # setMapNameTa, by car.c course (card)
        [(256, 384), (256, 400), (384, 528), (384, 544), (384, 592), (384, 608),  # ids 0..4, 6: UV 185 186 202 203 206 207
         # ids 8, 9, 14, 10, 12, 13: UV 209 199 210 208 204 205
         (384, 480), (256, 608), (384, 464), (384, 624), (384, 560), (384, 576)])] + \
    [("rec_your", 240, 104, 104, 16),   # 116 YOUR RECORD (clTimeAttackConsoleInfos)
     ("rec_time", 240, 120, 104, 16),   # 117 RECORD TIME
     ("rec_dash", 328, 168, 16, 20),    # 119 - for each digit of a record not set
     ("buyin_refuse", 508, 80, 104, 36)] + \
    [(f"sign_{k + 1}", x, y, 64, 64) for k, (x, y) in enumerate(  # clSignConsole's E2DSign 1..14 (UV table 0x93ceea0)
        [(892, 48), (892, 112), (892, 176), (892, 240),   # red: hairpin left/right, S left/right
         (828, 48), (828, 112), (828, 176), (828, 240),   # orange: curve left/right, S left/right
         (764, 48), (764, 112),                           # blue: keep left/right at a fork
         (956, 48), (956, 112), (956, 240), (956, 176)])]  # ! caution, green: straight, left, right
# clTimeConsole::setMapName(EMapText) (any mode but the time attack's): EMapText 1..19 ->
# UV ids at 0x93ceda0 -> rects of the UV table (0 is blank)
_MAP_TEXT_UV = [185, 186, 187, 188, 189, 190, 191, 194, 193, 192, 197, 195, 196, 200, 201, 199, 198, 209, 210]
_UV_RECT = {**{n: (256, 384 + 16 * (n - 185)) for n in range(185, 200)},
            **{n: (384, 496 + 16 * (n - 200)) for n in range(200, 209)}, 209: (384, 480), 210: (384, 464)}
TA_CROPS += [(f"map_text_{k + 1}", *_UV_RECT[n], 128, 16) for k, n in enumerate(_MAP_TEXT_UV)]
# the class on the plate (clMeterConsole::setClass): its letters and digits, UV 37..51 of
# the table above (N A B C at y 76, S and 0..9 at y 92, 12 x 16 each)
TA_CROPS += [(f"rank_{c}", 360 + 12 * k, 76, 12, 16) for k, c in enumerate("NABC")] + [("rank_S", 360, 92, 12, 16)] + \
    [(f"rank_{d}", 372 + 12 * d, 92, 12, 16) for d in range(10)]

MAX_PARTS = 9

# The port's own screens' text (hud.c hud_ui_text) in the game's font 3: its ASCII glyphs one by one, then a 1x1 sprite holding the
# measures (the capitals' top and bottom rows in the cell, the half-width advance, the cell), as src/hud.c's SPR_FONT has them.
FONT_ID = 3
FONT_CHARS = [chr(c) for c in range(0x20, 0x7F)]


def drop_guide_frame(im):
    """Some sprites carry an opaque 1px red layout frame that the game never shows."""
    w, h = im.size
    edge = [(x, 0) for x in range(w)] + [(x, h - 1) for x in range(w)] + \
           [(0, y) for y in range(h)] + [(w - 1, y) for y in range(h)]
    if all(im.getpixel(p) == (255, 0, 0, 255) for p in edge):
        for p in edge:
            im.putpixel(p, (0, 0, 0, 0))
    return im


def open_sprite(sprite_dir, name, first="png"):
    """a sprite as RGBA: <name>.png, or <name>.tga where the dump has only that (the export build's R35 needles). first: the file the
    arcade's sprite table names, taken where there are both"""
    for ext in ("png", "tga") if first != "tga" else ("tga", "png"):
        path = f"{sprite_dir}/{name}.{ext}"
        if os.path.exists(path):
            return Image.open(path).convert("RGBA")
    raise FileNotFoundError(f"{sprite_dir}/{name}.png (or .tga)")


def pack_hud(sprite_dir, main, out):
    elf = menupack.Elf(main)
    names = menupack.sprite_names(elf)
    root = os.path.dirname(os.path.dirname(os.path.abspath(sprite_dir)))  # names are data/sprite/x.png
    with open(out, "wb") as f:
        f.write(b"WHD1" + struct.pack("<I", len(SPRITES) + len(ATLAS_CROPS) + len(TEXTS) + len(TA_SPRITES) + len(TA_CROPS) + len(FONT_CHARS) + 1))

        def put(name, im):
            f.write(name.encode().ljust(32, b"\0") + struct.pack("<II", *im.size) + im.tobytes())
        atlas = open_sprite(sprite_dir, ATLAS)
        for n in SPRITES:
            if n in PLATE_ATLAS:
                x, y, w, h = PLATE_ATLAS[n]
                put(n, atlas.crop((x, y, x + w, y + h)))
            else:
                put(n, drop_guide_frame(open_sprite(sprite_dir, n)))
        for n, x, y, w, h in ATLAS_CROPS:
            put(n, atlas.crop((x, y, x + w, y + h)))
        for n, font, text in TEXTS:
            put(n, menupack.render_text(elf, names, root, font, text))
        for n in TA_SPRITES:
            put(n, drop_guide_frame(open_sprite(sprite_dir, n)))
        for n, x, y, w, h in TA_CROPS:
            put(n, atlas.crop((x, y, x + w, y + h)))
        for c in FONT_CHARS:
            put("font_%02x" % ord(c), menupack.render_text(elf, names, root, FONT_ID, c))
        _, half, _, cell = struct.unpack_from("<4I", elf.d, elf.off(menupack.FONT_TABLE + 36 * FONT_ID))
        box = menupack.render_text(elf, names, root, FONT_ID, "H").getchannel("A").point(lambda v: 255 if v > 40 else 0).getbbox()
        put("font_meta", Image.frombytes("RGBA", (1, 1), bytes([box[1], box[3] - 1, half, cell])))


def pack_meters(sprite_dir, main, out):
    # the file each sprite's table entry names: the Japan dump has the R35s' needles twice, as the .tga the arcade loads and as a .png it does not
    # (a draft: the first person view's was drawn 78 px long over a dial of radius 67, past its rim: issue 121)
    ext = {os.path.splitext(os.path.basename(n))[0]: os.path.splitext(n)[1][1:].lower() for n in menupack.sprite_names(menupack.Elf(main)).values()}
    here = os.path.dirname(os.path.abspath(__file__))
    mj = json.load(open(f"{here}/meters.json"))
    packs = list(json.load(open(f"{here}/cars.json"))["packs"])  # CARDB_PACKS' order
    order, index = [], []
    for folder in packs:
        for view in (mj["cars"], mj["cars_in"]):  # (behind the car, then the first person view's: its own dials for some cars)
            for zone in view[folder]:
                assert len(zone) <= MAX_PARTS, folder
                for n in zone:
                    if n not in order:
                        order.append(n)
                index += [order.index(n) for n in zone] + [0xFFFF] * (MAX_PARTS - len(zone))
    ims = [open_sprite(sprite_dir, n, ext.get(n, "png")) for n in order]
    off = 12 + 2 * len(index) + 12 * len(ims)
    table = b""
    for im in ims:
        table += struct.pack("<3I", *im.size, off)
        off += im.size[0] * im.size[1] * 4
    with open(out, "wb") as f:
        f.write(b"WMT2" + struct.pack("<2I", len(packs), len(ims)))
        f.write(struct.pack(f"<{len(index)}H", *index) + table)
        for im in ims:
            f.write(im.tobytes())
    print("meters.bin: %d cars, %d sprites, %.1f MB" % (len(packs), len(ims), off / 1e6))


if __name__ == "__main__":
    pack_hud(sys.argv[1], sys.argv[2], f"{sys.argv[3]}/hud.bin")
    pack_meters(sys.argv[1], sys.argv[2], f"{sys.argv[3]}/meters.bin")
