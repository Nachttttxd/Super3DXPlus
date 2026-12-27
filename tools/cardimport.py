"""Bring your arcade cards into Super3DX+: the 3DX+ card files YACardEmu keeps (card.bin and the like, 207 bytes each).

Double-click card-import.bat (Windows) or run ./card-import.sh. The tool:
  - reads each card the way the arcade does (its keys are read from your own game's `main`, the one the setup used: nothing of the
    arcade's is in this file), and checks the card's seal, so a damaged or edited file is refused;
  - shows what is on it (the car, its name, the story, tune, dress-up, Maxi Coins, versus stars, 10-in-a-row, time attack);
  - makes a new save with the car(s), or adds them to one of your saves, if its garage has room.
Before it changes a save it copies the files it touches into save/cardimport-backup-<date>/. Close the game first.

From a console:  python tools/cardimport.py --show CARD...          (what is on the cards)
                 python tools/cardimport.py --new CARD...           (a new save)
                 python tools/cardimport.py --add N CARD...         (into save N)
                 [--build FOLDER] [--save-dir DIR] [--main FILE] [--yes]
A CARD may be a folder (YACardEmu's: every card in it)."""
import glob
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CARD_SIZE = 0xCF
V386 = (0xE71F, 0x1D2B)  # the check word of a 3DX+ card: the Export version's, the Japan one's (issue 183; their keys are the same)
OWN_MAX, DUPS, SAVES = 72, 8, 4  # menu.h's MENU_OWN_MAX, MENU_DUPS, MENU_SAVES

# ---- DES (FIPS 46-3), enough for two hundred bytes ----
_IP = [58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4, 62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8,
       57, 49, 41, 33, 25, 17, 9, 1, 59, 51, 43, 35, 27, 19, 11, 3, 61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7]
_FP = [40, 8, 48, 16, 56, 24, 64, 32, 39, 7, 47, 15, 55, 23, 63, 31, 38, 6, 46, 14, 54, 22, 62, 30, 37, 5, 45, 13, 53, 21, 61, 29,
       36, 4, 44, 12, 52, 20, 60, 28, 35, 3, 43, 11, 51, 19, 59, 27, 34, 2, 42, 10, 50, 18, 58, 26, 33, 1, 41, 9, 49, 17, 57, 25]
_E = [32, 1, 2, 3, 4, 5, 4, 5, 6, 7, 8, 9, 8, 9, 10, 11, 12, 13, 12, 13, 14, 15, 16, 17, 16, 17, 18, 19, 20, 21, 20, 21, 22, 23, 24, 25,
      24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1]
_P = [16, 7, 20, 21, 29, 12, 28, 17, 1, 15, 23, 26, 5, 18, 31, 10, 2, 8, 24, 14, 32, 27, 3, 9, 19, 13, 30, 6, 22, 11, 4, 25]
_PC1 = [57, 49, 41, 33, 25, 17, 9, 1, 58, 50, 42, 34, 26, 18, 10, 2, 59, 51, 43, 35, 27, 19, 11, 3, 60, 52, 44, 36,
        63, 55, 47, 39, 31, 23, 15, 7, 62, 54, 46, 38, 30, 22, 14, 6, 61, 53, 45, 37, 29, 21, 13, 5, 28, 20, 12, 4]
_PC2 = [14, 17, 11, 24, 1, 5, 3, 28, 15, 6, 21, 10, 23, 19, 12, 4, 26, 8, 16, 7, 27, 20, 13, 2, 41, 52, 31, 37, 47, 55, 30, 40,
        51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32]
_SH = [1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1]
_SB = [[14, 4, 13, 1, 2, 15, 11, 8, 3, 10, 6, 12, 5, 9, 0, 7, 0, 15, 7, 4, 14, 2, 13, 1, 10, 6, 12, 11, 9, 5, 3, 8, 4, 1, 14, 8, 13, 6, 2, 11, 15, 12, 9, 7, 3, 10, 5, 0, 15, 12, 8, 2, 4, 9, 1, 7, 5, 11, 3, 14, 10, 0, 6, 13],
       [15, 1, 8, 14, 6, 11, 3, 4, 9, 7, 2, 13, 12, 0, 5, 10, 3, 13, 4, 7, 15, 2, 8, 14, 12, 0, 1, 10, 6, 9, 11, 5, 0, 14, 7, 11, 10, 4, 13, 1, 5, 8, 12, 6, 9, 3, 2, 15, 13, 8, 10, 1, 3, 15, 4, 2, 11, 6, 7, 12, 0, 5, 14, 9],
       [10, 0, 9, 14, 6, 3, 15, 5, 1, 13, 12, 7, 11, 4, 2, 8, 13, 7, 0, 9, 3, 4, 6, 10, 2, 8, 5, 14, 12, 11, 15, 1, 13, 6, 4, 9, 8, 15, 3, 0, 11, 1, 2, 12, 5, 10, 14, 7, 1, 10, 13, 0, 6, 9, 8, 7, 4, 15, 14, 3, 11, 5, 2, 12],
       [7, 13, 14, 3, 0, 6, 9, 10, 1, 2, 8, 5, 11, 12, 4, 15, 13, 8, 11, 5, 6, 15, 0, 3, 4, 7, 2, 12, 1, 10, 14, 9, 10, 6, 9, 0, 12, 11, 7, 13, 15, 1, 3, 14, 5, 2, 8, 4, 3, 15, 0, 6, 10, 1, 13, 8, 9, 4, 5, 11, 12, 7, 2, 14],
       [2, 12, 4, 1, 7, 10, 11, 6, 8, 5, 3, 15, 13, 0, 14, 9, 14, 11, 2, 12, 4, 7, 13, 1, 5, 0, 15, 10, 3, 9, 8, 6, 4, 2, 1, 11, 10, 13, 7, 8, 15, 9, 12, 5, 6, 3, 0, 14, 11, 8, 12, 7, 1, 14, 2, 13, 6, 15, 0, 9, 10, 4, 5, 3],
       [12, 1, 10, 15, 9, 2, 6, 8, 0, 13, 3, 4, 14, 7, 5, 11, 10, 15, 4, 2, 7, 12, 9, 5, 6, 1, 13, 14, 0, 11, 3, 8, 9, 14, 15, 5, 2, 8, 12, 3, 7, 0, 4, 10, 1, 13, 11, 6, 4, 3, 2, 12, 9, 5, 15, 10, 11, 14, 1, 7, 6, 0, 8, 13],
       [4, 11, 2, 14, 15, 0, 8, 13, 3, 12, 9, 7, 5, 10, 6, 1, 13, 0, 11, 7, 4, 9, 1, 10, 14, 3, 5, 12, 2, 15, 8, 6, 1, 4, 11, 13, 12, 3, 7, 14, 10, 15, 6, 8, 0, 5, 9, 2, 6, 11, 13, 8, 1, 4, 10, 7, 9, 5, 0, 15, 14, 2, 3, 12],
       [13, 2, 8, 4, 6, 15, 11, 1, 10, 9, 3, 14, 5, 0, 12, 7, 1, 15, 13, 8, 10, 3, 7, 4, 12, 5, 6, 11, 0, 14, 9, 2, 7, 11, 4, 1, 9, 12, 14, 2, 0, 6, 10, 13, 15, 3, 5, 8, 2, 1, 14, 7, 4, 10, 8, 13, 15, 12, 9, 0, 3, 5, 6, 11]]


def _perm(v, table, n):
    out = 0
    for t in table:
        out = (out << 1) | ((v >> (n - t)) & 1)
    return out


def _subkeys(key7):
    # a 56-bit key (7 bytes, as the card's tables keep them) with DES's parity bits put in
    v, k8 = int.from_bytes(key7, "big"), 0
    for i in range(8):
        k8 = (k8 << 8) | (((v >> (49 - 7 * i)) & 0x7F) << 1)
    k = _perm(k8, _PC1, 64)
    c, d, ks = k >> 28, k & 0xFFFFFFF, []
    for s in _SH:
        c = ((c << s) | (c >> (28 - s))) & 0xFFFFFFF
        d = ((d << s) | (d >> (28 - s))) & 0xFFFFFFF
        ks.append(_perm((c << 28) | d, _PC2, 56))
    return ks


def _block(b, ks):
    v = _perm(int.from_bytes(b, "big"), _IP, 64)
    left, right = v >> 32, v & 0xFFFFFFFF
    for k in ks:
        x, f = _perm(right, _E, 32) ^ k, 0
        for i in range(8):
            six = (x >> (42 - 6 * i)) & 63
            f = (f << 4) | _SB[i][(((six & 32) >> 4) | (six & 1)) * 16 + ((six >> 1) & 15)]
        left, right = right, left ^ _perm(f, _P, 32)
    return _perm((right << 32) | left, _FP, 64).to_bytes(8, "big")


def des_cbc_decrypt(key7, iv, data):
    ks, out, prev = _subkeys(key7)[::-1], bytearray(), iv
    for i in range(0, len(data), 8):
        c = data[i:i + 8]
        out += bytes(a ^ b for a, b in zip(_block(c, ks), prev))
        prev = c
    return bytes(out)


# ---- the game's `main`: the card's keys, the name characters ----
class Main:
    def __init__(self, path):
        self.path, self.d = path, open(path, "rb").read()
        if self.d[:4] != b"\x7fELF":
            raise ValueError("not the game's main")
        phoff, = struct.unpack_from("<I", self.d, 28)
        phentsize, phnum = struct.unpack_from("<HH", self.d, 42)
        self.segs = []
        for i in range(phnum):
            t, off, va, _, fsz, _, flags, _ = struct.unpack_from("<8I", self.d, phoff + i * phentsize)
            if t == 1:
                self.segs.append((va, off, fsz, flags))

    def off(self, va):
        for v, o, n, _ in self.segs:
            if v <= va < v + n:
                return o + va - v
        return None

    def read(self, va, n):
        o = self.off(va)
        return None if o is None or o + n > len(self.d) else self.d[o:o + n]

    def symbol(self, name):
        d = self.d
        shoff, = struct.unpack_from("<I", d, 32)
        shentsize, shnum = struct.unpack_from("<HH", d, 46)
        secs = [struct.unpack_from("<10I", d, shoff + i * shentsize) for i in range(shnum)]
        want = name.encode()
        for s in secs:
            if s[1] not in (2, 11):  # SHT_SYMTAB, SHT_DYNSYM
                continue
            strtab = secs[s[6]]
            for k in range(s[5] // 16):
                st_name, value, size = struct.unpack_from("<III", d, s[4] + 16 * k)
                o = strtab[4] + st_name
                if d[o:o + len(want) + 1] == want + b"\0":
                    return value, size
        return None, None


ASSIGN = "_ZN14clV386CardData6assignEPKcPcb"


def find_keys(main, raw, names):
    """the card's three key tables, found where clV386CardData::assign takes them and proved on the card itself: its seal, a name of the
    name entry's characters and a car this build has"""
    a, size = main.symbol(ASSIGN)
    if not a:
        raise ValueError("this main has no card reader I know (is it 3DX+'s?)")
    code = main.read(a, size)
    segs = [(v, n) for v, _, n, _ in main.segs]  # (this build keeps its tables in the code's segment)
    cands = []
    for i in range(len(code) - 3):
        v, = struct.unpack_from("<I", code, i)
        if any(s <= v < s + n for s, n in segs) and v not in cands:
            cands.append(v)
    ok_chars = set(names or []) | {"\0"}
    for k1 in cands:
        key1 = main.read(k1, 7)
        if not key1:
            continue
        head = raw[:10] + des_cbc_decrypt(key1, raw[2:10], raw[10:66])
        if any(chr(_bits(head, 80 + 16 * i, 16)) not in ok_chars for i in range(5)):
            continue
        n, m = _bits(head, 212, 20) & 15, _bits(head, 232, 20) & 15
        for t3 in cands:
            mk = main.read(t3 + 8 * n, 8)
            if not mk or hashlib.sha1(raw[:0xC5] + mk).digest()[:8] != raw[0xC5:0xCD]:
                continue
            for t2 in [t3 + 0x80] + cands:
                k2 = main.read(t2 + 7 * m, 7)
                if k2 and _bits(des_cbc_decrypt(k2, raw[0x45:0x4D], raw[0x4D:0x55]), 0, 8) in CARS:
                    return {"key1": k1, "des2": t2, "mac": t3}
    return None


def name_table(main):
    """the card's 256 name characters (GetCardNameChar2Wchar's table): found as the run of katakana it starts with"""
    head = struct.pack("<4I", 0x30A2, 0x30A4, 0x30A6, 0x30A8)
    o = main.d.find(head)
    while o >= 0:
        t = struct.unpack_from("<256I", main.d, o)
        if t[48] == 0x3000 and 0xFF21 in t:
            return [chr(c) for c in t]
        o = main.d.find(head, o + 4)
    return None


# ---- the card ----
def _bits(b, at, n):
    v = 0
    for i in range(n):
        p = at + i
        v |= ((b[p >> 3] >> (p & 7)) & 1) << i
    return v


TA_IDS = [0, 1, 2, 3, 4, 6, 8, 9, 10, 12, 13, 14]           # the arcade's course ids the card keeps a time for, in its order
COURSE_IDS = [0, 1, 2, 3, 4, 6, 8, 9, 14, 10, 12, 13, 5, 7, 11, 15]  # the port's course k's id (src/car.c COURSES)
COURSE_NAMES = ["C1 Inner", "C1 Outer", "New Belt Line CCW", "New Belt Line CW", "Wangan", "Yokohane", "Nagoya", "Osaka", "Fukuoka",
                "Hakone", "Tokyo", "Kanagawa", "Wangan East", "Yokohane Down", "Hakone Inbound", "Hakone Outbound"]
CLASSES = ["N"] + ["%s%d" % (g, 9 - i) for g in ("C", "B", "A", "S", "SS") for i in range(9)] + ["SSS"]
HP = [0, 360, 400, 420, 450, 470, 500, 530, 550, 580, 600, 620, 640, 660, 680, 700, 720, 740, 760, 780, 800, 810, 815, 820, 825]


class Card:
    def __init__(self, path, raw, plain):
        g = lambda at, n: _bits(plain, at, n)
        self.path, self.raw = path, raw
        self.version = g(0, 16)
        self.name = "".join(chr(g(80 + 16 * i, 16)) for i in range(5)).split("\0")[0].rstrip("\u3000")
        self.model = g(616, 8)
        self.custom_color = min(g(624, 5), 10)
        self.vinyl = g(629, 8)
        self.bonnet = min(g(637, 3), 3)
        self.wing = min(g(640, 3), 4)
        self.aero = min(g(643, 3), 3)
        self.mirror = min(g(646, 2), 1)
        self.wheel = g(648, 8)
        self.neon = min(g(656, 4), 12)
        self.power, self.handling = min(g(660, 5), 24), min(g(665, 5), 24)
        self.dress = g(670, 16)
        self.overhaul, self.renewals = g(691, 6), g(699, 16)
        self.title, self.cls = g(733, 16), min(g(749, 6), 46)
        odo = g(755, 24)
        self.km = odo - 1 if odo else 0
        self.gauge = min(g(779, 5), 19)
        self.vs_count, self.stars = g(794, 20), g(814, 20)
        self.undefeated, self.lost = g(840, 1), g(841, 1)
        self.st_bits = g(842, 20)
        self.ghost_wins, self.coins_ever = g(913, 20), g(933, 20)
        self.ten = [[g(953 + 2 * (10 * c + lv), 2) for lv in range(10)] for c in range(10)]
        self.ta = {}  # course id: (ms, power then)
        for j, cid in enumerate(TA_IDS):
            ms = g(1158 + 25 * j, 20)
            if 0 < ms < 0xFFFFF:
                self.ta[cid] = (ms, g(1153 + 25 * j, 5))
        self.meter = min(g(1453, 2), 2)
        self.st_div = g(1455, 13)
        self.streak = g(1468, 17)
        self.bonus2, self.bonus1 = g(1485, 1), g(1486, 1)
        self.coins = g(1487, 20)
        self.streak_max, self.st_clears = g(1507, 17), g(1524, 17)

    @property
    def plays(self):
        return min(30000, 60 * self.renewals + max(0, 60 - self.overhaul))

    @property
    def bonus_flags(self):  # menu.h st_bonus_car: 1 the clear bonus, 2 undefeated, 4 the second, 8 a story race lost this loop
        return self.bonus1 | self.undefeated << 1 | self.bonus2 << 2 | self.lost << 3


def read_card(path, main, keys_cache, names=None):
    raw = open(path, "rb").read()
    if len(raw) != CARD_SIZE:
        raise ValueError("not a card file (%d bytes, a card is %d)" % (len(raw), CARD_SIZE))
    if struct.unpack_from("<H", raw, 0)[0] not in V386:
        raise ValueError("not a 3DX+ card (a card of an older game: play it once on 3DX+ first)")
    keys = keys_cache.get("keys") or find_keys(main, raw, names)
    if not keys:
        raise ValueError("it cannot be read: not a 3DX+ card, a damaged one, or a car this build has not")
    head = raw[:10] + des_cbc_decrypt(main.read(keys["key1"], 7), raw[2:10], raw[10:66])
    n, m = _bits(head, 212, 20) & 15, _bits(head, 232, 20) & 15
    if hashlib.sha1(raw[:0xC5] + main.read(keys["mac"] + 8 * n, 8)).digest()[:8] != raw[0xC5:0xCD]:
        raise ValueError("its seal does not match: a damaged or edited card")
    k2 = main.read(keys["des2"] + 7 * m, 7)
    plain = head + raw[66:0x4D] + des_cbc_decrypt(k2, raw[0x45:0x4D], raw[0x4D:0xC5]) + raw[0xC5:]
    c = Card(path, raw, plain)
    if c.model not in CARS:
        raise ValueError("its car (model %d) is not one this build has" % c.model)
    keys_cache["keys"] = keys
    return c


# ---- the build's cars (tools/cars.json, made by the setup) ----
CARS = {}  # model: (label, colour index, colour name, pack, stock hp)


# The two versions' names for the same car (tools/cardb.py LABEL_ALIASES): Japan's first, Export's second. A garage line written with the
# build's own name keeps the card's ghost link (ghost_card_id hashes the label), so the name follows the save's build.
LABEL_ALIASES = [("Mazda ROADSTER [NCEC]", "Mazda MX－5 [NCEC]"), ("Mazda Mazdaspeed Atenza [GG3P]", "Mazda Mazdaspeed6 [GG3P]"),
                 ("TOYOTA ARISTO V300 [JZS161]（個タク仕様）", "TOYOTA ARISTO V300 [JZS161]（Taxi）"),
                 ("TOYOTA CELSIOR [UCF10]（個タク仕様）", "TOYOTA CELSIOR [UCF10]（Taxi）")]
# the Gemballa cars (models 0 to 14, five colours each): the Japan version's, and the Export one's built with them (issue 79). The setup's
# cars.json has them only when its last build did; their packs are the same in every build.
GEMBALLA = [("GEMBALLA Avalanche", "gem_997_AVA", ("Silver", "Red", "Yellow", "White", "Black")),
            ("GEMBALLA 3.8RS", "gem_964_38RS", ("Red", "Yellow", "Silver", "White", "Black")),
            ("GEMBALLA RSR", "gem_964_RSR", ("Yellow", "Red", "Silver", "White", "Black"))]


def is_gemballa(model):
    return 0 <= model < 15


def load_cars():
    p = os.path.join(HERE, "cars.json")
    if not os.path.isfile(p):
        raise SystemExit("tools/cars.json is missing: run the setup (setup.bat / setup.sh) first.")
    d = json.load(open(p, encoding="utf-8"))
    packs = list(d["packs"])
    for mk in d["makers"]:
        for car in mk.get("cars", []) if isinstance(mk.get("cars"), list) else []:
            for k, col in enumerate(car["colors"]):
                pk = packs.index(col["folder"]) if col.get("folder") in packs else -1
                CARS.setdefault(col["model"], (car["label"], k, col["name"], pk, car.get("hp", 0)))
    for i, (label, folder, colors) in enumerate(GEMBALLA):
        for k, name in enumerate(colors):
            CARS.setdefault(5 * i + k, (label, k, name, packs.index(folder) if folder in packs else -1, 300))


def same_car(a, b):
    """the same car's name, in either version's words"""
    return a == b or (a, b) in LABEL_ALIASES or (b, a) in LABEL_ALIASES


def label_for(model, target):
    """the car's name as the target build has it (target: build-info's dict, or None: as cars.json has it)"""
    label = CARS[model][0]
    region = (target or {}).get("region")
    for jp, ex in LABEL_ALIASES:
        if label in (jp, ex):
            return jp if region == "Japan" else ex if region == "Export" else label
    return label


def can_take(model, target):
    """None if the target build has this car, else why not"""
    if is_gemballa(model) and target and target.get("region") == "Export" and not target.get("gemballa"):
        return ("%s: this build has no Gemballa cars. Run the setup with your Japan game folder beside the Export one to add them "
                "(it offers to), or import into a Japan build." % CARS[model][0])
    return None


# ---- the saves ----
def builds():
    out = []
    for f in sorted(glob.glob(os.path.join(ROOT, "Super3DXPlus-*", "build-info.json"))):
        try:
            out.append((os.path.dirname(f), json.load(open(f, encoding="utf-8"))))
        except (OSError, ValueError):
            pass
    return out


def game_running():
    try:
        if os.name == "nt":
            r = subprocess.run(["tasklist", "/FI", "IMAGENAME eq super3dx.exe", "/NH"], capture_output=True, text=True, timeout=10)
            return "super3dx.exe" in r.stdout.lower()
        r = subprocess.run(["pgrep", "-x", "super3dx"], capture_output=True, timeout=10)
        return r.returncode == 0
    except (OSError, subprocess.SubprocessError):
        return False


def garage_cars(path):
    """the labels of a garage's cards (its "own" lines)"""
    out = []
    if os.path.isfile(path):
        for line in open(path, encoding="utf-8", errors="replace"):
            p = line.split(" ", 4)
            if len(p) == 5 and p[0] == "own":
                out.append(p[4].strip())
    return out


def save_info(save_dir):
    info = []
    for n in range(1, SAVES + 1):
        g = os.path.join(save_dir, "garage%d" % n)
        info.append((n, os.path.isfile(g), garage_cars(g)))
    return info


def _split_dup(label):
    base, _, n = label.rpartition(" #")
    return (base, int(n)) if base and n.isdigit() else (label, 0)


def plan(cards, labels, target=None):
    """each card's label in the garage (a second card of a model is "<label> #1" and so on); the problem, if the garage is full
    (a card already there under the other version's name for the car counts as the same car)"""
    taken, out = [_split_dup(l) for l in labels], []
    for c in cards:
        why = can_take(c.model, target)
        if why:
            return None, why
        base = label_for(c.model, target)
        if len(taken) >= OWN_MAX:
            return None, "The garage is full (%d cars). Make room in the game first, or make a new save." % OWN_MAX
        for d in range(DUPS):
            lab = base if d == 0 else "%s #%d" % (base, d)
            if not any(n == d and same_car(b, base) for b, n in taken):
                break
        else:
            return None, "The garage already has %d %s cards, the most it holds of one car." % (DUPS, base)
        taken.append((base, d))
        out.append(lab)
    return out, None


def name_codes(name, table):
    codes = []
    for ch in name[:5]:
        if table and ch in table:
            codes.append(table.index(ch))
        else:
            break
    return codes + [-1] * (5 - len(codes))


def car_lines(c, label, born, codes):
    color = CARS[c.model][1]
    L = ["own %d %d %d %s" % (color, born, c.km * 1000, label),
         "cname %s %s" % (" ".join(map(str, codes)), label),
         "cused %d %s" % (born, label),
         "cstory %d %d %s" % (c.st_div, c.st_bits, label),
         "cclass %d %s" % (c.cls, label),
         "cstar %d %d %s" % (min(c.stars, 999999), min(c.vs_count, 999999), label),
         "cbonus %d %s" % (c.bonus_flags, label),
         "ccheck %d 0 %s" % (c.meter, label),
         "cdress 1 %s" % label,
         "ctitle %d %d 0 %s" % (c.title, c.streak, label)]
    for course in range(10):
        if any(c.ten[course]):
            L.append("cten %d %s 0 %s" % (course, " ".join(str(v) for v in c.ten[course]), label))
    L += ["tune 0 24 %s" % label,
          "sttune %d %d %d %s" % (c.power, c.handling, c.gauge, label)]
    if c.dress or c.aero:
        L.append("dress %d %d %s" % (min(c.dress, 63), c.aero, label))
    if c.plays or c.custom_color:
        L.append("cplays %d %d %s" % (c.plays, c.custom_color, label))
    if c.mirror or c.wing or c.bonnet:
        L.append("wear %d %d %d %s" % (c.mirror, c.wing, c.bonnet, label))
    if c.wheel:
        L.append("wheel %d %s" % (c.wheel, label))
    if c.neon:
        L.append("neon %d %s" % (c.neon, label))
    if c.vinyl and c.vinyl < 100:
        L.append("vinyl %d %s" % (c.vinyl, label))
    return L


def ghost_id(born, label):
    """src/ghost.c ghost_card_id"""
    h, k = 2166136261, 0x9E3779B9
    for b in list(struct.pack("<q", born)) + list(label.encode()):
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
        k = (((k ^ b) * 0x01000193) + 0x5BD1E995) & 0xFFFFFFFF
    return h | 0x80000000, k


# the records files (src/app.c rec_pack / rec_unpack)
REC_KEY, MAGIC_CARD, M64 = 0x5C3A91D7E2B84F16, b"SPB\x01", (1 << 64) - 1


def _rec_stream(salt, b):
    s = REC_KEY ^ (((salt << 29) | salt) & M64) or 1
    out, w = bytearray(b), 0
    for i in range(len(out)):
        if i & 7 == 0:
            s ^= s >> 12
            s = (s ^ (s << 25)) & M64
            s ^= s >> 27
            w = (s * 0x2545F4914F6CDD1D) & M64
        out[i] ^= (w >> ((i & 7) * 8)) & 0xFF
    return bytes(out)


def _rec_hash(b):
    h = 0xCBF29CE484222325 ^ REC_KEY
    for x in b:
        h = ((h ^ x) * 0x100000001B3) & M64
    return h


def rec_unpack(b):
    if len(b) < 20 or b[:4] != MAGIC_CARD:
        return None
    salt, = struct.unpack_from("<I", b, 4)
    body = _rec_stream(salt, b[8:])
    n, chk = struct.unpack_from("<IQ", body, 0)
    try:
        text = zlib.decompress(body[12:])
    except zlib.error:
        return None
    return text.decode() if len(text) == n and _rec_hash(text) == chk else None


def rec_pack(text):
    t = text.encode()
    salt = (int(time.time()) * 2654435761 + os.getpid() * 40503) & 0xFFFFFFFF
    body = struct.pack("<IQ", len(t), _rec_hash(t)) + zlib.compress(t, 9)
    return MAGIC_CARD + struct.pack("<I", salt) + _rec_stream(salt, body)


def merge_records(path, cards):
    """the save's bests: each course's the faster of the save's and the cards', and each car type's"""
    best, car_best, extra = [0] * 16, [], []
    if os.path.isfile(path):
        text = rec_unpack(open(path, "rb").read())
        if text is None:
            return "the save's time attack bests could not be read, so they were left as they were"
        tok = text.split()
        for i in range(12):
            best[i] = int(tok[i])
        i = 12
        while i < len(tok):
            if tok[i] == "car" and i + 3 < len(tok):
                car_best.append([int(tok[i + 1]), int(tok[i + 2]), int(tok[i + 3])])
                i += 4
            elif tok[i] == "best" and i + 2 < len(tok):
                best[int(tok[i + 1])] = int(tok[i + 2])
                i += 3
            else:
                extra.append(tok[i])
                i += 1
    for c in cards:
        pack = CARS[c.model][3]
        for cid, (ms, _) in c.ta.items():
            k = COURSE_IDS.index(cid)
            if not best[k] or ms < best[k]:
                best[k] = ms
            row = next((r for r in car_best if r[0] == k and r[1] == pack), None)
            if row is None and pack >= 0:
                car_best.append([k, pack, ms])
            elif row and ms < row[2]:
                row[2] = ms
    text = " ".join(str(v) for v in best[:12]) + "\n" + "".join("car %d %d %d\n" % tuple(r) for r in car_best)
    text += "".join("best %d %d\n" % (k, best[k]) for k in range(12, 16) if best[k] > 0)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    open(tmp, "wb").write(rec_pack(text))
    if rec_unpack(open(tmp, "rb").read()) != text:
        os.remove(tmp)
        return "the time attack bests could not be written"
    os.replace(tmp, path)
    return None


def add_ghost_cards(save_dir, slot, entries):
    """Maxi Coins and the ghost battles won: the ghost store's card lines (src/ghost.c cards_save)"""
    d = os.path.join(save_dir, "ghosts")
    p = os.path.join(d, "cards")
    lines = open(p, encoding="utf-8").read().splitlines() if os.path.isfile(p) else ["ghosts 1", "end"]
    have = {tuple(l.split()[1:3]) for l in lines if l.startswith("card ")}
    new = []
    for (a, b), coins, wins in entries:
        if ("%08x" % a, "%08x" % b) in have or not (coins or wins):
            continue
        new.append("card %08x %08x %d %d 0 %d %d %d 0 0" % (a, b, slot, min(coins, 999999), wins, wins, 1 if wins or coins else 0))
    if not new:
        return
    at = lines.index("end") if "end" in lines else len(lines)
    lines[at:at] = new
    os.makedirs(d, exist_ok=True)
    tmp = p + ".tmp"
    open(tmp, "w", encoding="utf-8", newline="\n").write("\n".join(lines) + "\n")
    os.replace(tmp, p)


def backup(save_dir, files):
    dest = os.path.join(save_dir, "cardimport-backup-" + time.strftime("%Y%m%d-%H%M%S"))
    os.makedirs(dest, exist_ok=True)
    for f in files:
        if os.path.isfile(f):
            rel = os.path.relpath(f, save_dir)
            os.makedirs(os.path.dirname(os.path.join(dest, rel)), exist_ok=True)
            shutil.copy2(f, os.path.join(dest, rel))
    return dest


def import_cards(save_dir, cards, slot, new_save, names, target=None):
    """write the cards into save `slot` (a new one when new_save); returns (lines of what was done, problem or None)"""
    garage = os.path.join(save_dir, "garage%d" % slot)
    records = os.path.join(save_dir, "records", "card%d.dat" % slot)
    ghosts = os.path.join(save_dir, "ghosts", "cards")
    if new_save and os.path.exists(garage):
        return [], "Save %d is not empty." % slot
    labels, problem = plan(cards, [] if new_save else garage_cars(garage), target)
    if problem:
        return [], problem
    bk = backup(save_dir, [garage, records, ghosts])
    done = ["Backed up to %s" % bk]
    lines, ghost_entries, born0 = [], [], int(time.time())
    if new_save:
        codes = name_codes(cards[0].name, names)
        lines += ["gearbox 0", "name %s" % " ".join(map(str, codes))]
    for i, (c, lab) in enumerate(zip(cards, labels)):
        born = born0 + i
        lines += car_lines(c, lab, born, name_codes(c.name, names))
        ghost_entries.append((ghost_id(born, lab), c.coins, c.ghost_wins))
        done.append("%s  ->  save %d as %s" % (c.name or "(no name)", slot, lab))
    old = open(garage, encoding="utf-8", errors="replace").read() if os.path.isfile(garage) else ""
    text = old + ("" if not old or old.endswith("\n") else "\n") + "\n".join(lines) + "\n"
    tmp = garage + ".tmp"
    open(tmp, "w", encoding="utf-8", newline="\n").write(text)
    if len(garage_cars(tmp)) != len(garage_cars(garage)) + len(cards):
        os.remove(tmp)
        return done, "The save could not be written as it should: nothing was changed."
    os.replace(tmp, garage)
    why = merge_records(records, cards)
    if why:
        done.append("Note: " + why + ".")
    add_ghost_cards(save_dir, slot, ghost_entries)
    return done, None


# ---- what a card says ----
def describe(c):
    label, _, color, _, hp0 = CARS[c.model]
    loops, div = divmod(c.st_div, 5)
    hp = HP[c.power] if c.power else hp0
    golds = sum(1 for row in c.ten for v in row if v == 3)
    L = ["Name:        %s" % (c.name or "(none)"),
         "Car:         %s, %s" % (label, color),
         "Class:       %s" % CLASSES[c.cls],
         "Story:       %d wins (chapter %d%s), %d in a row" % (c.st_clears, div + 1, ", loop %d" % (loops + 1) if loops else "", c.streak),
         "Tune:        power %d, handling %d (%d HP)" % (c.power, c.handling, hp),
         "Dress-up:    level %d%s" % (c.dress, ", aero set %s" % "ABC"[c.aero - 1] if c.aero else ""),
         "Maxi Coins:  %d (ghost battles won: %d)" % (c.coins, c.ghost_wins),
         "Versus:      %d stars, %d races" % (c.stars, c.vs_count),
         "10 in a row: %d gold" % golds,
         "Distance:    %d km, %d plays" % (c.km, c.plays)]
    for cid, (ms, _) in sorted(c.ta.items()):
        L.append("Time attack: %s %d'%02d\"%03d" % (COURSE_NAMES[COURSE_IDS.index(cid)], ms // 60000, ms // 1000 % 60, ms % 1000))
    return L


def find_main(build=None):
    for d, info in ([build] if build else builds()):
        g = info.get("game_dir")
        if g and os.path.isfile(os.path.join(g, "main")):
            return os.path.join(g, "main")
    return None


def card_files(paths):
    out = []
    for p in paths:
        if os.path.isdir(p):
            out += sorted(f for f in glob.glob(os.path.join(p, "*.bin")) if os.path.getsize(f) == CARD_SIZE)
        else:
            out.append(p)
    return out


# ---- the console ----
def cli(argv):
    import argparse
    ap = argparse.ArgumentParser(description="Bring YACardEmu cards into a Super3DX+ save.")
    ap.add_argument("cards", nargs="+")
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--show", action="store_true")
    g.add_argument("--new", action="store_true")
    g.add_argument("--add", type=int, metavar="N")
    ap.add_argument("--build")
    ap.add_argument("--save-dir")
    ap.add_argument("--main")
    ap.add_argument("--yes", action="store_true")
    a = ap.parse_args(argv)
    load_cars()
    bl = builds()
    build = next(((d, i) for d, i in bl if a.build and os.path.samefile(d, a.build)), bl[-1] if bl else None)
    if a.build and (not build or not os.path.samefile(build[0], a.build)):  # (a build somewhere else)
        try:
            build = (a.build, json.load(open(os.path.join(a.build, "build-info.json"), encoding="utf-8")))
        except (OSError, ValueError):
            raise SystemExit("%s has no build-info.json: is it a Super3DX+ game folder?" % a.build)
    main_path = a.main or find_main(build)
    if not main_path:
        raise SystemExit("I cannot find your game's main: give it with --main.")
    main = Main(main_path)
    names = name_table(main)
    cache, cards = {}, []
    for f in card_files(a.cards):
        try:
            cards.append(read_card(f, main, cache, names))
            print("\n%s\n  %s" % (f, "\n  ".join(describe(cards[-1]))))
        except (OSError, ValueError) as e:
            print("\n%s\n  not used: %s" % (f, e))
    if a.show or not cards:
        return 0
    save_dir = a.save_dir or (build and os.path.join(build[0], "save"))
    if not save_dir:
        raise SystemExit("I cannot find a build's save folder: give it with --save-dir.")
    if game_running():
        raise SystemExit("The game is running: close it first (it would write its own save over this one).")
    info = save_info(save_dir)
    slot = a.add or next((n for n, used, _ in info if not used), None)
    if not slot:
        raise SystemExit("All %d saves are in use: add the cars to one of them (--add N)." % SAVES)
    if not a.yes and input("\n%s save %d in %s? [y/N] " % ("Add to" if a.add else "Make a new", slot, save_dir)).strip().lower()[:1] != "y":
        return 1
    done, problem = import_cards(save_dir, cards, slot, not a.add, names, build and build[1])
    print("\n".join(done))
    if problem:
        raise SystemExit(problem)
    print("Done. Start the game and pick save %d on the SAVE DATA screen." % slot)
    return 0


# ---- the window ----
def gui():
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk
    load_cars()
    root = tk.Tk()
    root.title("Super3DX+ card import")
    root.geometry("760x620")
    st = {"cards": [], "all": [], "bad": [], "main": None, "names": None, "cache": {}}
    bl = builds()

    top = ttk.Frame(root, padding=10)
    top.pack(fill="both", expand=True)
    ttk.Label(top, text="Bring your YACardEmu cards into Super3DX+", font=("", 13, "bold")).pack(anchor="w")
    ttk.Label(top, text="1. Choose your YACardEmu folder (or card files). 2. Check what was read. 3. Make a new save or add to one.",
              wraplength=720).pack(anchor="w", pady=(2, 8))
    row = ttk.Frame(top)
    row.pack(fill="x")
    ttk.Label(row, text="Build:").pack(side="left")
    bvar = tk.StringVar(value=os.path.basename(bl[-1][0]) if bl else "(none: run the setup first)")
    bbox = ttk.Combobox(row, textvariable=bvar, values=[os.path.basename(d) for d, _ in bl], state="readonly", width=34)
    bbox.pack(side="left", padx=6)
    ttk.Button(row, text="Choose YACardEmu folder...", command=lambda: load(filedialog.askdirectory(title="Your YACardEmu folder"))).pack(side="left", padx=4)
    ttk.Button(row, text="Card files...", command=lambda: load(filedialog.askopenfilenames(title="Card files", filetypes=[("cards", "*.bin"), ("all", "*")])))\
        .pack(side="left")
    ttk.Button(row, text="Other save folder...", command=lambda: other_save(filedialog.askdirectory(title="A save folder (the one with garage1...)")))\
        .pack(side="left", padx=4)

    ttk.Label(top, text="Cards found (click to pick the ones to bring in; Ctrl+click for more than one):").pack(anchor="w", pady=(8, 0))
    lst = tk.Listbox(top, selectmode="extended", height=5, exportselection=False)
    lst.pack(fill="x")
    txt = tk.Text(top, height=16, wrap="word")
    txt.pack(fill="both", expand=True, pady=8)
    txt.insert("end", "No cards yet.")
    txt.configure(state="disabled")
    low = ttk.Frame(top)
    low.pack(fill="x")
    ttk.Label(low, text="Save:").pack(side="left")
    svar = tk.StringVar()
    sbox = ttk.Combobox(low, textvariable=svar, state="readonly", width=48)
    sbox.pack(side="left", padx=6)
    go = ttk.Button(low, text="Import", state="disabled")
    go.pack(side="right")

    def show(lines):
        txt.configure(state="normal")
        txt.delete("1.0", "end")
        txt.insert("end", "\n".join(lines))
        txt.configure(state="disabled")

    def build_now():
        return next(((d, i) for d, i in bl if os.path.basename(d) == bvar.get()), None)

    def save_dir():
        if st.get("save_dir"):
            return st["save_dir"]
        b = build_now()
        return b and os.path.join(b[0], "save")

    def target():
        """the build whose car names the save gets (with another save folder: the build chosen before it)"""
        b = build_now()
        return b[1] if b else st.get("target")

    def other_save(d):
        if d:
            st["target"] = target()
            st["save_dir"] = d
            bvar.set("(save folder: %s)" % d)
            svar.set("")
            refresh_saves()

    def refresh_saves(*_):
        sd = save_dir()
        if not sd:
            sbox["values"] = []
            return
        vals = []
        for n, used, cars in save_info(sd):
            if used:
                vals.append("Add to save %d (%d cars%s)" % (n, len(cars), ", full" if len(cars) >= OWN_MAX else ""))
            else:
                vals.append("New save %d" % n)
        sbox["values"] = vals
        if vals and not svar.get():
            svar.set(next((v for v in vals if v.startswith("New")), vals[0]))

    def load(paths):
        if not paths:
            return
        paths = [paths] if isinstance(paths, str) else list(paths)
        b = build_now()
        if not st["main"]:
            mp = find_main(b)
            if not mp:
                mp = filedialog.askopenfilename(title="Your game's main (in the arcade game folder the setup used)")
            if not mp:
                return
            try:
                st["main"] = Main(mp)
                st["names"] = name_table(st["main"])
            except (OSError, ValueError) as e:
                messagebox.showerror("Card import", "That main cannot be read: %s" % e)
                return
        st["all"], st["bad"] = [], []
        for f in card_files(paths):
            try:
                st["all"].append(read_card(f, st["main"], st["cache"], st["names"]))
            except (OSError, ValueError) as e:
                st["bad"] += ["== %s ==" % os.path.basename(f), "Not used: %s" % e, ""]
        lst.delete(0, "end")
        for c in st["all"]:
            lst.insert("end", "%s  -  %s  (%s)" % (c.name or "(no name)", CARS[c.model][0], os.path.basename(c.path)))
        # YACardEmu's own choice (config.ini's autoselectedcard) to start with, else every card
        auto = None
        for d in {os.path.dirname(c.path) for c in st["all"]}:
            ini = os.path.join(d, "config.ini")
            if os.path.isfile(ini):
                for line in open(ini, encoding="utf-8", errors="replace"):
                    k, _, v = line.partition("=")
                    if k.strip().lower() == "autoselectedcard" and v.strip():
                        auto = os.path.normcase(os.path.join(d, v.strip()))
        pick = [i for i, c in enumerate(st["all"]) if os.path.normcase(c.path) == auto] or list(range(len(st["all"])))
        for i in pick:
            lst.selection_set(i)
        picked()
        refresh_saves()

    def picked(*_):
        st["cards"] = [st["all"][i] for i in lst.curselection()]
        out = []
        for c in st["cards"]:
            out += ["== %s ==" % os.path.basename(c.path)] + describe(c) + [""]
        out += st.get("bad", [])
        show(out or ["No card files (207 bytes, .bin) there."] if not st.get("all") else out or ["Pick a card above."])
        go["state"] = "normal" if st["cards"] else "disabled"

    def run():
        sd, pick = save_dir(), svar.get()
        if not sd or not pick:
            return
        if game_running():
            messagebox.showwarning("Card import", "The game is running. Close it first: it would write its own save over this one.")
            return
        slot, new = int(pick.split("save ")[1].split()[0]), pick.startswith("New")
        labels, problem = plan(st["cards"], [] if new else garage_cars(os.path.join(sd, "garage%d" % slot)), target())
        if problem:
            messagebox.showwarning("Card import", problem)
            return
        what = "\n".join("%s as %s" % (c.name or "(no name)", lab) for c, lab in zip(st["cards"], labels))
        if not messagebox.askyesno("Card import", "%s save %d:\n\n%s\n\nThe files it changes are backed up first. Go ahead?" %
                                   ("Make" if new else "Add to", slot, what)):
            return
        done, problem = import_cards(sd, st["cards"], slot, new, st["names"], target())
        if problem:
            messagebox.showerror("Card import", problem)
        else:
            messagebox.showinfo("Card import", "\n".join(done) + "\n\nStart the game and pick save %d on the SAVE DATA screen." % slot)
        refresh_saves()

    go["command"] = run
    lst.bind("<<ListboxSelect>>", picked)
    bbox.bind("<<ComboboxSelected>>", lambda *_: (st.pop("save_dir", None), svar.set(""), refresh_saves()))
    refresh_saves()
    if os.environ.get("CARDIMPORT_TEST"):  # (a test: the window unseen, the cards read, what it shows printed, closed)
        root.withdraw()
        if os.environ.get("CARDIMPORT_TEST_SAVE"):
            other_save(os.environ["CARDIMPORT_TEST_SAVE"])
        load(os.environ["CARDIMPORT_TEST"])
        print("list:", list(lst.get(0, "end")), "picked:", list(lst.curselection()))
        print(txt.get("1.0", "end").strip())
        print("saves:", list(sbox["values"]), "chosen:", svar.get(), "import:", str(go["state"]))
        root.destroy()
        return
    root.mainloop()


if __name__ == "__main__":
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except (AttributeError, ValueError):
        pass
    if len(sys.argv) > 1:
        sys.exit(cli(sys.argv[1:]))
    gui()
