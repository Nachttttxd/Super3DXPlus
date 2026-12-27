"""Super3DX+ Lite (old and slow phones, platform/android/build_apk.py --lite): the game's data made small; worse pictures are fine.

    python tools/lite_data.py <data folder> <out folder> [--max 64] [--car-max 128]

  .wpk (maps, cars, wheels): every 16-bit and RGBA8 texture (power-of-two sides) halved, each texel the mean of
    its 2 x 2, until its longest side is --max at most (the maps; --car-max for cars/ and wheels/, seen close in the menus); the textures packed tight again, everything after them
    moved up and every file offset that points there moved with it (render.c wpk_open: the header's tables,
    the batches' vertices and indices, the gloss section's cubes and normals). A file whose layout is not the
    expected one (the textures one run, nothing else in it) is copied as it is.
  menu.bin, menu_extra.bin: the sprites zlib-packed, and those of --half-area pixels or more (the backgrounds and big pictures)
    kept at half the size each way, flagged in their size's top bit (anm.c ANM_HALF draws them at the full size).
  sound/bgm: the .ogg (bgm.c decodes it on Android too) (Vorbis q0, about 64 kbit/s; ffmpeg does not take a negative q); the .m4a left out (the app does not play it).
  the attract movies: the .mp4 (Android's) 640 wide, H.264 baseline; the .wmv (the PC's) left out.
  everything else copied.
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import zlib

import numpy as np

HDR = struct.Struct("<4s3If3I")  # magic, n_tex, n_chunk, n_batch, chunk_size, tex_off, chunk_off, batch_off
TEX = struct.Struct("<48s2H3I")  # name, w, h, fmt, off, size
WPK_RGBA8 = 16
BITS = {0: (5, 6, 5, 0), 1: (4, 4, 4, 4), 2: (5, 5, 5, 1)}  # render.c TEX_BITS: from the top, red first
FFMPEG = os.environ.get("FFMPEG") or shutil.which("ffmpeg") or ""


def pot(n):
    return n > 0 and n & (n - 1) == 0


def halve16(px, w, h, fmt):
    """a 16-bit texture (w x h) halved: each channel the rounded mean of its 2 x 2"""
    v = px.astype(np.uint32).reshape(h, w)
    out = np.zeros((h // 2, w // 2), np.uint32)
    shift = 16
    for b in BITS[fmt]:
        if not b:
            continue
        shift -= b
        c = (v >> shift) & ((1 << b) - 1)
        m = (c[0::2, 0::2] + c[1::2, 0::2] + c[0::2, 1::2] + c[1::2, 1::2] + 2) // 4
        out |= m << shift
    return out.astype(np.uint16)


def halve8(px, w, h):
    v = px.astype(np.uint32).reshape(h, w, 4)
    m = (v[0::2, 0::2] + v[1::2, 0::2] + v[0::2, 1::2] + v[1::2, 1::2] + 2) // 4
    return m.astype(np.uint8)


def shrink(data, w, h, fmt, size, limit):
    """the texture's bytes made at most `limit` on its longest side: (bytes, w, h), or None to keep it"""
    if fmt in BITS:
        bpp = 2
    elif fmt == WPK_RGBA8:
        bpp = 4
    else:
        return None  # (ASTC and the rest: as they are)
    if not (pot(w) and pot(h)) or size < w * h * bpp or max(w, h) <= limit:
        return None
    if bpp == 2:
        px = np.frombuffer(data[: w * h * 2], "<u2")
    else:
        px = np.frombuffer(data[: w * h * 4], np.uint8)
    while max(w, h) > limit and min(w, h) >= 8:
        px = halve16(px.reshape(-1), w, h, fmt).reshape(-1) if bpp == 2 else halve8(px.reshape(-1), w, h).reshape(-1)
        w, h = w // 2, h // 2
    return (px.astype("<u2").tobytes() if bpp == 2 else px.tobytes()), w, h


def wpk(src, dst, limit):
    d = bytearray(open(src, "rb").read())
    if len(d) < HDR.size:
        return None
    magic, n_tex, n_chunk, n_batch, cs, tex_off, chunk_off, batch_off = HDR.unpack_from(d, 0)
    if magic not in (b"WPK1", b"WPK2", b"WPK3"):
        return None
    v3 = magic == b"WPK3"
    rec = 28 if v3 else 20
    chunk_rec = 36 if magic != b"WPK1" else 32
    texs = [list(TEX.unpack_from(d, tex_off + i * TEX.size)) for i in range(n_tex)]
    owned = sorted([t for t in texs if t[5] > 0], key=lambda t: t[4])
    if not owned:
        return None
    lo, hi = owned[0][4], owned[-1][4] + owned[-1][5]
    # (the textures: one run, back to back)
    pos = lo
    for t in owned:
        if t[4] != pos:
            return "texture region not contiguous"
        pos += t[5]
    if pos != hi:
        return "texture region"
    # the other things the file points at, none inside the textures' run
    ranges = [(tex_off, tex_off + n_tex * TEX.size), (chunk_off, chunk_off + n_chunk * chunk_rec), (batch_off, batch_off + n_batch * rec)]
    batches = []
    for i in range(n_batch):
        o = batch_off + i * rec
        tex, flags, vo, vc, io, ic = struct.unpack_from("<2H4I", d, o)
        batches.append((o, vo, io))
        ranges.append((vo, vo + vc * (32 if v3 else 24)))
        ranges.append((io, io + ic * 2))
    gloss = None
    if not v3 and len(d) >= 8 and d[-4:] == b"GLS1":
        goff = struct.unpack_from("<I", d, len(d) - 8)[0]
        n0, n1 = struct.unpack_from("<2I", d, goff)
        gloss = (goff, n0, n1)
        ranges.append((goff, goff + 8 + n0 * 72 + n1 * 12))
        for c in range(n0):
            for f in range(6):
                r = goff + 8 + 72 * c + 12 * f
                size, fmt, off, nbytes = struct.unpack_from("<2H2I", d, r)
                ranges.append((off, off + nbytes))
        for g in range(n1):
            r = goff + 8 + n0 * 72 + 12 * g
            b, t0, t1, noff = struct.unpack_from("<I2HI", d, r)
            if noff and b < n_batch:
                vo = batches[b][1]
                vc = struct.unpack_from("<I", d, batches[b][0] + 8)[0]
                ranges.append((noff, noff + vc * 8))
    for a, b in ranges:
        if a < hi and b > lo:
            return "something else inside the textures (%d..%d)" % (a, b)
    # the textures made small, packed again
    out = bytearray()
    new = {}
    for t in owned:
        name, w, h, fmt, off, size = t
        s = shrink(bytes(d[off : off + size]), w, h, fmt, size, limit)
        data, nw, nh = (bytes(d[off : off + size]), w, h) if s is None else s
        new[id(t)] = (lo + len(out), len(data), nw, nh)
        out += data
        if len(out) % 4:
            out += b"\0" * (4 - len(out) % 4)
    delta = len(out) - (hi - lo)
    moved = lambda p: p + delta if p >= hi else p
    nd = bytearray(d[:lo]) + out + d[hi:]
    # every offset that points past the textures, moved up (written where its record now is)
    struct.pack_into("<3I", nd, 20, moved(tex_off), moved(chunk_off), moved(batch_off))
    for i, t in enumerate(texs):
        r = moved(tex_off) + i * TEX.size
        if t[5] > 0:
            off, size, nw, nh = new[id(t)]
            struct.pack_into("<2H3I", nd, r + 48, nw, nh, t[3], off, size)
    for o, vo, io in batches:
        r = moved(o)
        struct.pack_into("<I", nd, r + 4, moved(vo))
        struct.pack_into("<I", nd, r + 12, moved(io))
    if gloss:
        goff, n0, n1 = gloss
        ng = moved(goff)
        struct.pack_into("<I", nd, len(nd) - 8, ng)
        for c in range(n0):
            for f in range(6):
                r = ng + 8 + 72 * c + 12 * f
                off = struct.unpack_from("<I", nd, r + 4)[0]
                struct.pack_into("<I", nd, r + 4, moved(off))
        for g in range(n1):
            r = ng + 8 + n0 * 72 + 12 * g
            noff = struct.unpack_from("<I", nd, r + 8)[0]
            if noff:
                struct.pack_into("<I", nd, r + 8, moved(noff))
    open(dst, "wb").write(nd)
    return len(d), len(nd)


def half_rgba(px, w, h):
    """an RGBA picture at half the size each way (odd sides rounded up), each texel the mean of its 2 x 2, colour weighted by alpha"""
    a = np.frombuffer(px, np.uint8).reshape(h, w, 4).astype(np.uint32)
    if h % 2:
        a = np.concatenate([a, a[-1:]], 0)
    if w % 2:
        a = np.concatenate([a, a[:, -1:]], 1)
    q = [a[0::2, 0::2], a[1::2, 0::2], a[0::2, 1::2], a[1::2, 1::2]]
    al = sum(x[..., 3] for x in q)
    out = np.zeros(q[0].shape, np.uint32)
    for c in range(3):
        wsum = sum(x[..., c] * x[..., 3] for x in q)
        plain = (sum(x[..., c] for x in q) + 2) // 4
        out[..., c] = np.where(al > 0, (wsum + al // 2) // np.maximum(al, 1), plain)
    out[..., 3] = (al + 2) // 4
    return out.astype(np.uint8).tobytes()


def menu(src, dst, half_area=0):
    """menu.bin's raw sprites zlib-packed (the same pictures), the big ones at half the size; the rest of the file as it is"""
    d = open(src, "rb").read()
    if d[:4] != b"WMN3":
        shutil.copyfile(src, dst)
        return
    n = struct.unpack_from("<I", d, 4)[0]
    out = bytearray(d[:8])
    p = 8
    for _ in range(n):
        sid, w, h, zs = struct.unpack_from("<I2HI", d, p)
        p += 12
        size = zs if zs else w * h * 4
        px = d[p : p + size]
        p += size
        if half_area and w * h >= half_area and w >= 4 and h >= 4:
            raw = zlib.decompress(px) if zs else px
            if len(raw) == w * h * 4:
                z = zlib.compress(half_rgba(raw, w, h), 9)
                out += struct.pack("<I2HI", sid, w, h, len(z) | 0x80000000) + z
                continue
        if not zs:
            z = zlib.compress(px, 9)
            if len(z) < len(px):
                px, zs = z, len(z)
        out += struct.pack("<I2HI", sid, w, h, zs) + px
    out += d[p:]
    open(dst, "wb").write(out)


def media(src, dst, kind):
    if not FFMPEG:
        sys.exit("ffmpeg not found (set FFMPEG)")
    if kind == "ogg":
        args = ["-vn", "-map_metadata", "0", "-c:a", "libvorbis", "-q:a", "0", "-ac", "2", "-ar", "44100"]
    else:
        args = ["-vf", "scale=640:-2", "-c:v", "libx264", "-profile:v", "baseline", "-level", "3.0", "-pix_fmt", "yuv420p",
                "-crf", "30", "-preset", "slow", "-c:a", "aac", "-b:a", "64k", "-ac", "2", "-movflags", "+faststart"]
    r = subprocess.run([FFMPEG, "-y", "-loglevel", "error", "-i", src] + args + [dst], capture_output=True, text=True)
    if r.returncode != 0 or not os.path.isfile(dst) or os.path.getsize(dst) >= os.path.getsize(src):
        shutil.copyfile(src, dst)  # (could not make it smaller: as it is)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src")
    ap.add_argument("out")
    ap.add_argument("--max", type=int, default=64)
    ap.add_argument("--car-max", type=int, default=128)
    ap.add_argument("--half-area", type=int, default=65536, help="menu sprites of this many pixels or more kept at half the size (0: none)")
    a = ap.parse_args()
    before = after = 0
    kept = []
    for dp, dn, fn in os.walk(a.src):
        rel = os.path.relpath(dp, a.src)
        if rel.split(os.sep)[0] in ("save", "save-run"):
            continue
        od = os.path.join(a.out, rel)
        os.makedirs(od, exist_ok=True)
        for f in sorted(fn):
            s, o = os.path.join(dp, f), os.path.join(od, f)
            size = os.path.getsize(s)
            before += size
            low = f.lower()
            if low.endswith(".m4a") and os.path.basename(dp) == "bgm" or low.endswith(".wmv"):
                continue  # (not played on Android: the music is the .ogg, the movies the .mp4)
            if low.endswith(".wpk"):
                r = wpk(s, o, a.car_max if rel.split(os.sep)[0] in ("cars", "wheels") else a.max)
                if not isinstance(r, tuple):
                    shutil.copyfile(s, o)
                    if r:
                        kept.append("%s: %s" % (os.path.join(rel, f), r))
            elif low in ("menu.bin", "menu_extra.bin"):
                menu(s, o, a.half_area)
            elif low.endswith(".ogg") and os.path.basename(dp) == "bgm":
                media(s, o, "ogg")
            elif low.endswith(".mp4"):
                media(s, o, "mp4")
            else:
                shutil.copyfile(s, o)
            after += os.path.getsize(o)
    for k in kept:
        print("kept as it is:", k)
    print("data: %.0f MB -> %.0f MB" % (before / 1048576, after / 1048576))


if __name__ == "__main__":
    main()
