"""Read the arcade's car select data out of `main` by running its own lookup functions
(under the unicorn x86 emulator) and write tools/cars.json and src/cardb.h.

usage: cardb.py <main> <arcade data/car dir>

- get_car_from_maker(maker, -1) (A(0x88ec0e0)): the cars on each maker's page (car ids index
  the car table at 0x9417720: {folder name, id}).
- nsCarParts' table at A(0x9419ea0) {car, first model, last model, ...}: the models of a car.
  A model is one paint: the colour select steps through them (a few belong to another
  car id, e.g. the Evo IV RS is the GSR's white).
- GetCarData(model) (A(0x8568754)) +0x20: the car's stock horsepower (GetHorsePower at power 0).
- get_car_model_data(model) (A(0x88dc0c8)): +0 and +4 the car's name in two lines (the card's
  Type, clSeqCardDisp1), +8 colour name (UTF-8), +0xc colour swatch,
  +0x14 car logo, +0x18 drive layout, +0x1c gears (menu_p_carsel_speed_4..6), +0x24 the
  background logo, +0x2c the car's name plate. +0x10 and +0x20 are the model's own logos: a trim's where a colour is one
  (the Bathurst R FD3S, the Evos' RS, the R34 Nür, the GDB spec C, the GC8 type RA: issue 149), set by every model's case
  (+0x14 and +0x24 only by a car's first); +0 / +4 and +0x2c likewise the trim's name and plate.
- nsCarParts::CarIDGetFromModelID (A(0x893dd48)), BNGCarIDGetFromCarID (A(0x893cd6c)): the car of
  a model and its ECarType for yt::CSetting::GetSettingPt.
- the special (custom) colours: get_car_color_name_icon (A(0x88e9ad8), the card's colour bonus uses it) by car id and model gives
  the car's ten names (UTF-8 at +0x3c, +4 each) and swatches (+0x10); a car's car.lua BodyCustomColorTexture holds their ten paints
  (colB01..colB10), which pack_cars.py packs after the normal ones (so custom i is the pack's paint npaint + i). The card's
  renewal count (card +0x166, mseqFlowRenewal A(0x88c71fc) bumps it each time the card's 60 plays run out; the first ten
  renewals run seqCardCustomColorBonus A(0x87cc014): custom colour n for the nth) unlocks them in order. The R35 has none.
- the hidden cars (get_car_from_maker(maker, k), k 0..7: the maker's list with one car swapped
  for the k-th hidden one) as a seventh maker, HIDDEN, after the six (the port's own page,
  menu.c's "Maybe......Hidden Cars?"); their models after the others' in CARDB_PACKS, so the
  others keep their places. The taxis and the driving school car have no colour name: the
  port names their one colour (HIDDEN_COLOR); the Aristo taxi has no ECarType of its own
  (0): it drives as the Aristo.
- car.lua and wheel_list.lua: yt::STireDimension, the hubs (TireLocation.normal), the tyre
  radius (every tyre model is 3.14 across the hub, times TireStatus.scale's scale_zy) and the
  wheel's spoke count, all in mm.
"""
from wmmtaddr import A, lang  # the arcade addresses of the build being read, its text language
import json
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "stage"))
import lualite  # noqa: E402

from unicorn import UC_ARCH_X86, UC_MODE_32, Uc
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ESP

TYRE_RADIUS = 3.14  # dm, the tyre models' half height
MAKERS = ["GEMBALLA", "MAZDA", "MITSUBISHI", "NISSAN", "SUBARU", "TOYOTA"]
SPEED_GEARS = {3824: 4, 3825: 5, 3826: 6}  # the Japan build's ids; main() ranks the build's own (they move)
HIDDEN_MAKERS = [5, 5, 4, 5, 5, 1, 5, 3]  # the maker each hidden car swaps into
HIDDEN_COLOR = ({43: "Private taxi", 52: "Private taxi", 51: "Driving school car"} if lang() == "en"
                else {43: "個人タクシー", 52: "個人タクシー", 51: "教習車"})
HIDDEN_TYPE = {43: 32}  # the Aristo taxi: the Aristo's
# labels the saves tell apart (src/app.c car_by_label) from the cars they share a name with
HIDDEN_LABEL = {50: "TOYOTA HIACE HIGH LIFT", 51: "Mazda Mazdaspeed Atenza [GG3P]（教習車仕様）"}
# the story rivals' own cars, for the player to drive (the port's): after the hidden cars on their page (the page goes round, so the
# first of them, the Devil Z, has the hidden cars on its left and the rest on its right). Each drives as its standard car: { its model
# (data/characar, CHARA_* of the story's table), the standard car's folder, its label (the saves'), its driver (shown where a colour's
# name is), which of the standard car's swatches (its colours, then the
# special ones) is nearest to its own }. The Blackbird is the 3.8 RS where the Gemballa cars are, else
# the Z33 the export build's story has for it: one car, one label.
RIVAL_BLACKBIRD = 1  # its place among them
RIVALS = [
    ("nis_S30_Akio", "nis_S30", "Devil Z", "Devil Z", 5),
    (("nis_Z33_Shima", "gem_964_38RS_Shima1st"), ("nis_Z33", "gem_964_38RS"), "Blackbird", "Blackbird", (4, 4)),
    ("nis_bnr32_Reina2nd", "nis_BNR32", None, "Reina", 1),  # (the 10-in-a-row's and the story's second of hers)
    ("maz_FC3S_Kijima", "maz_FC3S", None, "Kijima", 1),
    ("maz_FC3S_Ko", "maz_FC3S", None, "Ko", 2),
    ("maz_FD3S_Masaki", "maz_FD3S", None, "Masaki", 0),
    ("maz_FD3S_Ogishima", "maz_FD3S", None, "Ogishima", 3),
    ("maz_FD3S_Oki", "maz_FD3S", None, "Oki", 8),
    ("maz_FD3S_Ota", "maz_FD3S", None, "Ota", 9),
    ("mit_CP9A5_Eiji", "mit_CP9A5_GSR", None, "Eiji", 6),
    ("mit_CP9A6_Maki", "mit_CP9A6_GSR", None, "Maki", 1),
    ("nis_S15_Rikako", "nis_S15", None, "Rikako", 12),
    ("nis_Z31_Akio", "nis_Z31", None, "Akio", 2),
    ("nis_Z31_Harada", "nis_Z31", None, "Harada", 3),
    ("nis_Z32_Makoto", "nis_Z32", None, "Makoto", 2),
    ("nis_Z32_Yamashita", "nis_Z32", None, "Yamashita", 0),
    ("toy_JZA80_Aizawa", "toy_JZA80", None, "Aizawa", 0),
    ("toy_UCF10_Gachan", "toy_UCF10", None, "Gacchan", 4),
    # (the 10-in-a-row's)
    ("nis_BCNR33_Kuroki", "nis_BCNR33", None, "Kuroki", 3),
    ("nis_BNR32_Tomoya", "nis_BNR32", None, "Tomoya", 1),
    ("nis_BNR34_Goto", "nis_BNR34", None, "Goto", 2),
    ("nis_BNR34_Yamamoto", "nis_BNR34", None, "Yamamoto", 5),
    ("sub_GC8_Makoto", "sub_GC8", None, "Makoto", 1),
]
# the labels' car names, the same in both builds (a save's car is its label)
RIVAL_CAR = {"maz_FC3S": "Mazda RX－7 [FC3S]", "maz_FD3S": "Mazda RX－7 [FD3S]", "mit_CP9A5_GSR": "MITSUBISHI LANCER EVOLUTION V [CP9A]",
             "mit_CP9A6_GSR": "MITSUBISHI LANCER EVOLUTION VI [CP9A]", "nis_S15": "NISSAN SILVIA [S15]", "nis_Z31": "NISSAN FAIRLADY Z [Z31]",
             "nis_Z32": "NISSAN FAIRLADY Z [Z32]", "toy_JZA80": "TOYOTA SUPRA [JZA80]", "toy_UCF10": "TOYOTA CELSIOR [UCF10]",
             "nis_BCNR33": "NISSAN SKYLINE GT－R [BCNR33]", "nis_BNR32": "NISSAN SKYLINE GT－R [BNR32]", "nis_BNR34": "NISSAN SKYLINE GT－R [BNR34]",
             "sub_GC8": "SUBARU IMPREZA [GC8]"}
# their cars' grades, issue 168: the arcade's own where the car type its story drives them as (rivaldb.h's ECarType) has one grade only (the FC3S's
# GT-X, the Zs' 300ZX, the GC8's Version VI, ...), else the Maximum Tune wiki's story page (wikiwiki.jp/wmmt) and the manga's article (ja.wikipedia.org):
# the FD3S's Type R (not the Bathurst R of the same type), the Evos' RS (not the GSR), the R34s' V-specII (not the Nur). Reina's and Tomoya's R32 and
# Gacchan's Celsior have no grade in the arcade and keep their labels. (Д, Е, Б: the arcade's V, VI, II, as the standard cars')
RIVAL_TRIM = {"maz_FC3S_Kijima": "Mazda Savanna RX－7 GT－X [FC3S]", "maz_FC3S_Ko": "Mazda Savanna RX－7 GT－X [FC3S]",
              "maz_FD3S_Masaki": "Mazda RX－7 Type R [FD3S]", "maz_FD3S_Ogishima": "Mazda RX－7 Type R [FD3S]",
              "maz_FD3S_Oki": "Mazda RX－7 Type R [FD3S]", "maz_FD3S_Ota": "Mazda RX－7 Type R [FD3S]",
              "mit_CP9A5_Eiji": "MITSUBISHI LANCER EVOLUTION Д RS [CP9A]", "mit_CP9A6_Maki": "MITSUBISHI LANCER EVOLUTION Е RS [CP9A]",
              "nis_S15_Rikako": "NISSAN SILVIA spec－R [S15]", "nis_Z31_Akio": "NISSAN FAIRLADY Z 300ZX [Z31]",
              "nis_Z31_Harada": "NISSAN FAIRLADY Z 300ZX [Z31]", "nis_Z32_Makoto": "NISSAN FAIRLADY Z 300ZX [Z32]",
              "nis_Z32_Yamashita": "NISSAN FAIRLADY Z 300ZX [Z32]", "toy_JZA80_Aizawa": "TOYOTA SUPRA RZ [JZA80]",
              "nis_BCNR33_Kuroki": "NISSAN SKYLINE GT－R V－spec [BCNR33]", "nis_BNR34_Goto": "NISSAN SKYLINE GT－R V－specБ [BNR34]",
              "nis_BNR34_Yamamoto": "NISSAN SKYLINE GT－R V－specБ [BNR34]", "sub_GC8_Makoto": "SUBARU IMPREZA WRX STi Version Е [GC8]"}
RIVAL_TEXT = 900  # their names: TEXT_FIRST + this + k (extrapack.py makes them, and the card's: menupack.py CARD_COLOR_BASE + this + k)
RIVAL_PLATE = {0: "cons_p_rival_car_devilz_name_001", 1: "cons_p_rival_car_bb_name_001"}  # the race's name plates of these two's own
# the arcade's models of them (emCarModelID, what a ghost's card has for a car; the Blackbird's second is the other build's)
RIVAL_MODELS = [(282,), (247, 277), (273,), (255,), (256,), (250,), (292,), (252,), (251,), (260,), (259,), (283,), (280,), (281,), (278,), (279,), (286,), (287,),
                (263,), (275,), (261,), (262,), (285,)]
# the cars the Japan and the export builds name differently (a save's car is its label, src/app.c car_by_label): one build's
# card found under the other's name (a garage moved between them, issue 79)
LABEL_ALIASES = [("Mazda ROADSTER [NCEC]", "Mazda MX－5 [NCEC]"), ("Mazda Mazdaspeed Atenza [GG3P]", "Mazda Mazdaspeed6 [GG3P]"),
                 ("TOYOTA ARISTO V300 [JZS161]（個タク仕様）", "TOYOTA ARISTO V300 [JZS161]（Taxi）"),
                 ("TOYOTA CELSIOR [UCF10]（個タク仕様）", "TOYOTA CELSIOR [UCF10]（Taxi）")]
# the export build with the Japan build's Gemballa cars (tools/gemballa.py, issue 79): the makers whose data came from the Japan
# dump are marked "restored" in cars.json, and their new colour names (the special colours') come after every other: menu.bin
# (menupack.py) is made from the rest alone, so it is the same file with or without them; menu_extra.bin carries theirs
RESTORED = bool(os.environ.get("SUPER3DX_GEMBALLA"))
TEXT_FIRST = 100002  # menupack.py: TEXT_BASE + 2 fixed texts, then the colour names


def dyn_symbol(path, name):
    """the address of an exported symbol of the arcade executable (the builds move their functions: A() only covers what its table lists)"""
    d = open(path, "rb").read()
    shoff, = struct.unpack_from("<I", d, 32)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", d, 46)
    secs = [struct.unpack_from("<10I", d, shoff + i * shentsize) for i in range(shnum)]
    nm = lambda off, base: d[base + off:d.index(bytes(1), base + off)].decode()
    by = {nm(s[0], secs[shstrndx][4]): s for s in secs}
    dynsym, dynstr = by[".dynsym"], by[".dynstr"]
    for i in range(dynsym[5] // 16):
        st_name, st_value, _, _, _, shndx = struct.unpack_from("<IIIBBH", d, dynsym[4] + i * 16)
        if st_value and shndx and nm(st_name, dynstr[4]) == name:
            return st_value
    raise KeyError(name)


class Main:
    def __init__(self, path):
        self.b = open(path, "rb").read()
        shoff, = struct.unpack_from("<I", self.b, 0x20)
        se, sn = struct.unpack_from("<HH", self.b, 0x2E)
        self.secs = [struct.unpack_from("<10I", self.b, shoff + i * se) for i in range(sn)]
        self.mu = mu = Uc(UC_ARCH_X86, UC_MODE_32)
        lo = min(s[3] for s in self.secs if s[3]) & ~0xFFF
        hi = (max(s[3] + s[5] for s in self.secs if s[3]) + 0xFFF) & ~0xFFF
        mu.mem_map(lo, hi - lo)
        for s in self.secs:
            if s[3] and s[1] != 8:  # not NOBITS
                mu.mem_write(s[3], self.b[s[4]:s[4] + s[5]])
        mu.mem_map(0x1FF00000, 0x100000)
        mu.mem_map(0x10000000, 0x1000)
        self.w32(A(0x97ED890), 1)  # teSingleton<clMain>: get_car_from_maker builds it when missing

    def w32(self, a, v):
        self.mu.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))

    def r32(self, a):
        return struct.unpack("<i", self.mu.mem_read(a, 4))[0]

    def call(self, fn, *args):
        sp = 0x1FFFF000 - 4 * len(args) - 4
        self.w32(sp, 0x10000000)
        for i, a in enumerate(args):
            self.w32(sp + 4 + 4 * i, a)
        self.mu.reg_write(UC_X86_REG_ESP, sp)
        self.mu.emu_start(fn, 0x10000000, count=1000000)
        return struct.unpack("<i", struct.pack("<I", self.mu.reg_read(UC_X86_REG_EAX)))[0]

    def cstr(self, va):
        data = bytes(self.mu.mem_read(va, 256))
        return data[:data.index(b"\0")].decode("utf8")


def cstring(t):
    return '"%s"' % t.replace("\\", "/").replace('"', "'")


def main():
    m = Main(sys.argv[1])
    COLOR_ICON = dyn_symbol(sys.argv[1], "_Z23get_car_color_name_iconiii")
    car_dir = sys.argv[2]
    folders = [m.cstr(m.r32(A(0x9417720) + 8 * k)) for k in range(56)]
    ranges = {}
    for i in range(0x79):
        e = struct.unpack("<5i", m.mu.mem_read(A(0x9419EA0) + 20 * i, 20))
        ranges.setdefault(e[0], e[1:3])
    # the ids of the 4, 5 and 6 speed gearboxes ascend with the gear count, but a build moves them
    ids = sorted({m.r32(m.call(A(0x88DC0C8), model) + 28) for a, b in ranges.values() for model in range(a, b + 1)})
    if len(ids) == 3:
        SPEED_GEARS.clear()
        SPEED_GEARS.update({gid: 4 + n for n, gid in enumerate(ids)})
    texts, packs, makers, gone = [], {}, [], []
    model_data = m.call(A(0x88DC0C8), 0)  # (the function's one static answer, filled anew by each call)
    on_disk = {f.lower(): f for f in os.listdir(car_dir)}
    lists = []
    for mk in range(6):
        p = m.call(A(0x88EC0E0), mk, -1)
        lists.append([m.r32(p + 4 + 4 * i) for i in range(m.r32(p))])
    # A maker whose cars have no data on disk is not offered (the export build ships Gemballa's folders empty and its
    # select screen has five makers: the picture frames follow them, so the port's list must too). Only leading makers
    # can go: menu.c's CAROUSEL rows are found by CARDB_MAKER0 + maker.
    skip = [mk for mk in range(6)
            if lists[mk] and not any(os.path.isfile(f"{car_dir}/{folders[k]}/car.lua") for k in lists[mk])]
    if skip != list(range(len(skip))):
        raise SystemExit("cardb.py: makers %s have no car data; only the first makers can be left out" % skip)
    if skip:
        print("makers left out, no car data: %s" % ", ".join(MAKERS[mk] for mk in skip))
    restored = [0] if RESTORED and 0 not in skip and lists[0] else []  # (GEMBALLA, from the Japan dump)
    if RESTORED and not restored:
        raise SystemExit("cardb.py: SUPER3DX_GEMBALLA is set but the Gemballa cars have no car data in the dump's view")
    deferred = []  # (a restored maker's special colours: their names numbered after all the others)
    hidden = []
    for h, mk in enumerate(HIDDEN_MAKERS):
        p = m.call(A(0x88EC0E0), mk, h)
        swapped = [m.r32(p + 4 + 4 * i) for i in range(m.r32(p))]
        hidden += [k for k in swapped if k not in lists[mk]]
    for mk, ids in enumerate(lists + [hidden]):
        cars = []
        for k in ids:
            if mk == 6:  # the hidden cars' folders as on disk (toy_UCF10_TAXI is toy_UCF10_taxi)
                folders[k] = on_disk.get(folders[k].lower(), folders[k])
            colors = []
            for model in range(ranges[k][0], ranges[k][1] + 1):
                for off in (0, 4, 0x10, 0x20, 0x2C):  # (a case that leaves one alone: 0, not the model before's)
                    m.w32(model_data + off, 0)
                d = m.call(A(0x88DC0C8), model)
                v = [m.r32(d + 4 * i) for i in range(12)]
                name = m.cstr(v[2]) or (HIDDEN_COLOR.get(k, "") if mk == 6 else "")
                if not name:  # a hidden car (the Aristo taxi): no colour of its own
                    continue
                car = m.call(A(0x893DD48), model, 1)
                base = m.call(A(0x893DD48), model, 0)
                # the car folder that paints this model: the variant's own (the Evo IV RS),
                # else the base car's (the Bathurst FD3S is the FD3S in its first colour)
                owner = car if os.path.isdir(f"{car_dir}/{folders[car]}") else base
                paint = len(packs.setdefault(folders[owner], []))
                ctype = m.call(A(0x893CD6C), car) or m.call(A(0x893CD6C), base) or HIDDEN_TYPE[car]
                if name not in texts:
                    texts.append(name)
                packs[folders[owner]].append(model)
                trim = "%s %s" % (m.cstr(v[0]).strip(), m.cstr(v[1])) if v[0] and v[1] else ""
                colors.append(dict(model=model, name=name, text=TEXT_FIRST + texts.index(name), swatch=v[3],
                                   folder=folders[owner], paint=paint, type=ctype, gears=SPEED_GEARS[v[7]],
                                   logo=max(v[4], 0), bglogo=max(v[8], 0), plate=max(v[11], 0), trim=trim))
            custom = []
            owner_folder = colors[0]["folder"] if colors else folders[k]
            lua_path = f"{car_dir}/{owner_folder}/car.lua"
            if colors and os.path.isfile(lua_path):
                lua = lualite.load(lua_path)
                n_custom = min(10, len(lua.get("BodyCustomColorTexture", {}).get("normal", []) or []))
                if n_custom:
                    base_id = m.call(A(0x893DD48), ranges[k][0], 0)
                    p = m.call(COLOR_ICON, base_id, ranges[k][0], 0) & 0xFFFFFFFF
                    paint0 = len(packs[owner_folder])
                    for i in range(n_custom):
                        name = m.cstr(m.r32(p + 0x3C + 4 * i))
                        custom.append(dict(text=None, name=name, swatch=m.r32(p + 0x10 + 4 * i), paint=paint0 + i))
                        if mk in restored:
                            deferred.append(custom[-1])
                            continue
                        if name not in texts:
                            texts.append(name)
                        custom[-1]["text"] = TEXT_FIRST + texts.index(name)
            d = m.call(A(0x88DC0C8), ranges[k][0])
            v = [m.r32(d + 4 * i) for i in range(12)]
            hp = m.r32(m.call(A(0x8568754), ranges[k][0]) + 0x20)
            label = HIDDEN_LABEL.get(k, "%s %s" % (m.cstr(v[0]).strip(), m.cstr(v[1]))) if mk == 6 else \
                "%s %s" % (m.cstr(v[0]).strip(), m.cstr(v[1]))
            cars.append(dict(car=k, folder=folders[k], label=label,
                             lines=[m.cstr(v[0]), m.cstr(v[1])],
                             logo=v[5], drive=v[6], speed=v[7], bglogo=v[9], plate=v[11], hp=hp, colors=colors, custom=custom))
        if mk in skip:  # (its packs and colour names are in the lists above all the same: their numbering stays the Japan build's)
            gone += [dict(maker=mk, car=i, label=c["label"], hp=c["hp"], type=c["colors"][0]["type"] if c["colors"] else 0)
                     for i, c in enumerate(cars)]
            continue
        makers.append(dict(name=(MAKERS + ["HIDDEN"])[mk], cars=cars, **({"restored": True} if mk in restored else {})))
    # the rivals' cars (apart from the makers in cars.json: menu.bin is made from those and stays as it is; menu_extra.bin has what they add)
    import sprids
    pic = sprids.table(sys.argv[1])[1]
    gem = int(0 not in skip)
    rs_place = next(i for i, k in enumerate(lists[0]) if folders[k] == "gem_964_38RS")
    z33 = next(c for mk in makers if mk["name"] == "NISSAN" for c in mk["cars"] if c["folder"] == "nis_Z33")
    rs = next((dict(type=g["type"], hp=g["hp"]) for g in gone if g["maker"] == 0 and g["car"] == rs_place), None)
    if not rs:
        c = makers[0]["cars"][rs_place]
        rs = dict(type=c["colors"][0]["type"], hp=c["hp"])
    blackbird = [(z33["colors"][0]["type"], z33["hp"]), (rs["type"], rs["hp"])]
    rivals = []
    for i, (model, base, label, name, shade) in enumerate(RIVALS):
        if i == RIVAL_BLACKBIRD:
            model, base, shade = model[gem], base[gem], shade[gem]
        bm, bc = next((a, b) for a, mk in enumerate(makers[:-1]) for b, c in enumerate(mk["cars"]) if any(x["folder"] == base for x in c["colors"]))
        std = makers[bm]["cars"][bc]
        col = next(x for x in std["colors"] if x["folder"] == base)
        # (the name shown, issue 168: RIVAL_TRIM's with the driver's; the label stays as it was, a save's car)
        trim = "%s (%s)" % (RIVAL_TRIM[model], name) if not label and model in RIVAL_TRIM else None
        rivals.append(dict(chara=model, base=[bm, bc], label=label or "%s (%s)" % (RIVAL_CAR[base], name), name=name, models=RIVAL_MODELS[i], trim=trim,
                           logo=std["logo"], drive=std["drive"], speed=std["speed"], bglogo=std["bglogo"],
                           plate=pic[RIVAL_PLATE[i]] if i in RIVAL_PLATE else std["plate"], hp=std["hp"],
                           swatch=(std["colors"] + std["custom"])[shade]["swatch"], type=col["type"], gears=col["gears"]))
    n_std_texts = len(texts)
    for x in deferred:
        if x["name"] not in texts:
            texts.append(x["name"])
        x["text"] = TEXT_FIRST + texts.index(x["name"])
    # each car's card name (menu.bin's CARD_CAR_BASE + 2 * card): the standard cars' places in order, the restored makers' after
    # them, so the numbering is the same with or without them
    n_card = 0
    for want in (False, True):
        for mk in makers:
            if bool(mk.get("restored")) == want:
                for c in mk["cars"]:
                    c["card"] = n_card
                    n_card += 1
    hidden_packs = [c["folder"] for c in makers[-1]["cars"]]
    folder_list = sorted(f for f in packs if f not in hidden_packs) + hidden_packs
    wheel_list = lualite.load(f"{car_dir}/../wheel_list.lua", {"AbsPath": "data/"})["WheelList"]
    tyres = {}
    for f in folder_list:
        if not os.path.isfile(f"{car_dir}/{f}/car.lua"):  # the export build ships some cars' folders empty
            print(f"warning: no car data for {f}: left without tyres")
            tyres[f] = [0.0] * 6 + [5]
            continue
        car = lualite.load(f"{car_dir}/{f}/car.lua")
        loc, sc = car["TireLocation"]["normal"], car["TireStatus"]["scale"][0]
        wheel = next((w for w in wheel_list if w.get("name") == car["TireStatus"].get("wheel_name")), {})
        tyres[f] = [round(v, 1) for k in (0, 1) for v in (loc[k][0] * 100, TYRE_RADIUS * sc[k]["scale_zy"] * 100,
                                                          loc[k][1] * 100)] + [wheel.get("spoke", wheel.get("soke", 5))]
    out = dict(makers=makers, texts=texts, std_texts=n_std_texts, packs={f: len(packs[f]) for f in folder_list},
               rivals=rivals, rival_first=len(makers[-1]["cars"]), rival_text=RIVAL_TEXT)
    here = os.path.dirname(os.path.abspath(__file__))
    json.dump(out, open(f"{here}/cars.json", "w"), ensure_ascii=False, indent=1)

    h = ["/* Generated by tools/cardb.py from the arcade's car select data: do not edit. */",
         "#ifndef CARDB_H", "#define CARDB_H", "", '#include "rivaldb.h" /* (the story rivals\' models: RIVALCHAR_*) */', "",
         "typedef struct {",
         "  int swatch, name;  /* colour swatch sprite, colour name text sprite (menu.bin) */",
         "  int pack, paint;   /* the car model file (CARDB_PACKS) and its paint */",
         "  int type, gears;   /* ECarType for the physics, forward gears */",
         "  int logo, bglogo, plate; /* this colour's model's own (a trim's: the Bathurst R, the Nur; 0 the car's) */",
         "  const char *trim;  /* its name where it is another than the car's (else NULL) */",
         "} cardb_color;", "",
         "typedef struct {",
         "  int swatch, name;  /* a special colour's swatch and name text sprites (menu.bin) */",
         "  int paint;         /* its paint in the car's pack (the pack's normal paints, then these) */",
         "} cardb_custom;", "",
         "typedef struct {",
         "  const char *label;",
         "  int logo, drive, speed, bglogo, plate; /* menu sprites (get_car_model_data) */",
         "  int hp;            /* stock horsepower (GetCarData +0x20) */",
         "  int ncolors;",
         "  cardb_color colors[12]; /* (the arcade has 8 at most; the menu builds up to 12 for its special colour select) */",
         "  int ncustom;       /* its special colours (BodyCustomColorTexture): ten, none for the R35 */",
         "  cardb_custom custom[10];",
         "  int card;          /* its card name in menu.bin (CARD_CAR + 2 * card): the same with or without restored makers */",
         "  int rival;         /* 1: a story rival's own car (cardb_is_rival) */",
         "  int base_maker, base_car; /* the standard car such a one drives as */",
         "} cardb_car;", "",
         "#define CARDB_MAKERS %d  /* the maker select's */" % (len(makers) - 1),
         "#define CARDB_HIDDEN %d  /* the hidden cars' page, after them */" % (len(makers) - 1),
         "#define CARDB_ALL %d" % len(makers),
         "#define CARDB_MAKER0 %d  /* makers left out in front (no car data): the port's maker p is the arcade's p + this */"
         % len(skip),
         "#define CARDB_MAX_CARS %d" % max(12, max(len(mk["cars"]) for mk in makers), len(makers[-1]["cars"]) + len(rivals)),
         "/* the story rivals' own cars, on the hidden cars' page after them */",
         "#define CARDB_RIVAL0 %d" % len(makers[-1]["cars"]),
         "#define CARDB_NRIVALS %d" % len(rivals),
         "#define CARDB_DEVILZ CARDB_RIVAL0",
         "#define CARDB_BLACKBIRD (CARDB_RIVAL0 + %d)" % RIVAL_BLACKBIRD,
         "#define CARDB_BLACKBIRD_RS %d /* 1 the Porsche 3.8 RS, 0 the Z33 of a build without the Gemballa cars */" % gem,
         "static const int CARDB_BLACKBIRD_TYPE[2] = { %d, %d }, CARDB_BLACKBIRD_HP[2] = { %d, %d }; /* by CARDB_BLACKBIRD_RS (a versus player's may be the other) */"
         % (blackbird[0][0], blackbird[1][0], blackbird[0][1], blackbird[1][1]), ""]
    h.append("static const char *const CARDB_PACKS[%d] = {" % len(folder_list))
    h += ['  "%s",' % f for f in folder_list]
    h.append("};")
    h.append("#define CARDB_NPACKS %d" % len(folder_list))
    h.append("")
    h.append("/* yt::STireDimension: front hub x, tyre radius, hub z, the same at the rear (mm), spokes */")
    h.append("static const float CARDB_TYRES[CARDB_NPACKS][7] = {")
    h += ["  { %s }, /* %s */" % (", ".join("%.1ff" % v for v in tyres[f]), f) for f in folder_list]
    h.append("};")
    h.append("")
    h.append("static const int CARDB_NCARS[CARDB_ALL] = { %s };" % ", ".join(
        str(len(mk["cars"]) + (len(rivals) if mk is makers[-1] else 0)) for mk in makers))
    h.append("static const cardb_car CARDB_CARS[CARDB_ALL][CARDB_MAX_CARS] = {")
    for mk in makers:
        h.append("  { /* %s */" % mk["name"])
        for c in mk["cars"]:
            cols = ", ".join("{ %d, %d, %d, %d, %d, %d, %d, %d, %d, %s }" % (
                x["swatch"], x["text"], folder_list.index(x["folder"]), x["paint"], x["type"], x["gears"], x.get("logo", 0),
                x.get("bglogo", 0), x.get("plate", 0), cstring(x["trim"]) if x.get("trim") and x["trim"] != c["label"] else "NULL")
                for x in c["colors"])
            cust = ", ".join("{ %d, %d, %d }" % (x["swatch"], x["text"], x["paint"]) for x in c["custom"])
            h.append('    { "%s", %d, %d, %d, %d, %d, %d, %d, { %s }, %d, { %s }, %d },' % (
                c["label"].replace('"', "'"), c["logo"], c["drive"], c["speed"], c["bglogo"], c["plate"], c["hp"],
                len(c["colors"]), cols, len(c["custom"]), cust, c["card"]))
        for i, r in enumerate(rivals if mk is makers[-1] else []):
            h.append('    { "%s", %d, %d, %d, %d, %d, %d, 1, { { %d, %d, CARDB_NPACKS + RIVALCHAR_%s, 0, %d, %d, 0, 0, 0, %s } }, 0, { { 0 } }, %d, 1, %d, %d },' % (
                r["label"], r["logo"], r["drive"], r["speed"], r["bglogo"], r["plate"], r["hp"], r["swatch"], TEXT_FIRST + RIVAL_TEXT + i, r["chara"],
                r["type"], r["gears"], cstring(r["trim"]) if r.get("trim") else "NULL", makers[r["base"][0]]["cars"][r["base"][1]]["card"], *r["base"]))
        h.append("  },")
    h.append("};")
    h.append("")
    h += ["/* colour `color` of a car (out of range: the car's own): its logos, name plate and name, a trim's where the colour is one (issue 149) */",
          "static inline const cardb_color *cardb_col(const cardb_car *c, int color) { return c && color >= 0 && color < c->ncolors ? &c->colors[color] : 0; }",
          "static inline int cardb_logo(const cardb_car *c, int color) { const cardb_color *k = cardb_col(c, color); return k && k->logo > 0 ? k->logo : c->logo; }",
          "static inline int cardb_bglogo(const cardb_car *c, int color) { const cardb_color *k = cardb_col(c, color); return k && k->bglogo > 0 ? k->bglogo : c->bglogo; }",
          "static inline int cardb_plate(const cardb_car *c, int color) { const cardb_color *k = cardb_col(c, color); return k && k->plate > 0 ? k->plate : c->plate; }",
          "static inline const char *cardb_trim(const cardb_car *c, int color) { const cardb_color *k = cardb_col(c, color); return k && k->trim ? k->trim : c->label; }",
"static inline int cardb_is_rival(int maker, int car) { return maker == CARDB_HIDDEN && car >= CARDB_RIVAL0 && car < CARDB_RIVAL0 + CARDB_NRIVALS; }",
          "/* a car as the online servers have it (the arcade's makers: this build's maker + CARDB_MAKER0, the same in every build) into this build's: 1 done;",
          " * a maker this build leaves out (the Gemballa cars of an Export build without them) is the Z33 standing in, as the versus has it; 0 no such car */",
          "static inline int cardb_from_wire(int wire_maker, int car_in, int *maker, int *car) {",
          "  const int m = wire_maker - CARDB_MAKER0;",
          "  if (m < 0) {",
          "    for (int i = 0; i < CARDB_ALL; ++i)",
          "      for (int j = 0; j < CARDB_NCARS[i]; ++j)",
          "        for (const char *s = CARDB_CARS[i][j].label; *s; ++s)",
          "          if (s[0] == '[' && s[1] == 'Z' && s[2] == '3' && s[3] == '3' && s[4] == ']') {",
          "            *maker = i, *car = j;",
          "            return 1;",
          "          }",
          "    return 0;",
          "  }",
          "  if (m >= CARDB_ALL || car_in < 0 || car_in >= CARDB_NCARS[m]) return 0;",
          "  *maker = m, *car = car_in;",
          "  return 1;",
          "}",
          "/* the standard car of one (the tables by maker and car): itself unless a rival's */",
          "static inline void cardb_base(int *maker, int *car) {",
          "  if (!cardb_is_rival(*maker, *car)) return;",
          "  const cardb_car *c = &CARDB_CARS[*maker][*car];",
          "  *maker = c->base_maker, *car = c->base_car;",
          "}",
          "/* the standard car's model of a rival's (the tables by CARDB_PACKS): a pack of CARDB_PACKS itself, any other as it is */",
          "static inline int cardb_base_pack(int pack) {",
          "  if (pack < CARDB_NPACKS) return pack;",
          "  for (int i = 0; i < CARDB_NRIVALS; ++i) {",
          "    const cardb_car *c = &CARDB_CARS[CARDB_HIDDEN][CARDB_RIVAL0 + i];",
          "    if (c->colors[0].pack == pack) return CARDB_CARS[c->base_maker][c->base_car].colors[0].pack;",
          "  }",
          "  return pack;",
          "}", ""]
    h.append("/* 1: the maker in front is the Japan build's Gemballa, its data from a Japan dump (tools/gemballa.py, issue 79) */")
    h.append("#define CARDB_RESTORED %d" % (1 if restored else 0))
    h.append("")
    h.append("/* the cars of the makers left out (no data): what another build's player in one of them drives (a versus' stand-in, app.c vs_car):")
    h.append(" * the arcade's maker and car, label, stock horsepower and ECarType */")
    h.append("typedef struct { int maker, car; const char *label; int hp, type; } cardb_gone;")
    h.append("#define CARDB_NGONE %d" % len(gone))
    h.append("static const cardb_gone CARDB_GONE[%d] = {" % max(1, len(gone)))
    h += ['  { %d, %d, "%s", %d, %d },' % (g["maker"], g["car"], g["label"].replace('"', "'"), g["hp"], g["type"]) for g in gone] or ['  { -1, -1, "", 0, 0 },']
    h.append("};")
    h.append("")
    labels = {c["label"] for mk in makers for c in mk["cars"]}
    aliases = [(a, b) for x, y in LABEL_ALIASES for a, b in ((x, y), (y, x)) if b in labels]
    h.append("/* another build's name for a car (its card in a garage moved from that build): { that name, this build's } */")
    h.append("#define CARDB_NALIAS %d" % len(aliases))
    h.append("static const char *const CARDB_ALIAS[%d][2] = {" % max(1, len(aliases)))
    h += ['  { "%s", "%s" },' % (a, b) for a, b in aliases] or ['  { "", "" },']
    h.append("};")
    h += ["", "#endif", ""]
    open(f"{here}/../src/cardb.h", "w", encoding="utf8").write("\n".join(h))
    print("%d cars, %d packs, %d colour names" % (sum(len(mk["cars"]) for mk in makers), len(folder_list), len(texts)))


if __name__ == "__main__":
    main()
