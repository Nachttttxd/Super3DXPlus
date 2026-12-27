"""Pack every car the car select offers (tools/cars.json, from cardb.py) into
data/cars/<folder>.wpk, dressed the way the arcade's car.lua describes it:

- BodyIGB.normal, the stock body: its switch nodes (the table at A(0x97773c0) in main) set
  as clCarModelData::constructBody does for an untuned car: MUFFLER1, WINKER1, GLASS1,
  the driver, no roll bar, fog lights, winkers, reversing light or full tail lamps
  (LAMP_REAR_ON*). Its lamps by the car's mode: a race's cars
  (clCarConstructParam mode 0, the official machine's 3) show the switches of A(0x9777460),
  the headlights on and the tail lamps half lit (LIGHT_ON, LAMP_REAR_HALF*); the menus'
  (mode 2) those of A(0x9777450), all off (LIGHT_OFF, LAMP_REAR_OFF*). Each set is a chunk
  group of its own (pack.LAMP_ON, pack.LAMP_OFF) that the renderer picks. So are the
  dress-up parts' children MIRROR1..2, WING1..4 and BONNET1..4 (pack.MIRROR, WING, BONNET).
- the brake lamp model clCarLampSource loads beside the body (nsBrakeParts::
  BrakeLampFileNameGetFromCarId by the car and body, tools/brakelamps.json from
  tools/brakelampdb.py: the Evos' GSR and RS share brakelamp_mit_CE9A.igb), all of it glowing
  (additive): its switches as the constructor and clCarLampManager::update leave them, RUN
  off the brake and STOP on it (chunk groups pack.BRAKE_RUN, pack.BRAKE_STOP, picked by the
  renderer), STOP_HIGH and STOP_WING2 on it too for the wings BrakelampHasHighMount and
  BrakelampHasWingBrake name (pack.BRAKE_HIGH, pack.BRAKE_WING2 + those wings' bits), LIGHT
  and the rest always (pack.BRAKE_LIGHT), the winkers (WINKER_L/R, MW_L/R: the hazard, which
  no car turns on) never. All of it in a race only: clCarEffectManager makes the lamp source
  for the race's cars, and clMenuCar::init loads just the body and the tyres.
- TireStatus.file[1]: the stock tyre model (the second is the tuned car's; each holds all four
  tyres at the FD3S's places, TIRE_W1_FL..RR), moved to TireLocation.normal and scaled by
  TireStatus.scale[1] (front, rear: scale_x across, scale_zy for the diameter).
- the wheel of TireStatus.wheel_name in wheel_list.lua (WHEEL_L / WHEEL_R at the hub), scaled like the tyre times the wheel's
  own scale and the tyre model's TIRE_W2 node it hangs under (rim_nodes: the rim size), twice: its def_mid model for the menus (WHEEL_MID + corner) and its def_low2 for the race (WHEEL_LOW +
  corner), each with the tyre (issue 145: constructTire's WheelIGBGet index is 1 in the race's modes 0 and 3, 2 elsewhere); a
  character's car (no wheel_name: its wheels are in the tyre model) has its tyres in pack.WHEEL + corner, the same everywhere. Its IGB blends it, but it
  is drawn with the solid meshes: in the blend pass nothing writes depth, so the hub axle
  behind the wheel face (a black hexagonal post) showed through the centre cap.
- BodyColorTexture.normal: paint 0 replaces the BaseTexture pages in place; paint k >= 1
  is stored as extra textures named "p<k>:<page texture>" that the game swaps in.
- ShadowIGB.normal: the shadow volume, as the pack's shadow group (render.c render_shadows).
- the tyres and wheels in chunk groups of their own per corner (pack.WHEEL + FL, FR, RL, RR),
  so the game can turn them as the arcade does.
- the tyres again as clCarModelData::constructTire sets them for a dress-up wheel (the
  construct param's wheel not 0x8f): the list's second tyre model (TireFileGet(1)), TireStatus.scale[2] (TireScaleGet's first argument 1)
  at CustomTireLocation (TireLocationGet's second), in pack.CTIRE + corner. The wheel itself
  is drawn from its own pack (--wheels).
- lit (WPK3): normals, and per mesh the arcade's car program (car.cg, car_blend.cg) with its
  EnvMapTexture, SpecularMapTexture and uniformEnvMapPower, for the renderer's car lighting.

usage: pack_cars.py <arcade root> <out dir> [folder...]
       pack_cars.py <arcade root> <out dir> --wheels  (data/wheels/<name>_<set>.wpk, <menu3d>.wpk)
       pack_cars.py <arcade root> --wheel-table      (src/carwheel.h)
       pack_cars.py <arcade root> <out dir> --aero a|b|c [folder...]  (data/cars/<folder>_aeroA.wpk ...)
       pack_cars.py <arcade root> <out dir> --chara [folder...]
--chara packs the story rivals' own cars (data/characar/<folder>, the list RIVALDB_CHARA in
src/rivaldb.h) the same way, each with its one paint.
--wheels packs the dress-up wheels (src/dressdb.h DRESS_WHEELS): wheel_list.lua's mid model (the menus')
and low2 model (the race's), each with the texture set's textures for it, scaled by the wheel's own
scale, WHEEL_L in chunk group WHEEL_MID / WHEEL_LOW, WHEEL_R in + 1, at the hub;
and each one's GET screen model (data/menu3d/wheel/<menu3d>.igb) as it is.
--wheel-table writes, by car (CARDB_PACKS) and body (normal, aero A..C), where a dress-up wheel
goes and how it is scaled: CustomTireLocation and TireStatus.scale[2], front and rear.
"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.join(_os.path.dirname(_os.path.abspath(__file__)), '..'))
from wmmtaddr import A  # the arcade addresses of the build being read
import json
import os
import re
import struct
import sys

import numpy as np
from PIL import Image

import lualite
import pack

HERE = os.path.dirname(os.path.abspath(__file__))
MAX_TEX = 512


# switch nodes left out (constructBody's 0x94208c0 and 0x9777480 lists, not shown again):
# fog lights, full tail lamps, winkers, the reversing light, vinyls (the roll bar is a chunk group of its own, shown
# for a tuned car)
PLATE = 0x180  # a car's black name plate (render.h WPK_PLATE)
HIDDEN = re.compile(r"^(FOG_LIGHT_ON|LAMP_REAR_ON\d*|L_WINKER_ON|R_WINKER_ON|BACK_LIGHT_ON|VINYL\d*)$")
# the lamps by mode: lit in a race, unlit in the menus
LAMP_ON = re.compile(r"^(LIGHT_ON|LAMP_REAR_HALF\d*)$")
LAMP_OFF = re.compile(r"^(LIGHT_OFF|LAMP_REAR_OFF\d*)$")
# the brake lamp model's switches: the winkers, by their switch or (some aero sets' and story cars' models have none above them, or a misspelt
# WNKER_R, the Hakosuka's) by the mesh's own name; a Maya namespace ("kpcg10_light_original:WINKER_L") is left off first. Shown, they were
# lamps lit all the time (issue 89: the Corolla's, the Celsior's and the Supra's aero sets)
BRAKE_HIDDEN = re.compile(r"^(WI?NKER_[LR]|MW_[LR]|winker_[lr](Shape)?)$")
# the stop lamps on the brake for some wings (bits 0..4 of the car's mask): STOP_HIGH, STOP_WING2
BRAKE_WINGS = {"STOP_HIGH": pack.BRAKE_HIGH, "STOP_WING2": pack.BRAKE_WING2}
# dress-up parts: the first of each is the stock one
PART = re.compile(r"^(MIRROR|MUFFLER|WING|BONNET|WINKER|GLASS)(\d+)$")
# the ones the dress-up changes (clCarModelData::constructBody's 0x8944dd0 by the construct
# param's mirror, wing and bonnet): every child, each a chunk group of its own
WORN = {"MIRROR": (pack.MIRROR, 2), "WING": (pack.WING, 4), "BONNET": (pack.BONNET, 4), "MUFFLER": (pack.MUFFLER, 2), "GLASS": (pack.GLASS, 3)}
# the tune's other switches: the emblem and the numbered rear lamp sets (the Celsior's)
EMBLEM = re.compile(r"^EMBLEM([12])$")
LAMP_SET = re.compile(r"^LAMP_REAR_(OFF|HALF)([12])$")


def stock(m, wings=(0, 0)):
    """wings: the brake lamp model's STOP_HIGH and STOP_WING2 masks (brake_lamp)"""
    # (the brake lamp model's meshes: its root is brakelamp_<car>, a few aero sets' backelamp_<car>)
    lamp = bool(m["path"]) and (m["path"][0] or "").lower().startswith(("brakelamp_", "backelamp_"))
    if lamp and BRAKE_HIDDEN.match((m.get("name") or "").rsplit(":", 1)[-1]):
        return False
    for name in m["path"]:
        if lamp:
            name = (name or "").rsplit(":", 1)[-1]
        p = PART.match(name)
        if p and p.group(1) in WORN and 1 <= int(p.group(2)) <= WORN[p.group(1)][1]:
            m["group"] = WORN[p.group(1)][0] + int(p.group(2)) - 1
            continue
        e = EMBLEM.match(name)
        if e:
            m["group"] = pack.EMBLEM + int(e.group(1)) - 1
            continue
        ls = LAMP_SET.match(name)
        if ls:
            m["group"] = pack.LAMPV + 2 * (int(ls.group(2)) - 1) + (ls.group(1) == "HALF")
            continue
        if name == "ROLLBAR":
            m["group"] = pack.ROLLBAR
            continue
        if HIDDEN.match(name) or (p and p.group(2) != "1"):
            return False
        if BRAKE_HIDDEN.match(name) if lamp else name in ("WINKER_L", "WINKER_R", "MW_L", "MW_R"):
            return False
        if LAMP_ON.match(name):
            m["group"] = pack.LAMP_ON
        elif LAMP_OFF.match(name):
            m["group"] = pack.LAMP_OFF
        elif name == "RUN":
            m["group"] = pack.BRAKE_RUN
        elif name == "STOP":
            m["group"] = pack.BRAKE_STOP
        elif name in BRAKE_WINGS:
            mask = wings[name == "STOP_WING2"]
            if not mask:
                return False
            m["group"] = BRAKE_WINGS[name] + mask
    if "group" not in m and lamp:
        m["group"] = pack.BRAKE_LIGHT
    if "group" not in m and "DOOR_LEFT" in m["path"]:
        m["group"] = pack.DOOR
    elif "group" not in m and "DOOR_RIGHT" in m["path"]:
        m["group"] = pack.DOOR + 1
    return True


BRAKE_LAMPS = json.load(open(os.path.join(HERE, "..", "brakelamps.json")))
CAR_IDS = {k.lower(): v for k, v in BRAKE_LAMPS["cars"].items()}


def brake_lamp(folder, body):
    """the brake lamp model's path in the arcade's data and its STOP_HIGH and STOP_WING2
    masks for the car of pack `folder` with body normal or aero_a..aero_c"""
    car = CAR_IDS.get(folder.lower())
    row = BRAKE_LAMPS["lamps"].get("%s %d" % (car, 0 if body == "normal" else " abc".index(body[-1])))
    return ("data/car/brakelamp/brakelamp_%s.igb" % row[0], (row[1], row[2])) if row else (None, (0, 0))


def placement(scale, at):
    """row-vector matrix: scale (x, y, z), then translate to `at`"""
    m = np.diag([scale[0], scale[1], scale[2], 1.0]).astype(np.float32)
    m[3, :3] = at
    return m


def corner(k, side, base=pack.WHEEL):
    """chunk group of a tyre and wheel: front (k 0) or rear, left (+x) or right; each turns on
    its own (clCarDisp::update's tyre nodes, render.c)"""
    return base + 2 * k + (0 if side > 0 else 1)


def tyres(loc, scale, base=pack.WHEEL):
    """per mesh of a tyre model: its corner from where the model puts it"""
    def fn(m):
        t = m["matrix"][3]
        k = 0 if t[2] > 0 else 1
        side = 1.0 if t[0] > 0 else -1.0
        s = scale[k]
        local = m["matrix"].copy()
        local[3, :3] = 0
        return [(local @ placement((s["scale_x"], s["scale_zy"], s["scale_zy"]), (side * loc[k][0], 0, loc[k][1])),
                 corner(k, side, base))]
    return fn


def rim_nodes(path):
    """a tyre model's TIRE_W2_FL..RR transforms (row-vector 4x4 by corner name), identity where it has none: clCarModelData::constructTire
    hangs the wheel's WHEEL_L / WHEEL_R under them, so the wheel takes their scale. tire1.igb's scale it up 1.1 in diameter, tire3.igb's
    down 0.9, to the tyre's rim size (tire2.igb, which fits the wheels as modelled, has none); without it the wheel sat inside tire1's
    bead with a black ring round it and stood out of tire3's (issue 156: the Aristo's and the Celsior's dress-up tyre is tire1)"""
    f = pack.scene.IGB(path)
    out = {c: np.eye(4, dtype=np.float32) for c in ("FL", "FR", "RL", "RR")}
    for n in f.of_type("igTransform"):
        name = f.string(n[2]) if n[2] is not None else ""
        if name.startswith("TIRE_W2_") and name[8:] in out and n[8] is not None:
            out[name[8:]] = np.frombuffer(n[8].raw, dtype="<f4").reshape(4, 4).copy()
    return out


def rim_corner(k, side):
    """rim_nodes' key of front (k 0) or rear, left (+x) or right"""
    return ("F" if k == 0 else "R") + ("L" if side > 0 else "R")


def wheels(loc, scale, own, base=pack.WHEEL, rim=None):
    """WHEEL_L on the left (+x) hubs, WHEEL_R on the right; rim: the tyre model's rim_nodes, which the wheel hangs under"""
    def fn(m):
        side = 1.0 if any(n.endswith("_L") for n in m["path"]) else -1.0
        out = []
        for k in (0, 1):
            s = scale[k]
            sc = (s["scale_x"] * own[0], s["scale_zy"] * own[1], s["scale_zy"] * own[2])
            w = rim[rim_corner(k, side)] if rim else np.eye(4, dtype=np.float32)
            out.append((m["matrix"] @ w @ placement(sc, (side * loc[k][0], 0, loc[k][1])), corner(k, side, base)))
        return out
    return fn


def custom_tyres(car, body):
    """a dress-up wheel's tyre places and scales (car_common.lua TireLocationGet with hwhel 1,
    TireScaleGet with hinc 1; each falls back to the stock one)"""
    ts = car["TireStatus"]
    loc = (car.get("CustomTireLocation") or {}).get(body) or car["TireLocation"][body]
    scale = ts["scale"][1] if len(ts["scale"]) > 1 else ts["scale"][0]
    return loc, scale


# a car's tyre and wheel again per corner with each of the wheel's models: WHEEL_MID + corner the detailed one the menus' cars wear,
# WHEEL_LOW + corner the race's (render.h WPK_WHEEL_MID, WPK_WHEEL_LOW; here, not in pack.py, so that only this step's data changes)
WHEEL_MID = 0x184
WHEEL_LOW = 0x188
# the wheel's models: (igb_files index, chunk group base): the menus' detailed one and the race's (constructTire's WheelIGBGet index 2 and 1)
WHEEL_MODELS = ((-1, WHEEL_MID), (1, WHEEL_LOW))


def pack_wheel(root, wheel, tex_set, out):
    """a dress-up wheel, at the hub with its own scale: the menus' model with WHEEL_L in WHEEL_MID, WHEEL_R in + 1, the race's in
    WHEEL_LOW and + 1 (each model with its own textures of the set: WheelBaseTextureGet / WheelTextureGet by the same index)"""
    own = np.diag([wheel.get("scale_x", 1.0), wheel.get("scale_y", 1.0), wheel.get("scale_z", 1.0), 1.0]).astype(np.float32)
    swaps = {}
    sets = wheel.get("texture") or []
    side = lambda m: 0 if any(n.endswith("_L") for n in m["path"]) else 1
    places = []
    for i, base in WHEEL_MODELS:
        if len(wheel["igb_files"]) < 2 and base == WHEEL_LOW:
            continue
        if tex_set < len(sets):
            swaps[wheel["base_textures"][i].rsplit(".", 1)[0]] = f"{root}/{sets[tex_set][i]}"
        places.append((f"{root}/{wheel['igb_files'][i]}", lambda m, base=base: [(m["matrix"] @ own, base + side(m))]))
    textures, order, meshes, _ = pack.collect([], None, (MAX_TEX,) * 3, places, swaps, lit=True,
                                              opaque=lambda m: True)
    short = {n: n.replace("\\", "/").rsplit("/", 1)[-1] for n in order}
    textures = {short.get(n, n): t for n, t in textures.items()}
    order = [short[n] for n in order]
    meshes = [(g, short.get(n, n), fl, v, t, mat and (mat[0], short.get(mat[1], mat[1]), short.get(mat[2], mat[2]), mat[3]))
              for g, n, fl, v, t, mat in meshes]
    pack.write(out, textures, order, pack.split_by_chunk(meshes, 0), 0, lit=True)
    print("  %s: %d meshes, %d textures" % (os.path.basename(out), len(meshes), len(order)))


def pack_menu_wheel(root, name, out):
    """the GET screen's wheel (data/menu3d/wheel/<name>.igb) as it is, in chunk 0"""
    places = [(f"{root}/data/menu3d/wheel/{name}.igb", lambda m: [(m["matrix"], 0)])]
    pack.scene.NORMALS_1_1 = True  # its normals are in the old vertex format's block 1
    try:
        textures, order, meshes, _ = pack.collect([], None, (MAX_TEX,) * 3, places, None, lit=True,
                                                  opaque=lambda m: True)
    finally:
        pack.scene.NORMALS_1_1 = False
    short = {n: n.replace("\\", "/").rsplit("/", 1)[-1] for n in order}
    textures = {short.get(n, n): t for n, t in textures.items()}
    order = [short[n] for n in order]
    meshes = [(g, short.get(n, n), fl, v, t, mat and (mat[0], short.get(mat[1], mat[1]), short.get(mat[2], mat[2]), mat[3]))
              for g, n, fl, v, t, mat in meshes]
    pack.write(out, textures, order, pack.split_by_chunk(meshes, 0), 0, lit=True)
    print("  %s: %d meshes, %d textures" % (os.path.basename(out), len(meshes), len(order)))


def wheel_table(root):
    """src/carwheel.h: by CARDB_PACKS and body, the dress-up wheel's places and scales"""
    src = open(f"{HERE}/../../src/cardb.h").read()
    body_src = src.split("CARDB_PACKS[", 1)[1].split("};", 1)[0]
    packs = re.findall(r'"([^"]+)"', body_src)
    out = ["/* Generated by tools/stage/pack_cars.py --wheel-table from the cars' car.lua: do not edit. */",
           "#ifndef CARWHEEL_H", "#define CARWHEEL_H", "",
           "/* by CARDB_PACKS and body (normal, aero A, B, C): a dress-up wheel's hub, front and rear",
           " * (the left one's x and z: CustomTireLocation), and its scale across and in diameter",
           " * (TireStatus.scale[2]'s scale_x, scale_zy, times the scale of its tyre model's TIRE_W2 node, which the wheel hangs under:",
           " * pack_cars.py rim_nodes) */",
           "static const float CARWHEEL[%d][4][2][4] = {" % len(packs)]
    for folder in packs:
        out.append("  { /* %s */" % folder)
        if not os.path.isfile(f"{root}/data/car/{folder}/car.lua"):  # the export build ships some cars' folders empty
            print(f"warning: no car data for {folder}: no dress-up wheel places")
            out += ["    { { 0.0f, 0.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 1.0f, 1.0f } },"] * 4 + ["  },"]
            continue
        car = lualite.load(f"{root}/data/car/{folder}/car.lua")
        ts = car["TireStatus"]
        rim = rim_nodes(f"{root}/{ts['file'][1] if len(ts['file']) > 1 else ts['file'][0]}")  # (the dress-up wheel's tyre: TireFileGet(1))
        for c, w in rim.items():  # (the renderer scales the wheel across and in diameter alone: wpk_draw_wheels)
            if abs(w[1, 1] - w[2, 2]) > 1e-4 or np.abs(w - np.diag(np.diag(w))).max() > 1e-4:
                print(f"warning: {folder}'s TIRE_W2_{c} is not a scale in diameter: taken as one", w.tolist())
        for body in ("normal", "aero_a", "aero_b", "aero_c"):
            b = body if body in car["TireLocation"] else "normal"
            loc, scale = custom_tyres(car, b)
            f = lambda v: repr(round(float(v), 6)) + "f"  # 1.0f, not 1f
            w = [rim[rim_corner(k, 1.0)] for k in (0, 1)]
            out.append("    { " + ", ".join("{ %s, %s, %s, %s }" % tuple(map(f, (loc[k][0], loc[k][1], scale[k]["scale_x"] * w[k][0, 0],
                                                                                  scale[k]["scale_zy"] * w[k][1, 1])))
                                         for k in (0, 1)) + " },")
        out.append("  },")
    out += ["};", "", "#endif", ""]
    open(f"{HERE}/../../src/carwheel.h", "w").write("\n".join(out))


def gull_table(root):
    """src/gulldb.h: by CARDB_PACKS and body (normal, aero A), the gull body's doors (gull_body): each door's pivot and its 60 rotation keys
    (x, y, z, w, one every 1/60 s from 0 to 0.983 s: igTransformSequence1_5's, slot 10 of DOOR_LEFT / DOOR_RIGHT)"""
    src = open(f"{HERE}/../../src/cardb.h").read()
    packs = re.findall(r'"([^"]+)"', src.split("CARDB_PACKS[", 1)[1].split("};", 1)[0])
    rows = []
    for k, folder in enumerate(packs):
        lua = f"{root}/data/car/{folder}/car.lua"
        if not os.path.isfile(lua):
            continue
        car = lualite.load(lua)
        for b, body in enumerate(("normal", "aero_a")):
            g = gull_body(car, body)
            if not g or not os.path.isfile(f"{root}/{g}"):
                continue
            f = pack.scene.IGB(f"{root}/{g}")
            doors = {}
            for o in f.of_type("igTransform"):
                name = f.string(o[2]) if o[2] is not None else ""
                sq = f.ref(o[10]) if o[10] is not None else None
                if name not in pack.scene.DOOR_NODES or sq is None or not sq.type.startswith("igTransformSequence"):
                    continue
                rot = f.ref(sq[3])
                n, mem = rot[2].i32, f.ref(rot[4]).mem
                keys = [struct.unpack_from("<4f", mem, 16 * i) for i in range(n)]
                pivot = np.frombuffer(o[8].raw, "<f4").reshape(4, 4)[3, :3]
                doors[name] = (pivot, keys)
            if len(doors) != 2 or any(len(d[1]) != 60 for d in doors.values()):
                print(f"warning: {g}: not two doors of 60 keys: no gull wing doors")
                continue
            rows.append((k, b, folder, [doors["DOOR_LEFT"], doors["DOOR_RIGHT"]]))
    f6 = lambda v: repr(round(float(v), 6)) + "f"
    out = ["/* Generated by tools/stage/pack_cars.py --wheel-table from the gem cars' gullanm_body.igb: do not edit. */",
           "#ifndef GULLDB_H", "#define GULLDB_H", "",
           "#define GULL_KEYS 60 /* one every 1/60 s from 0 (shut) */",
           "/* by pack (CARDB_PACKS) and body (0 normal, 1 aero A): the menu body's two doors (left, right): the pivot, and the turn about it (x, y, z, w) */",
           "typedef struct { short pack, body; float pivot[2][3]; float key[2][GULL_KEYS][4]; } gull_doors;",
           "static const gull_doors GULLDB[] = {"]
    for k, b, folder, doors in rows:
        out.append("  { %d, %d, /* %s */" % (k, b, folder))
        out.append("    { " + ", ".join("{ %s }" % ", ".join(map(f6, d[0])) for d in doors) + " },")
        out.append("    {")
        for d in doors:
            out.append("      {")
            for q in d[1]:
                out.append("        { %s }," % ", ".join(map(f6, q)))
            out.append("      },")
        out.append("    } },")
    if not rows:
        out.append("  { -1, -1, { { 0 } }, { { { 0 } } } }, /* (none: no gem car in this build) */")
    out += ["};", "#define GULLDB_N %d" % len(rows), "", "#endif", ""]
    open(f"{HERE}/../../src/gulldb.h", "w").write("\n".join(out))


def read_textures(path):
    """a pack's textures, name -> (w, h, fmt, bytes) as pack.write took them"""
    if not os.path.exists(path):
        return {}
    data = open(path, "rb").read()
    n_tex, tex_off = struct.unpack_from("<I", data, 4)[0], struct.unpack_from("<I", data, 20)[0]
    out = {}
    for i in range(n_tex):
        name, w, h, fmt, off, size = struct.unpack_from("<48sHHIII", data, tex_off + 64 * i)
        out[name.split(b"\0")[0].decode("latin1")] = (w, h, fmt, data[off:off + size])
    return out


# the car programs kept as Cg source read too (scene.py CG_CARS): the gem cars' menu bodies, the GET screen's wheels (data/menu3d/wheel) and two
# dress-up wheels' menu models (changewheel enk_wrc, yok_sad2) keep theirs so, and had no reflections without it
pack.scene.CG_CARS = True


def gull_body(car, body):
    """the gem cars' menu body (car.lua's BodyMenuIGB: gullanm_body.igb, its doors animated), or None: car_common.lua BodyIGBGet gives it to
    every menu car (clCarModelData::constructBody's hmode 1, modes other than 0 and 3), BodyIGB to the race's"""
    m = (car.get("BodyMenuIGB") or {}).get(body)
    return m if isinstance(m, str) and "gullanm" in m else None


def pack_car(root, folder, npaint, wheel_list, out, kind="car", body="normal", gull=False):
    """body: normal, or the dress-up aero set aero_a, aero_b, aero_c (car.lua's keys); gull: the gem cars' menu body (gull_body), its doors in
    pack.DOOR and + 1, its textures the stock pack's where they are the same"""
    if not os.path.isfile(f"{root}/data/{kind}/{folder}/car.lua"):  # the export build ships some cars' folders empty
        print(folder, "has no car data in this dump: not packed")
        return
    car = lualite.load(f"{root}/data/{kind}/{folder}/car.lua")
    if body not in car["BodyIGB"]:
        print(folder, "has no", body, "(the gem cars only have aero A)")
        return
    path = lambda p: f"{root}/{p}"
    ts = car["TireStatus"]
    loc = car["TireLocation"][body]
    scale = ts["scale"][0]
    wheel = next((w for w in wheel_list if w.get("name") == ts.get("wheel_name")), None)
    if wheel and wheel.get("igb_files"):
        # the tyre with each of the wheel's models, a corner's tyre and wheel in one chunk (they turn about its centre)
        own = (wheel.get("scale_x", 1.0), wheel.get("scale_y", 1.0), wheel.get("scale_z", 1.0))
        places = []
        for i, base in WHEEL_MODELS:
            if len(wheel["igb_files"]) < 2 and base == WHEEL_LOW:
                continue
            places += [(path(ts["file"][0]), tyres(loc, scale, base)),
                       (path(wheel["igb_files"][i]), wheels(loc, scale, own, base, rim_nodes(path(ts["file"][0]))))]
    else:  # (the story's characters' cars: their wheels are in the tyre model, the same in the menus and the race)
        print(folder, "no wheel", ts.get("wheel_name"))
        places = [(path(ts["file"][0]), tyres(loc, scale))]
    if kind == "car":
        # a dress-up wheel's tyres: TireFileGet(1), the list's second (constructTire asks for it when the wheel is not the car's own)
        cloc, cscale = custom_tyres(car, body)
        places.append((path(ts["file"][1] if len(ts["file"]) > 1 else ts["file"][0]), tyres(cloc, cscale, pack.CTIRE)))
    # some car.lua end a table with an empty "-- ダミー" aero_c that overrides the real one:
    # the stock body's textures and paints then
    tex = lambda t: car[t][body] if car[t].get(body) else car[t]["normal"]
    base = {k: v.rsplit(".", 1)[0] for k, v in tex("BaseTexture").items() if v}
    paints = tex("BodyColorTexture")[:npaint]
    # the special colours (BodyCustomColorTexture, ten of them): paints npaint .. npaint + 9 (cardb.h cardb_custom.paint)
    paints = paints + (list(tex("BodyCustomColorTexture"))[:10] if "BodyCustomColorTexture" in car else [])
    swaps = {base[k]: path(paints[0][k]) for k in base if paints[0].get(k)}
    models = [(0, path(gull_body(car, body) if gull else car["BodyIGB"][body]))]
    # the black name plate (NumberPlateIGB: the car's name on the bumpers, in the car's space), drawn by the menus that show it alone
    plate = car.get("NumberPlateIGB")
    if isinstance(plate, str) and os.path.exists(path(plate)):
        models.append((PLATE, path(plate)))
    lamp, wings = brake_lamp(folder, body)
    if lamp and os.path.exists(path(lamp)):
        models.append((0, path(lamp)))
    else:
        print(folder, "no brake lamp model", lamp)
    textures, order, meshes, _ = pack.collect(models, None, (MAX_TEX,) * 3,
                                              places, swaps, keep=lambda m: stock(m, wings), lit=True,
                                              opaque=lambda m: any(n.startswith("WHEEL_") for n in m["path"]))
    # name the textures as car.lua does, so the paint names fit the 47 characters a pack keeps
    short = {n: n.replace("\\", "/").rsplit("/", 1)[-1] for n in order}
    textures = {short.get(n, n): t for n, t in textures.items()}
    order = [short[n] for n in order]
    meshes = [(g, short.get(n, n), fl, v, t, mat and (mat[0], short.get(mat[1], mat[1]), short.get(mat[2], mat[2]), mat[3]))
              for g, n, fl, v, t, mat in meshes]
    by_key = {pack.tex_key(n): n for n in order}
    extra = 0
    for i, p in enumerate(paints[1:], 1):
        for k, key in base.items():
            if not p.get(k) or p.get(k) == paints[0].get(k) or key not in by_key or not os.path.exists(path(p[k])):
                continue
            name = "p%d:%s" % (i, by_key[key])
            textures[name] = pack.encode16(pack.load_image_file(path(p[k])), MAX_TEX)
            order.append(name)
            extra += 1
    missing = [key for key in base.values() if key not in by_key]
    if missing:
        print(folder, "body has no texture", missing)
    if car.get("ShadowIGB", {}).get(body):
        meshes += pack.shadow_meshes(path(car["ShadowIGB"][body]), lit=True)
    else:
        print(folder, "no shadow")
    if body != "normal" or gull:
        # an aero set's pack (and a gull body's) keeps only the textures the stock pack does not have: the rest
        # it borrows from that pack in the game (size 0 here; render.c wpk_share)
        stock_tex = read_textures(os.path.join(os.path.dirname(out), f"{folder}.wpk"))
        shared = [n for n in order if stock_tex.get(n) == textures[n]]
        for n in shared:
            w, h, fmt, _ = textures[n]
            textures[n] = (w, h, fmt, b"")
        print("  %s: %d of %d textures from the stock pack" % (folder, len(shared), len(order)))
    # one chunk: in chunks of any size the car would be cut at x = 0 and z = 0, four times the draws
    pack.write(out, textures, order, pack.split_by_chunk(meshes, 0), 0, lit=True)
    print("  %s: %d paints, %d extra paint textures" % (folder, len(paints), extra))


def main():
    root = sys.argv[1]
    if sys.argv[2:3] == ["--wheel-table"]:
        wheel_table(root)
        gull_table(root)
        return
    out_dir = sys.argv[2]
    want = sys.argv[3:]
    wheel_list = lualite.load(f"{root}/data/wheel_list.lua", {"AbsPath": "data/"})["WheelList"]
    os.makedirs(out_dir, exist_ok=True)
    sys.path.insert(0, os.path.join(HERE, ".."))
    import par  # (the cars side by side: tools/par.py)
    if want[:1] == ["--wheels"]:
        src = open(f"{HERE}/../../src/dressdb.h").read()
        for _, tex_set, name, menu3d in re.findall(r'^  \{ (\d+), (\d+), "([^"]+)", "([^"]+)" \},$', src, re.M):
            wheel = next(w for w in wheel_list if w.get("name") == name)
            pack_wheel(root, wheel, int(tex_set), f"{out_dir}/{name}_{tex_set}.wpk")
            pack_menu_wheel(root, menu3d, f"{out_dir}/{menu3d}.wpk")
        return
    if want[:1] == ["--chara"]:
        src = open(f"{HERE}/../../src/rivaldb.h").read()
        folders = re.findall(r'^  "([^"]+)",$', src.split("RIVALDB_CHARA[", 1)[1], re.M)
        jobs = []
        for folder in folders:
            if want[1:] and folder not in want[1:]:
                continue
            jobs.append((root, folder, 1, wheel_list, f"{out_dir}/{folder}.wpk", "characar"))
        # the 10-in-a-row's characters with no story pack (src/tendb.h's chara -1: Yuuji's white R33, issue 108), named in lower case
        # (src/app.c pack_name): their own car, not the car select's model of their type
        ten = open(f"{HERE}/../../src/tendb.h").read()
        have = {f.lower(): f for f in os.listdir(f"{root}/data/characar")}
        for name in re.findall(r'^  \{ \d+, \d+, "CHARA_([A-Z0-9_]+)", -1 \},$', ten, re.M):
            folder = have.get(name.lower())
            if not folder or (want[1:] and folder not in want[1:]):
                continue
            jobs.append((root, folder, 1, wheel_list, f"{out_dir}/{name.lower()}.wpk", "characar"))
        par.run(pack_car, jobs)
        return
    body = "normal"
    if want[:1] == ["--aero"]:
        body, want = "aero_" + want[1].lower(), want[2:]
    db = json.load(open(f"{HERE}/../cars.json"))
    jobs, gulls = [], []
    for folder, npaint in db["packs"].items():
        if want and folder not in want:
            continue
        name = folder if body == "normal" else f"{folder}_aero{body[-1].upper()}"
        jobs.append((root, folder, npaint, wheel_list, f"{out_dir}/{name}.wpk", "car", body))
        lua = f"{root}/data/car/{folder}/car.lua"
        if os.path.isfile(lua) and gull_body(lualite.load(lua), body):
            gulls.append((root, folder, npaint, wheel_list, f"{out_dir}/{name}_gull.wpk", "car", body, True))
    par.run(pack_car, jobs)
    par.run(pack_car, gulls)  # (after: a gull body shares the stock pack's textures)


if __name__ == "__main__":
    main()
