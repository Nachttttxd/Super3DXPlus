"""Pack the arcade's starter ghosts (data/target/<us|jp>/*.target.gz: the ghost battle's players the machine comes with) into data/ghosts.bin.

usage: ghostpack.py <arcade data dir> <out ghosts.bin>

A .target.gz is clTargetData's text (one "name = value" a line: the player's number and name, then per area the car, its parts and tune, the class, the
title, the ramp and route ...) with the runs among it: "-- trail <area> size <n>\\n--{{\\n" and n bytes, yt::CSampler's file (magic 0x70426a, the areas, the
samples' bytes as differences, a byte sum). Areas with no run are left out. The folder is the build's language's ("us" for the export build).

ghosts.bin ("MGG1"): u32 version 1, u32 n, then n records of 80 bytes, then the runs, each zlib-packed:
  u32 id1, id2 (the player's number), u16 name[5] (UTF-16, 0 past its end), u8 area, ramp, route, class, u16 model (clEffCarType), u8 special colour,
  vinyl, bonnet, wing, aero, mirror, wheel (src/menu.h's numbers), neon, power, handling, dress-up level, developer's, u16 title, wins, u32 odometer (km),
  u8 driving (cool/wild), driving (smooth/rough), u16 0, u32 offset, packed size, size, zeros
"""
from wmmtaddr import lang  # the build's text language
import glob
import gzip
import os
import re
import struct
import sys
import zlib

REC = struct.Struct("<II5H4BH12BHHIBBHIII20x")


def check(run):
    """a whole run: its sizes and its byte sum"""
    if len(run) < 28 or struct.unpack_from("<I", run)[0] != 0x70426A:
        return False
    na, = struct.unpack_from("<i", run, 4)
    if not 1 <= na <= 64 or len(run) < 28 + 4 * na:
        return False
    n, = struct.unpack_from("<i", run, 20 + 4 * na)
    return n >= 2 and len(run) == 28 + 4 * na + 48 * n and sum(run[:-4]) & 0xFFFFFFFF == struct.unpack_from("<I", run, len(run) - 4)[0]


def main():
    assert REC.size == 80, REC.size
    src = os.path.join(sys.argv[1], "target")
    files = []
    for region in ("us", "jp") if lang() == "en" else ("jp", "us"):
        files = files or sorted(glob.glob(os.path.join(src, region, "*.target.gz")))
    if not files:  # (a dump without them: the arcade's built-in ghosts only)
        print("no starter ghosts in %s: the game has its built-in ones only" % src)
    recs, runs, at, bad = [], [], 0, 0
    for f in files:
        d = gzip.open(f).read()
        trails = {}
        text = []
        last = 0
        for m in re.finditer(rb"-- trail (\d+) size (\d+)\r?\n", d):
            if m.start() < last:
                continue  # (inside a run's bytes)
            a, n = int(m[1]), int(m[2])
            text.append(d[last:m.start()])
            p = m.end()
            if d[p:p + 5] == b"--{{\n":
                trails[a] = d[p + 5:p + 5 + n]
                p += 5 + n
            last = p
        text.append(d[last:])
        h = {}
        for line in b"\n".join(text).decode("utf-8", "replace").splitlines():
            w = re.fullmatch(r"(\w+) = (-?\d+)", line.strip())
            if w:
                h[w[1]] = int(w[2])
        if "id1_" not in h:
            print("ghostpack.py: %s: not a ghost" % os.path.basename(f))
            bad += 1
            continue
        for a in range(8):
            run = trails.get(a, b"")
            if not run:
                continue
            if not check(run):
                print("ghostpack.py: %s: area %d's run is damaged, left out" % (os.path.basename(f), a))
                bad += 1
                continue
            g = lambda k: h.get("area%d_%s_" % (a, k), 0)
            z = zlib.compress(run, 9)
            wheel = g("wheel")  # (emTireModelID, 143 the car's own; the port's: 0 its own, else + 1)
            recs.append((h["id1_"], h["id2_"], *(h.get("name%d_" % i, 0) for i in range(5)), a, g("ramp"), g("route"), g("class"), g("car"), g("custom_color"), g("vinyl"),
                         g("bonnet"), g("wing"), g("aero"), g("aero_mirror"), 0 if wheel == 143 else wheel + 1, g("neon"), g("tune_power"), g("tune_handling"), g("dress"),
                         h.get("id_devel_", 0), g("title"), g("player_win_count"), g("odo_count"), g("cool_wild"), g("smooth_rough"), 0, at, len(z), len(run)))
            runs.append(z)
            at += len(z)
    out = sys.argv[2]
    base = 12 + REC.size * len(recs)
    with open(out + ".part", "wb") as f:
        f.write(b"MGG1" + struct.pack("<II", 1, len(recs)))
        for r in recs:
            f.write(REC.pack(*r[:-3], base + r[-3], *r[-2:]))
        for z in runs:
            f.write(z)
    os.replace(out + ".part", out)
    print("ghosts.bin: %d players, %d runs, %.1f MB%s" % (len(files), len(recs), (base + at) / 1e6, ", %d left out" % bad if bad else ""))


main()
