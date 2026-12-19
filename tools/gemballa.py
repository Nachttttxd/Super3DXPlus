#!/usr/bin/env python3
"""The export build with the Gemballa cars, from a Japan dump (issue 79).

The export dump ships the three Gemballa cars' folders empty (data/car/gem_964_38RS, gem_964_RSR, gem_997_AVA) and its story
swaps their rivals for other cars (Shima's 3.8 RS for a Z33, Masaki's RSR for a Eunos Cosmo, Kijima's for an RX-8, Ishida's
Avalanche for an Alcyone SVX). Everything else they need is in the export dump too: the rivals' own models (data/characar/gem_*),
their wheels, lamps, sounds, tuning animations and most of their pictures; 30 of the pictures (the cars' logos, the wheel photos,
the rival boxes' car names) are blank stand-ins there. With a Japan dump beside it (SUPER3DX_GEMBALLA=<the Japan dump>):

- the dump's view (pipeline.py arcade_view) takes the three car folders from the Japan dump, so cardb.py, pack_cars.py, the vinyl,
  halo, backfire and tyre tables find them; cardb.py marks the maker "restored";
- the story tables are the export build's own with the Japan build's Gemballa rivals put back (`patch`): the rivals' car type,
  model and rival model (rivaldb.h), the 10-in-a-row's Shima (tendb.h), the story movies' cars (storymovie.h), the title pages'
  and rival boxes' car pictures (storypre.h, storyinfo.h), each picture by its name in this build. The Japan build's tables are
  read in a throwaway copy of the tools (build/gemballa-jp: `pipeline.py gen` on the Japan dump, some 20 seconds, kept while the
  Japan dump and the tools are the same);
- menu.bin is the same file with or without them (menupack.py leaves restored makers out): what they add goes in menu_extra.bin
  (extrapack.py, from tools/gemballa.json, which `patch` writes): the cars' pictures, colour names and card names, the six-maker
  select's two animations (the Japan build's, its pictures renumbered by name), the story pictures put back, and the Japan
  originals of the blank pictures. So a standard export build becomes this one (and back) with the quick steps alone.

    python tools/gemballa.py check <Japan dump>     is it a Japan dump with the three cars? (exit 1 and why, if not)
    python tools/gemballa.py prepare <Japan dump>   the Japan build's tables in build/gemballa-jp
    python tools/gemballa.py patch rivaldb|story|tendb     (pipeline.py gen, with SUPER3DX_GEMBALLA set)
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
JAPAN_MD5 = "22b9bbcc5a0cefd42a4e83b2dd892c98"  # (docs/BUILDS.md)
EXPORT_MD5 = "aac96862372ee774a14096792fc40c13"
GEM_CARS = ("gem_964_38RS", "gem_964_RSR", "gem_997_AVA")
JP_DIR = os.path.join(ROOT, "build", "gemballa-jp")
OUT_JSON = os.path.join(HERE, "gemballa.json")
# a picture of the Gemballa cars or their rivals, by name (only ever asked of a picture the two builds' tables give differently)
GEM_PIC = re.compile(r"gem|38rs|rsr|_ava|avalanche|964|997", re.I)


def source():
    """the Japan dump to take the Gemballa cars from (SUPER3DX_GEMBALLA), or None"""
    p = os.environ.get("SUPER3DX_GEMBALLA")
    return os.path.abspath(p) if p else None


def md5_of(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def find_dump(path):
    """the folder with `main` and `data/`: the one given or one below it (the Japan version's, where a folder holds both versions)"""
    path = os.path.abspath(path)
    found = [d for d in [path] + ([os.path.join(path, e) for e in sorted(os.listdir(path))] if os.path.isdir(path) else [])
             if os.path.isfile(os.path.join(d, "main")) and os.path.isdir(os.path.join(d, "data"))]
    if found and found[0] == path:
        return path
    return next((d for d in found if md5_of(os.path.join(d, "main")) == JAPAN_MD5), found[0] if found else None)


def problem(jp):
    """why `jp` cannot give the Gemballa cars (None: it can)"""
    d = find_dump(jp) if jp and os.path.isdir(jp) else None
    if not d:
        return "no `main` file and `data` folder in %s" % jp
    m = md5_of(os.path.join(d, "main"))
    if m == EXPORT_MD5:
        return "%s is the Export version: the Gemballa cars come from the Japan version" % d
    if m != JAPAN_MD5:
        return "%s is not the Japan version of 3DX+ this project knows (its `main` differs)" % d
    missing = [c for c in GEM_CARS if not os.path.isfile(os.path.join(d, "data", "car", c, "car.lua"))]
    if missing:
        return "%s has no data for %s (data/car/<name>/car.lua): is the dump complete?" % (d, ", ".join(missing))
    return None


# ---------------------------------------------------------------------------------------------- the Japan build's tables
def _tools_stamp():
    h = hashlib.md5()
    for base, dirs, files in os.walk(HERE):
        dirs[:] = sorted(x for x in dirs if x not in ("__pycache__", "dev", "test", "vkprogs", "media"))
        for f in sorted(files):
            if f.endswith(".py") and f != "gemballa.py":
                h.update(f.encode())
                h.update(open(os.path.join(base, f), "rb").read())
    return h.hexdigest()


def prepare(jp, py=sys.executable):
    """the Japan build's generated tables (src/*.h) and its picture names, made in build/gemballa-jp (kept while the same)"""
    jp = find_dump(jp)
    stamp = {"main": md5_of(os.path.join(jp, "main")), "tools": _tools_stamp()}
    sp = os.path.join(JP_DIR, "stamp.json")
    try:
        if json.load(open(sp)) == stamp and os.path.isfile(os.path.join(JP_DIR, "names.json")):
            return JP_DIR
    except (OSError, ValueError):
        pass
    print("the Japan build's story tables (for the Gemballa rivals), in %s..." % os.path.relpath(JP_DIR, ROOT), flush=True)
    if os.path.isdir(JP_DIR):
        shutil.rmtree(JP_DIR, ignore_errors=True)
    os.makedirs(JP_DIR)
    ign = shutil.ignore_patterns("__pycache__", "*.pyc")
    shutil.copytree(HERE, os.path.join(JP_DIR, "tools"), ignore=ign)
    shutil.copytree(os.path.join(ROOT, "src"), os.path.join(JP_DIR, "src"), ignore=ign)
    for f in ("gemballa.json",):
        p = os.path.join(JP_DIR, "tools", f)
        if os.path.exists(p):
            os.remove(p)
    env = dict(os.environ)
    env.pop("SUPER3DX_GEMBALLA", None)
    env.pop("SUPER3DX_VIEW_DIR", None)
    env["PYTHONUTF8"] = "1"
    log = os.path.join(JP_DIR, "gen.log")
    with open(log, "w", encoding="utf-8") as f:
        r = subprocess.run([py, os.path.join("tools", "pipeline.py"), "gen", jp], cwd=JP_DIR, env=env, stdout=f, stderr=subprocess.STDOUT)
    if r.returncode:
        sys.exit("could not read the Japan build's tables (exit %d): see %s" % (r.returncode, log))
    env["WMMT_MAIN"] = os.path.join(jp, "main")
    r = subprocess.run([py, "-c", "import json, sys; sys.path.insert(0, %r); import sprids; json.dump(sprids.table()[0], open(%r, 'w'))"
                        % (os.path.join(JP_DIR, "tools"), os.path.join(JP_DIR, "names.json"))], env=env)
    if r.returncode:
        sys.exit("could not read the Japan build's picture names")
    json.dump(stamp, open(sp, "w"))
    return JP_DIR


# ---------------------------------------------------------------------------------------------- the headers
def _read(path):
    return open(path, encoding="utf-8").read()


def _write(path, text):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


RIVAL_RE = re.compile(r'^  \{ (-?\d+), (-?\d+), (-?\d+), (-?\d+), (-?\d+), (-?\d+), "([^"]*)", (-?\d+), (-?\d+) \},$', re.M)


def _chara_list(text):
    block = re.search(r"static const char \*const RIVALDB_CHARA\[RIVALDB_NCHARA\] = \{\n(.*?)\n\};", text, re.S)
    return re.findall(r'"([^"]*)"', block.group(1)), block


def patch_rivaldb(ours_path, jp_path, characar):
    ours, jp = _read(ours_path), _read(jp_path)
    jrows = {tuple(map(int, m.group(1, 2, 3))): m for m in RIVAL_RE.finditer(jp)}
    jchara, _ = _chara_list(jp)
    chara, block = _chara_list(ours)
    changed = []

    def row(m):
        key = tuple(map(int, m.group(1, 2, 3)))
        j = jrows.get(key)
        if not j or not j.group(7).startswith("CHARA_GEM_") or j.group(7) == m.group(7):
            return m.group(0)
        if j.group(4) != m.group(4):
            print("gemballa: story select %d race %d rival %d is another character in the Japan build: kept" % key)
            return m.group(0)
        folder = jchara[int(j.group(8))] if int(j.group(8)) >= 0 else None
        if folder is None or not os.path.isdir(os.path.join(characar, folder)):
            sys.exit("gemballa: the rival model %s is not in %s" % (folder, characar))
        if folder not in chara:
            chara.append(folder)
        changed.append((key, m.group(7), j.group(7)))
        return '  { %s, %s, %s, %s, %s, %s, "%s", %d, %s },' % (m.group(1), m.group(2), m.group(3), m.group(4), j.group(5), j.group(6), j.group(7),
                                                                chara.index(folder), m.group(9))

    out = RIVAL_RE.sub(row, ours)
    _, block = _chara_list(out)
    out = out[:block.start(1)] + "\n".join('  "%s",' % c for c in chara) + out[block.end(1):]
    out = re.sub(r"#define RIVALDB_NCHARA \d+", "#define RIVALDB_NCHARA %d" % len(chara), out)
    out = re.sub(r"#define RIVALCHAR_\w+ \d+\n", "", out).replace("\n#endif", "".join("#define RIVALCHAR_%s %d\n" % (c, k) for k, c in enumerate(chara)) + "\n#endif")
    _write(ours_path, out)
    print("gemballa: %d story rivals back in their Gemballa (%s), %d rival models" %
          (len(changed), ", ".join(sorted({"%s for %s" % (b[6:], a[6:]) for _, a, b in changed})), len(chara)))
    if not changed:
        sys.exit("gemballa: no story rival to put back: the two builds' story tables are not the ones expected")
    return changed


TEN_RE = re.compile(r'^  \{ (-?\d+), (-?\d+), "([^"]*)", (-?\d+) \},$', re.M)


def patch_tendb(ours_path, jp_path, rival_ours, rival_jp):
    ours, jp = _read(ours_path), _read(jp_path)
    jrows = list(TEN_RE.finditer(jp))
    jchara, _ = _chara_list(_read(rival_jp))
    chara, _ = _chara_list(_read(rival_ours))
    rows = list(TEN_RE.finditer(ours))
    if len(rows) != len(jrows):
        sys.exit("gemballa: the 10-in-a-row's characters differ between the builds (%d, %d)" % (len(rows), len(jrows)))
    n = 0
    out, last = [], 0
    for m, j in zip(rows, jrows):
        out.append(ours[last:m.start()])
        last = m.end()
        if j.group(3).startswith("CHARA_GEM_") and j.group(3) != m.group(3):
            jc = int(j.group(4))
            c = chara.index(jchara[jc]) if jc >= 0 and jchara[jc] in chara else -1
            out.append('  { %s, %s, "%s", %d },' % (j.group(1), j.group(2), j.group(3), c))
            n += 1
        else:
            out.append(m.group(0))
    out.append(ours[last:])
    _write(ours_path, "".join(out))
    print("gemballa: %d of the 10-in-a-row's characters back in their Gemballa" % n)


def _rows(text, pattern):
    return list(re.finditer(pattern, text, re.M))


def patch_story(src, jsrc, names_ex, names_jp):
    """storyinfo.h's car pictures, storypre.h's rivals' car pictures, storymovie.h's cars: the Japan build's where they are the
    Gemballa's. Returns the pictures (this build's ids) brought in."""
    by_name = {}
    for i, n in sorted(names_ex.items()):
        by_name.setdefault(n, i)
    pics = set()

    def pic(jid, oid):
        jn, on = names_jp.get(jid), names_ex.get(oid)
        if jn is None or jn == on or not GEM_PIC.search(jn):
            return oid
        if jn not in by_name:
            print("gemballa: this build has no picture %s: kept %s" % (jn, on))
            return oid
        pics.add(by_name[jn])
        return by_name[jn]

    # storyinfo: { chara, face, name, car, wide } by character
    pat = r"^  \{ (\d+), (-?\d+), (-?\d+), (-?\d+), (-?\d+) \},$"
    ours, jp = _read(os.path.join(src, "storyinfo.h")), _read(os.path.join(jsrc, "storyinfo.h"))
    jrows = {int(m.group(1)): m for m in _rows(jp, pat)}
    n = [0]

    def info(m):
        j = jrows.get(int(m.group(1)))
        if not j:
            return m.group(0)
        car = pic(int(j.group(4)), int(m.group(4)))
        if car == int(m.group(4)):
            return m.group(0)
        n[0] += 1
        return "  { %s, %s, %s, %d, %s }," % (m.group(1), m.group(2), m.group(3), car, m.group(5))

    _write(os.path.join(src, "storyinfo.h"), re.sub(pat, info, ours, flags=re.M))
    print("gemballa: %d rival boxes' car pictures" % n[0])

    # storypre: { episode, picture, title, { c0, c1, c2 }, { b0, b1 }, info } in order
    pat = r"^  \{ (\d+), (-?\d+), (-?\d+), \{ (-?\d+), (-?\d+), (-?\d+) \}, (\{ -?\d+, -?\d+ \}), (-?\d+) \},$"
    ours, jp = _read(os.path.join(src, "storypre.h")), _read(os.path.join(jsrc, "storypre.h"))
    jrows = {int(m.group(1)): m for m in _rows(jp, pat)}
    n = [0]

    def pre(m):
        j = jrows.get(int(m.group(1)))
        if not j:
            return m.group(0)
        cars = [pic(int(j.group(4 + k)), int(m.group(4 + k))) if int(m.group(4 + k)) != 1 else 1 for k in range(3)]
        if cars == [int(m.group(4 + k)) for k in range(3)]:
            return m.group(0)
        n[0] += 1
        return "  { %s, %s, %s, { %d, %d, %d }, %s, %s }," % (m.group(1), m.group(2), m.group(3), *cars, m.group(7), m.group(8))

    _write(os.path.join(src, "storypre.h"), re.sub(pat, pre, ours, flags=re.M))
    print("gemballa: %d story title pages' rival pictures" % n[0])

    # storymovie: { select, race, movie, { a, b, c }, fade, demo } in order: the cars' ECarTypes (1, 2, 3: the Gemballas)
    pat = r"^  \{ (\d+), (\d+), (-?\d+), \{ (-?\d+), (-?\d+), (-?\d+) \}, (-?\d+), (-?\d+) \},$"
    ours, jp = _read(os.path.join(src, "storymovie.h")), _read(os.path.join(jsrc, "storymovie.h"))
    jrows = {(int(m.group(1)), int(m.group(2))): m for m in _rows(jp, pat)}
    n = [0]

    def movie(m):
        j = jrows.get((int(m.group(1)), int(m.group(2))))
        if not j:
            return m.group(0)
        cars = [int(j.group(4 + k)) if int(j.group(4 + k)) in (1, 2, 3) else int(m.group(4 + k)) for k in range(3)]
        if cars == [int(m.group(4 + k)) for k in range(3)]:
            return m.group(0)
        n[0] += 1
        return "  { %s, %s, %s, { %d, %d, %d }, %s, %s }," % (m.group(1), m.group(2), m.group(3), *cars, m.group(7), m.group(8))

    _write(os.path.join(src, "storymovie.h"), re.sub(pat, movie, ours, flags=re.M))
    print("gemballa: %d story movies' cars" % n[0])
    return pics


def _record(**kw):
    """tools/gemballa.json: what menu_extra.bin must carry (extrapack.py)"""
    try:
        d = json.load(open(OUT_JSON, encoding="utf-8"))
    except (OSError, ValueError):
        d = {}
    d.update(kw)
    with open(OUT_JSON, "w", encoding="utf-8") as f:
        json.dump(d, f, indent=1)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    cmd = sys.argv[1]
    if cmd == "check":
        p = problem(sys.argv[2])
        print(p or "ok: %s" % find_dump(sys.argv[2]))
        sys.exit(1 if p else 0)
    if cmd == "prepare":
        p = problem(sys.argv[2])
        if p:
            sys.exit(p)
        print(prepare(sys.argv[2]))
        return
    if cmd != "patch":
        sys.exit(__doc__)
    jp = source()
    if not jp:
        sys.exit("gemballa.py patch: SUPER3DX_GEMBALLA names no Japan dump")
    jdir = prepare(jp)
    jsrc = os.path.join(jdir, "src")
    src = os.path.join(ROOT, "src")
    what = sys.argv[2]
    if what == "rivaldb":
        view_data = os.path.join(os.path.dirname(os.environ["WMMT_MAIN"]), "data")
        if os.path.exists(OUT_JSON):
            os.remove(OUT_JSON)
        patch_rivaldb(os.path.join(src, "rivaldb.h"), os.path.join(jsrc, "rivaldb.h"), os.path.join(view_data, "characar"))
        _record(jp=find_dump(jp), jp_names=os.path.join(jdir, "names.json"))
    elif what == "story":
        sys.path.insert(0, HERE)
        import sprids
        names_ex = sprids.table()[0]
        names_jp = {int(k): v for k, v in json.load(open(os.path.join(jdir, "names.json"))).items()}
        pics = patch_story(src, jsrc, names_ex, names_jp)
        _record(story_sprites=sorted(pics))
    elif what == "tendb":
        patch_tendb(os.path.join(src, "tendb.h"), os.path.join(jsrc, "tendb.h"), os.path.join(src, "rivaldb.h"), os.path.join(jsrc, "rivaldb.h"))
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
