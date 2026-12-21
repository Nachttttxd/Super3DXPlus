#!/usr/bin/env python3
"""The Super3DX+ online services server, for anyone to host: Python 3.8+ and nothing else.

The same calls as the Cloudflare Worker in ../server (the game can't tell them apart): ghost battle (ghosts, crowns, re-matches), time attack
rankings, the server browser, hole punching, a relay through your own TURN server, and the admin page. Its tables are the Worker's (schema.sql,
SQLite); the runs are files under the data folder.

    python s3dx_server.py                 (config.json beside this file; made on the first start)
    python s3dx_server.py --config my.json

Put it behind a proxy with HTTPS (Caddy, nginx) for a public server: card tokens and admin keys go over the connection. See README.md.
"""

import argparse
import base64
import hashlib
import hmac
import json
import math
import os
import random
import re
import secrets
import smtplib
import sqlite3
import struct
import sys
import threading
import time
import unicodedata
import urllib.request
import zlib
from email.message import EmailMessage
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

HERE = os.path.dirname(os.path.abspath(__file__))
VERSION = "0.1 (skeleton)"
UPDATE_URL = "https://github.com/smolderyguest/Super3DXPlus/releases/latest"

API = 1
AREAS = 8
COURSES = 16
LEVELS = 9
SAMPLE = 48
RATE_PER_MIN = 120
RUN_MAX = 4 << 20
ZRUN_MAX = 2 << 20
CHALLENGE_DAYS = 30
CHALLENGE_KEEP = 10
TA_FLAG = 0.03
LOBBY_TTL = 90
VS_BUILD_NOW = 182
HOST_FRESH = 30
JOIN_KEEP = 60

DEFAULTS = {
    "punch_on": "1",
    "relay_on": "0",
    "relay_card_day": "8",
    "relay_hour_max": "60",
    "relay_ttl": "10800",
    "poll_s": "2",
    "panic": "0",
    "req_warn": "",
    "min_build": "180",
    # (the Worker's relay_cap_gb / relay_warn_gb: a self-hosted relay's traffic is the host's own, not watched here)
    "relay_cap_gb": "0",
    "relay_warn_gb": "",
    # each service's own switch, and the game's pace (as the Worker's, server/src/relay.js)
    "vs_on": "1",
    "ghosts_on": "1",
    "ta_on": "1",
    "list_s": "30",
    "refresh_s": "5",
    "lobby_s": "30",
    "link_s": "20",
    "crown_decay_days": "15",  # (crown_hours)
}
SERVICE_KEY = {"versus": "vs_on", "ghosts": "ghosts_on", "ta": "ta_on"}
GHOST_CALLS = {"/api/ghost", "/api/ghosts", "/api/run", "/api/race", "/api/top", "/api/history", "/api/rematch", "/api/challenge", "/api/met", "/api/name",
               "/api/player", "/api/searched"}


def service_of(p):
    if p == "/api/lobbies" or p.startswith("/api/lobby") or p.startswith("/api/punch/") or p == "/api/relay":
        return "versus"
    if p == "/api/ta" or p.startswith("/api/ta/"):
        return "ta"
    return "ghosts" if p in GHOST_CALLS else ""


def service_on(s, service):
    return not service or s.get(SERVICE_KEY[service]) != "0"


def pace(s):
    def c(k, lo, hi, d):
        try:
            v = float(s.get(k))
        except (TypeError, ValueError):
            return d
        return int(min(hi, max(lo, round(v)))) if math.isfinite(v) else d
    lst = c("list_s", 0, 600, 30)
    return {"list_s": 10 if 0 < lst < 10 else lst, "refresh_s": c("refresh_s", 2, 120, 5), "lobby_s": c("lobby_s", 20, 80, 30), "link_s": c("link_s", 10, 600, 20)}

HEX64 = re.compile(r"^[0-9a-f]{64}$")


# ---------------------------------------------------------------- answers


def crown_hours(c, s, now):
    """The hours a crown counts as held, sent to the game for its crown ghost (the arcade's weakens from 48 h held to 288 h): from crown_decay_days
    on (the 48 h start moved there; "off": never on its own), plus the hours the owner added. As the Worker's crownHours."""
    held = max(0, (now - int(c["since"])) // 3600)
    v = str(s.get("crown_decay_days", "15"))
    auto = 0
    if v != "off":
        try:
            d = float(v)
        except ValueError:
            d = -1
        if d >= 0 and held > d * 24:
            auto = int(held - d * 24 + 48)
    keys = c.keys() if hasattr(c, "keys") else c
    return min(100000, auto + int((c["decay"] if "decay" in keys else 0) or 0))

class Answer(Exception):
    """An answer made early (an error, mostly): raised, then sent."""

    def __init__(self, status, body, ctype="application/json", headers=None, delay=0.0):
        super().__init__(status)
        self.status, self.body, self.ctype, self.headers, self.delay = status, body, ctype, headers or {}, delay


def json_answer(v, status=200, headers=None):
    return Answer(status, json.dumps(v, separators=(",", ":")).encode(), "application/json", headers)


def fail(status, why, **extra):
    raise json_answer(dict({"error": why}, **extra), status)


def ok(v, status=200, headers=None):
    raise json_answer(v, status, headers)


def now():
    return int(time.time())


def sha256hex(s):
    return hashlib.sha256(s.encode()).hexdigest()


def num_int(v, lo, hi, what):
    """A whole number in range, as JavaScript's Number.isInteger takes it (5.0 is 5; true is not a number)."""
    if isinstance(v, bool) or not isinstance(v, (int, float)):
        fail(400, "bad " + what)
    if isinstance(v, float):
        if not math.isfinite(v) or not v.is_integer():
            fail(400, "bad " + what)
        v = int(v)
    if v < lo or v > hi:
        fail(400, "bad " + what)
    return v


def q_int(q, k):
    """A query parameter as a number (NaN when it is missing or not one: num_int then refuses it)."""
    s = (q.get(k) or [""])[0]
    try:
        return float(s) if s.strip() != "" else float("nan")
    except ValueError:
        return float("nan")


def q_str(q, k):
    return (q.get(k) or [""])[0]


# ---------------------------------------------------------------- names (../server/src/names.js)

NAMEDB = ""
WORDS = ["fuck", "fuk", "fck", "cunt", "nigg", "nigr", "niga", "fag", "rape", "nazi", "hitlr", "hitle", "kike", "spic", "chink", "whore", "slut", "cock",
         "dick", "penis", "pussy", "porn", "retar", "tits", "anal", "cum", "jizz", "kkk", "1488", "sieg", "heil"]
LOOK = {"0": "o", "1": "i", "3": "e", "4": "a", "5": "s", "7": "t", "8": "b", "@": "a", "$": "s", "!": "i"}


def name_text(name):
    n = [int(x) for x in name.split(",")] if isinstance(name, str) else name
    s = "".join(NAMEDB[v] for v in n if 0 <= v < len(NAMEDB))
    return re.sub(r"[\u3000 ]+$", "", s)


def fold(text):
    out = []
    for ch in unicodedata.normalize("NFKC", text).lower():
        if "a" <= ch <= "z":
            out.append(ch)
        elif ch in LOOK:
            out.append(LOOK[ch])
        elif "0" <= ch <= "9":
            out.append(ch)
    return "".join(out)


def rude(text):
    f = fold(text)
    raw = re.sub(r"[^a-z0-9]", "", unicodedata.normalize("NFKC", text).lower())
    return any(w in f or w in raw for w in WORDS)


def check_name(n):
    if not isinstance(n, list) or len(n) != 5 or not all(isinstance(v, int) and not isinstance(v, bool) and -1 <= v < 1024 for v in n):
        fail(400, "bad name")
    return ",".join(str(v) for v in n)


# ---------------------------------------------------------------- runs (src/car.c car_run_ok, samples_ok)

SAMPLE_LIM = [2e9, 1e6, 1e6, 1e6, 1e3, 1e8, 1e8]
SAMPLE_OFF = [0, 4, 8, 12, 32, 36, 40]


def run_samples(run):
    """A run as the game records it: its sample count, or 0 if it is not one the game can race safely."""
    if len(run) < 28:
        return 0
    magic, areas = struct.unpack_from("<II", run, 0)
    if magic != 0x70426A or areas < 1 or areas > 64 or len(run) < 28 + 4 * areas:
        return 0
    area_ids = struct.unpack_from("<%dI" % areas, run, 8)
    if any(a >= 74 for a in area_ids):
        return 0
    step, n = struct.unpack_from("<II", run, 16 + 4 * areas)
    if step < 1 or step > 60:
        return 0
    if n < 2 or n > 12000 or len(run) != 28 + 4 * areas + SAMPLE * n:
        return 0
    if (sum(run[:-4]) & 0xFFFFFFFF) != struct.unpack_from("<I", run, len(run) - 4)[0]:
        return 0
    return n if samples_ok(run, 24 + 4 * areas, n, set(area_ids), step) else 0


SPEED_MAX, AVG_MAX, OFF_ROAD = 125000, 95000, 25000  # (mm/s: 450 km/h a sample, 342 km/h on average, odometer against speed; see the Worker's index.js)


def plausible(odo, spd, step):
    """A run a car could drive: no sample over SPEED_MAX, no jump faster than it, the odometer keeping to the speed, the average under AVG_MAX"""
    dt = step / 60.0
    ahead, off = 0.0, 0
    for i in range(len(odo)):
        if abs(spd[i]) > SPEED_MAX:
            return False
        if i:
            d = odo[i] - odo[i - 1]
            if abs(d) > SPEED_MAX * dt:
                return False
            if d > 0:
                ahead += d
            if abs(d / dt - spd[i]) > OFF_ROAD:
                off += 1
    return ahead / (len(odo) * dt) <= AVG_MAX and off <= len(odo) * 0.05


def samples_ok(run, at, n, want, step):
    raw = run[at:at + SAMPLE * n]
    d = bytearray(len(raw))
    acc = 0
    for i, b in enumerate(raw):
        acc = (acc + b) & 0xFF
        d[i] = acc
    # column-major: byte j of sample i at j*n + i; a sample's bytes are d[i::n]
    odo, spd = [0.0] * n, [0.0] * n
    for i in range(n):
        s = bytes(d[i::n])
        for k in range(7):
            f = struct.unpack_from("<f", s, SAMPLE_OFF[k])[0]
            if not (-SAMPLE_LIM[k] < f < SAMPLE_LIM[k]):  # (NaN fails both)
                return False
        x18 = struct.unpack_from("<i", s, 0x18)[0]
        area = struct.unpack_from("<I", s, 0x1C)[0]
        typ = struct.unpack_from("<h", s, 0x2E)[0]
        if x18 < 0 or x18 > 16 or typ < 0 or typ > 255 or area not in want:
            return False
        odo[i] = struct.unpack_from("<f", s, 0)[0]
        spd[i] = struct.unpack_from("<f", s, 12)[0]
    return plausible(odo, spd, step)


def inflate(z, limit):
    d = zlib.decompressobj()
    try:
        out = d.decompress(z, limit + 1)
    except zlib.error:
        fail(400, "run damaged")
    if len(out) > limit or d.unconsumed_tail:
        fail(400, "run too long")
    return out


def check_run(z, g, ms):
    """The run sent with a race or a time: whole, the game's, and as long as the race's time (20 samples a second)."""
    run_len = num_int(g.get("run_len"), 28, RUN_MAX, "run length")
    run_sum = num_int(g.get("run_sum"), 0, 0xFFFFFFFF, "run checksum")
    run = inflate(z, RUN_MAX)
    if len(run) != run_len or (zlib.crc32(run) & 0xFFFFFFFF) != run_sum:
        fail(400, "run damaged")
    samples = run_samples(run)
    want = ms / 1000 * 20
    if not samples:
        fail(400, "not a run")
    if samples < want * 0.9 - 20 or samples > want * 1.1 + 100:
        fail(400, "run does not match its time")
    return run_len, run_sum


GHOST_FIELDS = {
    "ramp": (0, 21), "route": (0, 255), "title": (-1, 32767), "cls": (0, 46), "maker": (0, 63), "car": (0, 63), "color": (0, 63),
    "ccolor": (0, 255), "vinyl": (0, 255), "bonnet": (0, 255), "wing": (0, 255), "aero": (0, 255), "mirror": (0, 255), "wheel": (0, 255), "neon": (0, 255),
    "power": (0, 255), "handling": (0, 255), "dress": (0, 255), "wins": (0, 10 ** 9), "odo": (0, 10 ** 9), "cool_wild": (0, 255), "smooth_rough": (0, 255),
}


# the start ramps (src/ghostdb.h GHOSTDB_RAMP, by the game's ramp number): each one's area and its routes. A ghost's ramp must be one of its
# area's and its route one of the ramp's: the game that races it starts it there
RAMPS = [(0, 11), (0, 18), (0, 13), (0, 10), (1, 12), (1, 9), (2, 9), (2, 3), (2, 1), (2, 10), (3, 14), (3, 9), (3, 13), (3, 1), (5, 59), (6, 1), (6, 1), (4, 1),
         (7, 1), (7, 1), (7, 1), (7, 1)]


def ramp_ok(info, area):
    r = RAMPS[info["ramp"]] if 0 <= info["ramp"] < len(RAMPS) else None
    if not r or r[0] != area or info["route"] >= r[1]:
        fail(400, "bad ramp")


def ghost_info(g):
    info = {"name": [int(x) for x in check_name(g.get("name")).split(",")]}
    for k, (lo, hi) in GHOST_FIELDS.items():
        v = g.get(k)
        info[k] = num_int(0 if v is None else v, lo, hi, k)
    return info


def ghost_level(tune):
    top = [5, 12, 19, 24, 29, 30, 31, 32, 127]
    lv = 0
    while lv < LEVELS - 1 and tune > top[lv]:
        lv += 1
    return lv


def ghost_row(r):
    out = {"card": r["card"], "area": r["area"], "level": r["level"]}
    out.update(json.loads(r["info"]))
    out.update({"run_len": r["run_len"], "run_sum": r["run_sum"], "ms": r["ms"], "when": r["at"]})
    return out


def split_body(b):
    cut = b.find(b"\0")
    if cut < 0:
        return None, None
    try:
        g = json.loads(b[:cut].decode())
    except (ValueError, UnicodeDecodeError):
        fail(400, "bad JSON")
    if not isinstance(g, dict):
        fail(400, "bad JSON")
    return g, b[cut + 1:]


# ---------------------------------------------------------------- the server

class Server:
    def __init__(self, cfg):
        self.cfg = cfg
        self.name = cfg.get("name") or "Super3DX+ server"
        self.data = data_dir(cfg)
        os.makedirs(self.data, exist_ok=True)
        self.db = sqlite3.connect(os.path.join(self.data, "super3dx.db"), check_same_thread=False, isolation_level=None)
        self.db.row_factory = sqlite3.Row
        self.db.execute("PRAGMA journal_mode=WAL")
        self.db.execute("PRAGMA synchronous=NORMAL")
        with open(os.path.join(HERE, "schema.sql"), encoding="utf-8") as f:
            self.db.executescript(f.read())
        for table, col, kind in (("lobbies", "lat", "REAL"), ("lobbies", "lon", "REAL"), ("punch_hosts", "pub", "TEXT"), ("punch_hosts", "lan", "TEXT"),
                                 ("crowns", "decay", "INTEGER NOT NULL DEFAULT 0")):
            if col not in [r[1] for r in self.db.execute("PRAGMA table_info(%s)" % table)]:  # (a database from an older version)
                self.db.execute("ALTER TABLE %s ADD COLUMN %s %s" % (table, col, kind))
        self.lock = threading.RLock()
        self.gate = {"at": 0.0, "panic": False, "min_build": 0, "s": dict(DEFAULTS)}
        self.ta_cache = None  # (time, bytes)
        self.admin_hits = {}  # tag -> [minute, n]
        self.day = [time.strftime("%Y-%m-%d", time.gmtime()), 0, 0]  # requests and errors today (UTC)

    # -- the database (one connection; every request holds the lock while it uses it)
    def one(self, sql, *a):
        r = self.db.execute(sql, a).fetchall()  # (all of it: a RETURNING statement is done only when read to its end)
        return dict(r[0]) if r else None

    def all(self, sql, *a):
        return [dict(r) for r in self.db.execute(sql, a).fetchall()]

    def run(self, sql, *a):
        return self.db.execute(sql, a).rowcount

    def settings(self):
        s = dict(DEFAULTS)
        for r in self.all("SELECT k, v FROM settings"):
            s[r["k"]] = r["v"]
        return s

    def set_setting(self, k, v):
        self.run("INSERT INTO settings (k, v) VALUES (?1, ?2) ON CONFLICT (k) DO UPDATE SET v = ?2", k, str(v))

    def gate_now(self):
        t = time.time()
        if t - self.gate["at"] > 30:
            s = self.settings()
            self.gate = {"at": t, "panic": bool(self.cfg.get("panic")) or s.get("panic") == "1", "min_build": int(float(s.get("min_build") or 0)), "s": s}
        return self.gate

    # -- the runs, as files: runs/<card>/<area>, ta/<card>/<course>/<maker>-<car>
    def _path(self, key):
        parts = key.split("/")
        if not all(re.match(r"^[0-9a-z-]{1,64}$", p) for p in parts):
            raise ValueError("bad key")
        return os.path.join(self.data, *parts)

    def put(self, key, b):
        p = self._path(key)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        tmp = p + ".tmp"
        with open(tmp, "wb") as f:
            f.write(b)
        os.replace(tmp, p)

    def get(self, key):
        try:
            with open(self._path(key), "rb") as f:
                return f.read()
        except OSError:
            return None

    def delete(self, key):
        try:
            os.remove(self._path(key))
        except OSError:
            pass

    # -- warnings: the webhook (Discord or Slack), and email if set
    def alert(self, text):
        self.run("INSERT INTO alerts (at, text) VALUES (?1, ?2)", now(), text[:500])
        print("alert:", text, file=sys.stderr)
        threading.Thread(target=self._send_alert, args=(text,), daemon=True).start()
        return bool(self.cfg.get("webhook") or (self.cfg.get("smtp") or {}).get("host"))

    def _send_alert(self, text):
        line = "[%s] %s" % (self.name, text)
        hook = self.cfg.get("webhook")
        if hook:
            try:
                req = urllib.request.Request(hook, data=json.dumps({"content": line, "text": line}).encode(),
                                             headers={"content-type": "application/json", "user-agent": "Super3DX-server"})
                urllib.request.urlopen(req, timeout=10).read()
            except Exception as e:  # (a warning that can't be sent is still on the admin page)
                print("webhook:", e, file=sys.stderr)
        smtp = self.cfg.get("smtp") or {}
        with self.lock:
            to = self.settings().get("alert_email", "")
        if smtp.get("host") and to:
            try:
                m = EmailMessage()
                m["Subject"] = "[%s] warning" % self.name
                m["From"] = smtp.get("from") or smtp.get("user") or "super3dx@localhost"
                m["To"] = to
                m.set_content(text + "\n\n(" + time.strftime("%Y-%m-%d %H:%M:%S UTC", time.gmtime()) + ")")
                port = int(smtp.get("port") or 587)
                cls = smtplib.SMTP_SSL if port == 465 else smtplib.SMTP
                with cls(smtp["host"], port, timeout=15) as c:
                    if port != 465 and smtp.get("starttls", True):
                        c.starttls()
                    if smtp.get("user"):
                        c.login(smtp["user"], smtp.get("password", ""))
                    c.send_message(m)
            except Exception as e:
                print("email:", e, file=sys.stderr)

    # -- the card
    def auth(self, h):
        m = re.match(r"^Card ([0-9a-f]{64})$", h.headers.get("authorization") or "")
        if not m:
            fail(401, "no card")
        cid = sha256hex(m.group(1))
        minute = int(time.time() // 60)
        r = self.one("INSERT INTO rate (card, minute, n) VALUES (?1, ?2, 1) ON CONFLICT (card, minute) DO UPDATE SET n = n + 1 RETURNING n", cid, minute)
        if r and r["n"] > RATE_PER_MIN:
            fail(429, "too many requests")
        if r and r["n"] == 1 and random.random() < 0.05:
            self.run("DELETE FROM rate WHERE minute < ?1", minute - 5)
        c = self.one("SELECT banned FROM cards WHERE id = ?1", cid)
        return {"id": cid, "known": c is not None, "banned": bool(c and c["banned"])}

    def put_card(self, cid, name, maker, car, t):
        flag = 1 if rude(name_text(name)) else 0
        self.run(
            "INSERT INTO cards (id, name, maker, car, created, seen, flagged) VALUES (?1, ?2, ?3, ?4, ?5, ?5, ?6) ON CONFLICT (id) DO UPDATE SET name = ?2, maker = ?3, car = ?4, seen = ?5, "
            "flagged = CASE WHEN flagged = 2 THEN 2 WHEN ?6 = 1 AND (name_ok IS NULL OR name_ok != ?2) THEN 1 ELSE 0 END",
            cid, name, maker, car, t, flag)

    # ---------------------------------------------------------------- the game's calls
    def route(self, h, method, path, q):
        if path == "/admin" or path.startswith("/admin/"):
            return self.admin(h, method, path, q)
        if not path.startswith("/api/"):
            raise Answer(404, b"Super3DX+ server\n", "text/plain")
        g = self.gate_now()
        if path == "/api/info" and method == "GET":
            ok(dict({"game": "super3dx", "name": self.name, "api": API, "min_build": g["min_build"], "disabled": g["panic"], "update": UPDATE_URL,
                     "vs": service_on(g["s"], "versus"), "ghosts": service_on(g["s"], "ghosts"), "ta": service_on(g["s"], "ta")}, **pace(g["s"])))
        if g["panic"]:
            fail(503, "disabled", name=self.name)
        try:
            build = int(h.headers.get("X-S3DX-Build") or 0)
        except ValueError:
            build = 0
        if g["min_build"] > 0 and not build >= g["min_build"]:
            fail(426, "outdated", name=self.name, min_build=g["min_build"], build=build, update=UPDATE_URL)
        service = service_of(path)
        if not service_on(g["s"], service):
            fail(503, "off", service=service, name=self.name)

        if path == "/api/ta/all" and method == "GET":
            return self.ta_all()
        if path == "/api/lobbies" and method == "GET":
            return self.lobby_list(h, q)

        card = self.auth(h)
        calls = {
            ("POST", "/api/hello"): lambda: self.hello(h, card),
            ("POST", "/api/ghost"): lambda: self.ghost_put(h, card),
            ("POST", "/api/mine/delete"): lambda: self.mine_delete(card),
            ("GET", "/api/ghosts"): lambda: self.ghost_list(q, card),
            ("GET", "/api/run"): lambda: self.run_get(q),
            ("POST", "/api/race"): lambda: self.race(h, card),
            ("GET", "/api/top"): self.top,
            ("GET", "/api/history"): lambda: self.history(card),
            ("GET", "/api/rematch"): lambda: self.rematch(card),
            ("GET", "/api/challenge"): lambda: self.challenge(card),
            ("GET", "/api/met"): lambda: self.met(card),
            ("GET", "/api/name"): lambda: self.by_name(q, card),
            ("GET", "/api/player"): lambda: self.player(q, card),
            ("GET", "/api/searched"): lambda: self.searched(card),
            ("POST", "/api/lobby"): lambda: self.lobby_put(h, card),
            ("POST", "/api/lobby/close"): lambda: self.lobby_close(card),
            ("GET", "/api/lobby/join"): lambda: self.lobby_join(q, card),
            ("POST", "/api/ta"): lambda: self.ta_put(h, card),
            ("GET", "/api/ta/top"): lambda: ok({"top": self.ta_board(q, 10, False)}),
            ("GET", "/api/ta/run"): lambda: self.ta_run(q),
            ("POST", "/api/punch/host"): lambda: self.punch_host(h, card),
            ("POST", "/api/punch/poll"): lambda: self.punch_poll(h, card),
            ("POST", "/api/punch/close"): lambda: self.punch_close(h, card),
            ("POST", "/api/punch/join"): lambda: self.punch_join(h, card),
            ("POST", "/api/relay"): lambda: self.relay_get(h, card),
        }
        f = calls.get((method, path))
        if not f:
            fail(404, "no such call")
        return f()

    def hello(self, h, card):
        b = h.json_body(4096)
        name = check_name(b.get("name"))
        maker = num_int(b.get("maker"), 0, 63, "maker")
        car = num_int(b.get("car"), 0, 63, "car")
        self.put_card(card["id"], name, maker, car, now())
        ok({"ok": True, "id": card["id"], "banned": card["banned"]})

    def mine_delete(self, card):
        # the player deletes the card's own online runs (ghosts, time attack, the crowns those ghosts held, its challenges): the token's card only
        if not card["known"]:
            ok({"ok": True, "runs": 0, "ta": 0})
        cid = card["id"]
        gs = self.all("SELECT area FROM ghosts WHERE card = ?1", cid)
        for r in gs:
            self.delete("runs/%s/%d" % (cid, r["area"]))
        ta = self.all("SELECT course, maker, car FROM ta WHERE card = ?1", cid)
        for r in ta:
            self.delete(self.ta_key(cid, r["course"], r["maker"], r["car"]))
        for sql in ("DELETE FROM ghosts WHERE card = ?1", "DELETE FROM crowns WHERE card = ?1", "DELETE FROM challenges WHERE card = ?1 OR rival = ?1",
                    "DELETE FROM ta WHERE card = ?1"):
            self.run(sql, cid)
        self.ta_cache = None
        ok({"ok": True, "runs": len(gs), "ta": len(ta)})

    def ghost_put(self, h, card):
        if not card["known"]:
            fail(403, "say hello first")
        if card["banned"]:
            fail(403, "banned")
        g, z = split_body(h.body(ZRUN_MAX + 8192))
        if g is None:
            fail(400, "no run")
        area = num_int(g.get("area"), 0, AREAS - 1, "area")
        level = num_int(g.get("level"), 0, LEVELS - 1, "level")
        ms = num_int(g.get("ms"), 10000, 3600000, "time")
        run_len, run_sum = check_run(z, g, ms)
        info = ghost_info(g)
        ramp_ok(info, area)
        self.put("runs/%s/%d" % (card["id"], area), z)
        self.run("INSERT INTO ghosts (card, area, level, info, run_len, run_sum, zlen, ms, at) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) "
                 "ON CONFLICT (card, area) DO UPDATE SET level = ?3, info = ?4, run_len = ?5, run_sum = ?6, zlen = ?7, ms = ?8, at = ?9",
                 card["id"], area, level, json.dumps(info, separators=(",", ":")), run_len, run_sum, len(z), ms, now())
        ok({"ok": True})

    def ghost_list(self, q, card):
        area = num_int(q_int(q, "area"), 0, AREAS - 1, "area")
        level = num_int(q_int(q, "level"), 0, LEVELS - 1, "level")
        rows = self.all("SELECT g.* FROM ghosts g JOIN cards c ON c.id = g.card WHERE g.area = ?1 AND g.level = ?2 AND g.card != ?3 AND c.banned = 0 ORDER BY g.at DESC LIMIT 100",
                        area, level, card["id"])
        random.shuffle(rows)
        ok({"ghosts": [ghost_row(r) for r in rows[:10]]})

    def run_get(self, q):
        cid = q_str(q, "card")
        if not HEX64.match(cid):
            fail(400, "bad card")
        area = num_int(q_int(q, "area"), 0, AREAS - 1, "area")
        c = self.one("SELECT banned FROM cards WHERE id = ?1", cid)
        if not c or c["banned"]:
            fail(404, "no run")
        z = self.get("runs/%s/%d" % (cid, area))
        if z is None:
            fail(404, "no run")
        raise Answer(200, z, "application/octet-stream")

    def race(self, h, card):
        if card["banned"]:
            fail(403, "banned")
        g, z = split_body(h.body(ZRUN_MAX + 8192))
        if g is None:
            fail(400, "no run")
        area = num_int(g.get("area"), 0, AREAS - 1, "area")
        won = 1 if g.get("won") else 0
        metres = num_int(g.get("metres"), -100000, 100000, "metres")
        ms = num_int(g.get("ms"), 10000, 3600000, "time")
        t = now()
        opp_v = g.get("opp")
        if isinstance(opp_v, str):
            if not HEX64.match(opp_v) or opp_v == card["id"]:
                fail(400, "bad rival")
            opp = opp_v
        elif isinstance(g.get("starter"), list) and len(g["starter"]) == 2:
            opp = "s:" + ",".join(str(num_int(v, 0, 0xFFFFFFFF, "starter")) for v in g["starter"])
        else:
            fail(400, "no rival")
        run_len, run_sum = check_run(z, g, ms)
        info = ghost_info(g)
        ramp_ok(info, area)
        self.put_card(card["id"], ",".join(str(v) for v in info["name"]), info["maker"], info["car"], t)
        level = ghost_level(info["power"] + info["handling"])
        self.put("runs/%s/%d" % (card["id"], area), z)

        had = None
        if not opp.startswith("s:"):
            had = self.one("SELECT 1 AS x FROM challenges WHERE card = ?1 AND rival = ?2 AND area = ?3", card["id"], opp, area)
        c = self.one("SELECT card FROM crowns WHERE area = ?1", area)
        holder_raced = (c["card"] == opp) if c else (opp.startswith("s:") and bool(g.get("crown")))
        raced = bool(g.get("crown")) or holder_raced
        crown = False
        rematch_done = False
        self.db.execute("BEGIN IMMEDIATE")
        try:
            self.run("INSERT INTO ghosts (card, area, level, info, run_len, run_sum, zlen, ms, at) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) "
                     "ON CONFLICT (card, area) DO UPDATE SET level = ?3, info = ?4, run_len = ?5, run_sum = ?6, zlen = ?7, ms = ?8, at = ?9",
                     card["id"], area, level, json.dumps(info, separators=(",", ":")), run_len, run_sum, len(z), ms, t)
            self.run("INSERT INTO races (card, opp, area, won, metres, at) VALUES (?1, ?2, ?3, ?4, ?5, ?6)", card["id"], opp, area, won, metres, t)
            if not opp.startswith("s:"):
                if won:
                    self.run("INSERT INTO challenges (card, rival, area, metres, at, shown) VALUES (?1, ?2, ?3, ?4, ?5, 0) "
                             "ON CONFLICT (card, rival, area) DO UPDATE SET metres = ?4, at = ?5, shown = 0", opp, card["id"], area, metres, t)
                if won and had:
                    rematch_done = True
                    self.run("DELETE FROM challenges WHERE card = ?1 AND rival = ?2 AND area = ?3", card["id"], opp, area)
            if holder_raced and won:
                if c:
                    n = self.run("UPDATE crowns SET card = ?2, since = ?3, defences = 0, decay = 0 WHERE area = ?1 AND card = ?4", area, card["id"], t, opp)
                else:
                    n = self.run("INSERT INTO crowns (area, card, since, defences) VALUES (?1, ?2, ?3, 0) ON CONFLICT (area) DO NOTHING", area, card["id"], t)
                crown = n > 0
            elif c and c["card"] == opp and not won:
                self.run("UPDATE crowns SET defences = defences + 1 WHERE area = ?1 AND card = ?2", area, opp)
            self.db.execute("COMMIT")
        except BaseException:
            self.db.execute("ROLLBACK")
            raise
        taken = None
        if won and raced and not crown:
            nc = self.one("SELECT card, since, defences, decay FROM crowns WHERE area = ?1", area)
            if nc and nc["card"] != card["id"] and nc["card"] != opp:
                gh = self.ghost_of(nc["card"], area)
                if gh:
                    gh.update({"since": nc["since"], "defences": nc["defences"], "hours": crown_hours(nc, self.gate_now()["s"], now())})
                    taken = gh
        ok({"ok": True, "crown": crown, "rematch_done": rematch_done, "taken": taken})

    def ghost_of(self, cid, area):
        r = self.one("SELECT g.* FROM ghosts g JOIN cards c ON c.id = g.card WHERE g.card = ?1 AND g.area = ?2 AND c.banned = 0", cid, area)
        return ghost_row(r) if r else None

    def ghosts_of(self, cid):
        return [ghost_row(r) for r in self.all("SELECT g.* FROM ghosts g JOIN cards c ON c.id = g.card WHERE g.card = ?1 AND c.banned = 0 ORDER BY g.area", cid)]

    def top(self):
        crowns = [None] * AREAS
        s, t_now = self.gate_now()["s"], now()
        for c in self.all("SELECT * FROM crowns"):
            g = self.ghost_of(c["card"], c["area"])
            if g and 0 <= c["area"] < AREAS:
                g.update({"since": c["since"], "defences": c["defences"], "hours": crown_hours(c, s, t_now)})
                crowns[c["area"]] = g
        ok({"crowns": crowns})

    def history(self, card):
        out, seen = [], set()
        for r in self.all("SELECT * FROM races WHERE card = ?1 ORDER BY at DESC LIMIT 30", card["id"]):
            if len(out) >= 10 or r["opp"] in seen:
                continue
            seen.add(r["opp"])
            if r["opp"].startswith("s:"):
                a, b = (int(x) for x in r["opp"][2:].split(","))
                g = {"starter": [a, b], "area": r["area"]}
            else:
                g = self.ghost_of(r["opp"], r["area"])
            if g:
                g.update({"metres": -r["metres"] if r["won"] else r["metres"], "when": r["at"]})
                out.append(g)
        ok({"ghosts": out})

    def mailbox(self, card):
        self.run("DELETE FROM challenges WHERE card = ?1 AND at < ?2", card["id"], now() - CHALLENGE_DAYS * 86400)
        return self.all("SELECT * FROM challenges WHERE card = ?1 ORDER BY at DESC LIMIT ?2", card["id"], CHALLENGE_KEEP)

    def rematch(self, card):
        out = []
        for c in self.mailbox(card):
            g = self.ghost_of(c["rival"], c["area"])
            if g:
                g.update({"metres": c["metres"], "when": c["at"]})
                out.append(g)
        ok({"ghosts": out})

    def challenge(self, card):
        for c in self.mailbox(card):
            if c["shown"]:
                continue
            g = self.ghost_of(c["rival"], c["area"])
            if not g:
                continue
            self.run("UPDATE challenges SET shown = 1 WHERE card = ?1 AND rival = ?2 AND area = ?3", card["id"], c["rival"], c["area"])
            g.update({"metres": c["metres"], "when": c["at"]})
            ok({"ghosts": [g]})
        ok({"ghosts": []})

    def met(self, card):
        out, seen = [], set()
        for r in self.all("SELECT * FROM races WHERE opp = ?1 ORDER BY at DESC LIMIT 30", card["id"]):
            if len(out) >= 10 or r["card"] in seen:
                continue
            seen.add(r["card"])
            g = self.ghost_of(r["card"], r["area"])
            if g:
                g.update({"metres": -r["metres"] if r["won"] else r["metres"], "when": r["at"]})
                out.append(g)
        ok({"ghosts": out})

    def by_name(self, q, card):
        try:
            parts = [int(x) for x in q_str(q, "name").split(",")]
        except ValueError:
            fail(400, "bad name")
        name = check_name(parts)
        out = []
        for c in self.all("SELECT id FROM cards WHERE name = ?1 AND id != ?2 AND banned = 0 ORDER BY seen DESC LIMIT 10", name, card["id"]):
            gs = self.ghosts_of(c["id"])
            if gs:
                out.append(gs[0])
        ok({"ghosts": out})

    def player(self, q, card):
        cid = q_str(q, "card")
        if not HEX64.match(cid):
            fail(400, "bad card")
        out = self.ghosts_of(cid)
        if out and q_str(q, "found") == "1":
            self.run("INSERT INTO found (card, target, at) VALUES (?1, ?2, ?3) ON CONFLICT (card, target) DO UPDATE SET at = ?3", card["id"], cid, now())
        ok({"ghosts": out})

    def searched(self, card):
        out = []
        for f in self.all("SELECT target FROM found WHERE card = ?1 ORDER BY at DESC LIMIT 10", card["id"]):
            gs = self.ghosts_of(f["target"])
            if gs:
                out.append(gs[0])
        ok({"ghosts": out})

    # -- time attack
    def ta_key(self, cid, course, maker, car):
        return "ta/%s/%d/%d-%d" % (cid, course, maker, car)

    def ta_put(self, h, card):
        if not card["known"]:
            fail(403, "say hello first")
        if card["banned"]:
            fail(403, "banned")
        b = h.body(ZRUN_MAX + 8192)
        cut = b.find(b"\0")
        has_run = cut >= 0
        try:
            g = json.loads(b[:cut if has_run else len(b)].decode())
        except (ValueError, UnicodeDecodeError):
            fail(400, "bad JSON")
        if not isinstance(g, dict):
            fail(400, "bad JSON")
        z = b[cut + 1:] if has_run else None
        course = num_int(g.get("course"), 0, COURSES - 1, "course")
        ms = num_int(g.get("ms"), 10000, 3600000, "time")
        info = ghost_info(g)
        secs = [num_int(v, 0, 3600000, "section") for v in g.get("sections")[:8]] if isinstance(g.get("sections"), list) else []
        if secs and abs(sum(secs) - ms) > 50 + 10 * len(secs):
            fail(400, "sections do not add up")
        info["sections"] = secs
        info["top_kmh"] = num_int(g.get("top_kmh") or 0, 0, 500, "top speed")
        old = self.one("SELECT ms FROM ta WHERE card = ?1 AND course = ?2 AND maker = ?3 AND car = ?4", card["id"], course, info["maker"], info["car"])
        if old and old["ms"] <= ms:
            ok(dict({"ok": True, "kept": False, "best": old["ms"]}, **self.ta_place(card["id"], course, info["maker"], info["car"])))
        run_len = run_sum = 0
        if has_run:
            run_len, run_sum = check_run(z, g, ms)
        best = self.one("SELECT MIN(ms) AS ms FROM ta WHERE course = ?1 AND flagged = 0", course)
        flagged = 1 if best and best["ms"] and ms < best["ms"] * (1 - TA_FLAG) else 0
        key = self.ta_key(card["id"], course, info["maker"], info["car"])
        if has_run:
            self.put(key, z)
        else:
            self.delete(key)
        self.run("INSERT INTO ta (card, course, maker, car, ms, info, run_len, run_sum, zlen, at, flagged) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11) "
                 "ON CONFLICT (card, course, maker, car) DO UPDATE SET ms = ?5, info = ?6, run_len = ?7, run_sum = ?8, zlen = ?9, at = ?10, flagged = ?11",
                 card["id"], course, info["maker"], info["car"], ms, json.dumps(info, separators=(",", ":")), run_len, run_sum, len(z) if z else 0, now(), flagged)
        if not flagged:
            self.ta_cache = None
        ok(dict({"ok": True, "kept": True, "flagged": bool(flagged)}, **({} if flagged else self.ta_place(card["id"], course, info["maker"], info["car"]))))

    def ta_place(self, cid, course, maker, car):
        """Where a card's bests stand on a course's board (the Worker's taPlace): rank of of (its best in any car), car_rank of car_of (in this car)."""
        m = self.one("SELECT (SELECT MIN(ms) FROM ta WHERE card = ?1 AND course = ?2 AND flagged = 0) AS mine, (SELECT ms FROM ta WHERE card = ?1 AND course = ?2 AND maker = ?3 AND car = ?4 AND flagged = 0) AS mine_car", cid, course, maker, car)
        if not m or m["mine"] is None:
            return {}
        r = self.one("SELECT COUNT(DISTINCT t.card) AS n, COUNT(DISTINCT CASE WHEN t.ms < ?5 AND t.card != ?1 THEN t.card END) AS a, COUNT(DISTINCT CASE WHEN t.maker = ?3 AND t.car = ?4 THEN t.card END) AS cn, COUNT(DISTINCT CASE WHEN t.maker = ?3 AND t.car = ?4 AND t.ms < ?6 AND t.card != ?1 THEN t.card END) AS ca FROM ta t JOIN cards c ON c.id = t.card WHERE t.course = ?2 AND t.flagged = 0 AND c.banned = 0", cid, course, maker, car, m["mine"], m["mine_car"] or 0)
        o = {"rank": r["a"] + 1, "of": r["n"]}
        if m["mine_car"] is not None:
            o.update({"car_rank": r["ca"] + 1, "car_of": r["cn"]})
        return o

    def ta_run(self, q):
        cid = q_str(q, "card")
        if not HEX64.match(cid):
            fail(400, "bad card")
        course = num_int(q_int(q, "course"), 0, COURSES - 1, "course")
        maker = num_int(q_int(q, "maker"), 0, 63, "maker")
        car = num_int(q_int(q, "car"), 0, 63, "car")
        z = self.get(self.ta_key(cid, course, maker, car))
        if z is None:
            fail(404, "no run")
        raise Answer(200, z, "application/octet-stream")

    def ta_board(self, q, limit, everything):
        course = q_int(q, "course")
        if not (course == course and float(course).is_integer() and 0 <= course < COURSES):
            fail(400, "bad course")
        course = int(course)
        car_set = q_str(q, "maker") != "" and q_str(q, "car") != ""
        maker, car = q_int(q, "maker"), q_int(q, "car")
        if car_set and not (maker == maker and car == car and float(maker).is_integer() and float(car).is_integer()):
            fail(400, "bad car")
        rows = self.all(
            "SELECT * FROM (SELECT t.*, ROW_NUMBER() OVER (PARTITION BY t.card ORDER BY t.ms, t.at) AS rn FROM ta t JOIN cards c ON c.id = t.card "
            "WHERE t.course = ?1 AND c.banned = 0" + ("" if everything else " AND t.flagged = 0") + (" AND t.maker = ?2 AND t.car = ?3" if car_set else "") +
            ") WHERE rn = 1 ORDER BY ms, at LIMIT ?4",
            course, int(maker) if car_set else 0, int(car) if car_set else 0, limit)
        out = []
        for r in rows:
            d = {"card": r["card"], "course": r["course"]}
            d.update(json.loads(r["info"]))
            d.update({"maker": r["maker"], "car": r["car"], "ms": r["ms"], "run_len": r["run_len"], "run_sum": r["run_sum"], "when": r["at"], "flagged": r["flagged"]})
            out.append(d)
        return out

    def ta_all(self):
        if self.ta_cache and time.time() - self.ta_cache[0] < 60:
            raise Answer(200, self.ta_cache[1], "application/json")
        rows = self.all(
            "SELECT * FROM (SELECT t.course, t.card, t.maker, t.car, t.ms, t.info, t.at, ROW_NUMBER() OVER (PARTITION BY t.course, t.card ORDER BY t.ms, t.at) AS rn "
            "FROM ta t JOIN cards c ON c.id = t.card WHERE c.banned = 0 AND t.flagged = 0) WHERE rn = 1 ORDER BY course, ms, at")
        out, per = [], {}
        for r in rows:
            n = per.get(r["course"], 0)
            if n >= 10:
                continue
            per[r["course"]] = n + 1
            i = json.loads(r["info"])
            out.append({"course": r["course"], "ms": r["ms"], "name": i.get("name"), "maker": r["maker"], "car": r["car"],
                        "power": i.get("power"), "handling": i.get("handling"), "cls": i.get("cls")})
        b = json.dumps({"rows": out}, separators=(",", ":")).encode()
        self.ta_cache = (time.time(), b)
        raise Answer(200, b, "application/json")

    # -- the server browser
    LOBBY_NAME = re.compile(r"^[ -~]{1,24}$")
    ROOM_CODE = re.compile(r"^[0-9A-Za-z.:-]{4,21}$")

    def lobby_put(self, h, card):
        if not card["known"]:
            fail(403, "say hello first")
        if card["banned"]:
            fail(403, "banned")
        b = h.json_body(2048)
        name = str(b.get("name") or "").strip()
        if not self.LOBBY_NAME.match(name):
            fail(400, "bad name")
        if rude(name):
            name = "PLAYER"  # (the card's name is looked at too: a flagged one shows as PLAYER)
        code = str(b.get("code") or "")
        if not self.ROOM_CODE.match(code):
            fail(400, "bad code")
        mx = num_int(4 if b.get("max") is None else b.get("max"), 2, 4, "max")
        players = num_int(1 if b.get("players") is None else b.get("players"), 1, mx, "players")
        build = num_int(b.get("build"), 1, 100000, "build")
        if build < VS_BUILD_NOW:
            fail(426, "update the game")
        t = now()
        self.run("INSERT INTO lobbies (card, id, name, code, players, max, locked, build, seen, lat, lon) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11) "
                 "ON CONFLICT (card) DO UPDATE SET name = ?3, code = ?4, players = ?5, max = ?6, locked = ?7, build = ?8, seen = ?9, lat = ?10, lon = ?11",
                 card["id"], secrets.token_hex(8), name, code, players, mx, 1 if b.get("locked") else 0, build, t, None, None)
        if random.random() < 0.1:
            self.run("DELETE FROM lobbies WHERE seen < ?1", t - LOBBY_TTL)
        row = self.one("SELECT id FROM lobbies WHERE card = ?1", card["id"])
        ok({"ok": True, "id": row["id"], "refresh": pace(self.gate_now()["s"])["lobby_s"]})

    def lobby_close(self, card):
        self.run("DELETE FROM lobbies WHERE card = ?1", card["id"])
        ok({"ok": True})

    def lobby_list(self, h, q):
        build = q_int(q, "build")
        if not (build == build and float(build).is_integer()):
            fail(400, "bad build")
        if build < VS_BUILD_NOW:
            fail(426, "update the game")
        rows = self.all("SELECT l.id, l.name, c.flagged, l.players, l.max, l.locked FROM lobbies l JOIN cards c ON c.id = l.card "
                        "WHERE l.build = ?1 AND l.seen >= ?2 AND c.banned = 0 ORDER BY l.seen DESC LIMIT 500", int(build), now() - LOBBY_TTL)
        # (no rough place here: a ping guess needs a location service; every row is null and the list keeps its order, full ones last)
        out = [{"id": r["id"], "name": "PLAYER" if r["flagged"] == 1 else r["name"], "players": r["players"], "max": r["max"], "locked": bool(r["locked"]), "ping": None}
               for r in rows]
        out.sort(key=lambda x: 1 if x["players"] >= x["max"] else 0)
        p = pace(self.gate_now()["s"])
        ok({"lobbies": out[:50], "list_s": p["list_s"], "refresh_s": p["refresh_s"]})

    def lobby_join(self, q, card):
        if not card["known"]:
            fail(403, "say hello first")  # (a host's address only to a card that has said hello)
        if card["banned"]:
            fail(403, "banned")
        lid = q_str(q, "id")
        if not re.match(r"^[0-9a-f]{16}$", lid):
            fail(400, "bad id")
        r = self.one("SELECT code, players, max FROM lobbies WHERE id = ?1 AND seen >= ?2", lid, now() - LOBBY_TTL)
        if not r:
            fail(404, "gone")
        if r["players"] >= r["max"]:
            fail(409, "full")
        ok({"code": r["code"]})

    # -- punching and the relay (../server/src/relay.js)
    PCODE = re.compile(r"^[A-Za-z0-9]{8,15}$")

    def small_json(self, h):
        b = h.body(512)
        try:
            v = json.loads(b.decode() or "{}")
        except (ValueError, UnicodeDecodeError):
            fail(400, "bad JSON")
        if not isinstance(v, dict):
            fail(400, "bad JSON")
        return v

    def pcode(self, b):
        c = str(b.get("code") or "")
        if not self.PCODE.match(c):
            fail(400, "bad code")
        return c.upper()

    def addr(self, b):
        ip = str(b.get("ip") or "")
        port = b.get("port")
        m = re.match(r"^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$", ip)
        if not m or any(int(x) > 255 for x in m.groups()) or isinstance(port, bool) or not isinstance(port, int) or not 1 <= port <= 65535:
            return None
        a, b2 = int(m.group(1)), int(m.group(2))
        if self.cfg.get("allow_lan"):
            return ip, port
        if a in (0, 10, 127) or a >= 224 or (a == 172 and 16 <= b2 < 32) or (a == 192 and b2 == 168) or (a == 169 and b2 == 254):
            return None
        return ip, port

    def punch_host(self, h, card):
        if not card["known"]:
            fail(403, "say hello first")
        if card["banned"]:
            fail(403, "banned")
        b = self.small_json(h)
        c, a = self.pcode(b), self.addr(b)
        if not a:
            fail(400, "bad address")
        s = self.settings()
        if s["punch_on"] != "1":
            ok({"ok": False, "off": True, "next": 60})
        t = now()
        other = self.one("SELECT card FROM punch_hosts WHERE code = ?1 AND seen >= ?2", c, t - HOST_FRESH)
        if other and other["card"] != card["id"]:
            fail(409, "another game has that code")
        self.run("INSERT INTO punch_hosts (code, card, ip, port, seen, pub, lan) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7) "
                 "ON CONFLICT (code) DO UPDATE SET card = ?2, ip = ?3, port = ?4, seen = ?5, pub = ?6, lan = ?7",
                 c, card["id"], a[0], a[1], t, h.client_ip(), lan_addr(b))
        ok({"ok": True, "next": int(float(s["poll_s"] or 2)) or 2})

    def punch_poll(self, h, card):
        c = self.pcode(self.small_json(h))
        t = now()
        if not self.one("UPDATE punch_hosts SET seen = ?3 WHERE code = ?1 AND card = ?2 RETURNING code", c, card["id"], t):
            fail(404, "not registered")
        rows = self.all("DELETE FROM punch_joins WHERE code = ?1 RETURNING ip, port, at", c)
        s = self.settings()
        ok({"joins": [{"ip": r["ip"], "port": r["port"]} for r in rows if r["at"] >= t - JOIN_KEEP], "next": int(float(s["poll_s"] or 2)) or 2})

    def punch_close(self, h, card):
        c = self.pcode(self.small_json(h))
        self.run("DELETE FROM punch_hosts WHERE code = ?1 AND card = ?2", c, card["id"])
        self.run("DELETE FROM punch_joins WHERE code = ?1", c)
        ok({"ok": True})

    def punch_join(self, h, card):
        if not card["known"]:
            fail(403, "say hello first")
        if card["banned"]:
            fail(403, "banned")
        b = self.small_json(h)
        c = self.pcode(b)
        a = self.addr(b) if b.get("ip") else None
        if b.get("ip") and not a:
            fail(400, "bad address")
        s = self.settings()
        if s["punch_on"] != "1":
            fail(404, "punching is off")
        host = self.one("SELECT ip, port, pub, lan FROM punch_hosts WHERE code = ?1 AND seen >= ?2", c, now() - HOST_FRESH)
        if not host:
            fail(404, "no such game")
        same = host["lan"] and host["pub"] and host["pub"] == h.client_ip()  # (one house: the host's LAN address too)
        if a and self.one("SELECT COUNT(*) AS n FROM punch_joins WHERE code = ?1", c)["n"] < 20:
            self.run("INSERT INTO punch_joins (code, ip, port, at) VALUES (?1, ?2, ?3, ?4)", c, a[0], a[1], now())
        out = {"ip": host["ip"], "port": host["port"], "relay": self.relay_block(s) == ""}
        if same:
            out["lan"], out["lan_port"] = host["lan"].split(":")[0], int(host["lan"].split(":")[1])
        ok(out)

    def turn(self):
        t = self.cfg.get("turn") or {}
        return t if t.get("host") and t.get("port") and (t.get("secret") or (t.get("user") and t.get("password"))) else None

    def relay_block(self, s):
        if s.get("relay_on") != "1":
            return "off (" + s["auto_off"] + ")" if s.get("auto_off") else "off"
        if not self.turn():
            return "no TURN server set (config.json, turn)"
        return ""

    def relay_get(self, h, card):
        if not card["known"]:
            fail(403, "say hello first")
        if card["banned"]:
            fail(403, "banned")
        c = self.pcode(self.small_json(h))
        s = self.settings()
        why = self.relay_block(s)
        if why:
            fail(503, "relay " + why)
        t = now()
        if not self.one("SELECT 1 AS x FROM punch_hosts WHERE code = ?1 AND seen >= ?2", c, t - HOST_FRESH):
            fail(404, "no such game")
        if self.one("SELECT COUNT(*) AS n FROM relay_log WHERE card = ?1 AND at >= ?2", card["id"], t - 86400)["n"] >= int(float(s["relay_card_day"])):
            fail(429, "relay limit for today")
        n = self.one("SELECT COUNT(*) AS n FROM relay_log WHERE at >= ?1", t - 3600)["n"]
        if n >= int(float(s["relay_hour_max"])):
            if int(float(s.get("busy_warned") or 0)) < t - 3600:
                self.set_setting("busy_warned", t)
                self.alert("Relay busy: %d sessions in the last hour reached relay_hour_max (%s). New relay sessions are refused until the hour passes." % (n, s["relay_hour_max"]))
            fail(503, "relay busy")
        ttl = max(600, min(172800, int(float(s["relay_ttl"] or 10800))))
        tc = self.turn()
        if tc.get("secret"):
            # coturn's use-auth-secret (the TURN REST scheme): the user is the expiry and who, the password an HMAC of it; nothing to revoke,
            # it just runs out
            user = "%d:%s" % (t + ttl, card["id"][:16])
            cred = base64.b64encode(hmac.new(tc["secret"].encode(), user.encode(), hashlib.sha1).digest()).decode()
        else:
            user, cred = tc["user"], tc["password"]  # (a fixed user: tests, or a TURN server without the REST scheme)
        self.run("INSERT INTO relay_log (card, username, at, expires) VALUES (?1, ?2, ?3, ?4)", card["id"], user, t, t + ttl)
        ok({"host": tc["host"], "port": int(tc["port"]), "username": user, "credential": cred, "ttl": ttl})

    # -- the cron's work: every 5 minutes
    def watch(self):
        t = now()
        self.run("DELETE FROM punch_joins WHERE at < ?1", t - JOIN_KEEP)
        self.run("DELETE FROM punch_hosts WHERE seen < ?1", t - 120)
        self.run("DELETE FROM relay_log WHERE at < ?1", t - 40 * 86400)
        self.run("DELETE FROM alerts WHERE at < ?1", t - 90 * 86400)
        self.run("DELETE FROM lobbies WHERE seen < ?1", t - LOBBY_TTL)
        self.run("DELETE FROM rate WHERE minute < ?1", t // 60 - 5)
        s = self.settings()
        day, reqs, errs = self.day
        self.set_setting("req_day", "%s %d %d %d" % (day, reqs, errs, t))
        wd, _, wl = (s.get("req_warned") or "").partition(":")
        warned = set(x for x in wl.split(",") if x) if wd == day else set()
        for w in [int(x) for x in (s.get("req_warn") or "").split(",") if x.strip().isdigit()]:
            if reqs >= w and str(w) not in warned:
                warned.add(str(w))
                self.alert("Server requests today (UTC): %d, past the %d warning." % (reqs, w))
        if reqs >= 500 and errs / reqs > 0.05 and "errors" not in warned:
            warned.add("errors")
            self.alert("Server errors today (UTC): %d of %d requests (%.1f%%). See the server's console." % (errs, reqs, 100 * errs / reqs))
        self.set_setting("req_warned", day + ":" + ",".join(sorted(warned)))

    def count(self, status):
        d = time.strftime("%Y-%m-%d", time.gmtime())
        if self.day[0] != d:
            self.day = [d, 0, 0]
        self.day[1] += 1
        if status >= 500 and status != 503:
            self.day[2] += 1

    # ---------------------------------------------------------------- the admin page (../server/src/admin.js)
    SECURITY = {
        "content-security-policy": "default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; img-src 'self' data:; frame-ancestors 'none'; base-uri 'none'; form-action 'none'",
        "x-content-type-options": "nosniff",
        "referrer-policy": "no-referrer",
    }

    def admin_file(self, name, ctype):
        try:
            with open(os.path.join(HERE, "admin", name), "rb") as f:
                raise Answer(200, f.read(), ctype, dict(self.SECURITY))
        except OSError:
            fail(404, "the admin page's files are missing (admin/)")

    def client_tag(self, h):
        day = int(time.time() // 86400)
        key = ("s3dx-admin-client|%s|%d" % (self.cfg.get("admin_key") or "", day)).encode()
        return hmac.new(key, h.client_ip().encode(), hashlib.sha256).hexdigest()[:24]

    def locked(self, secs):
        raise json_answer({"error": "too many wrong keys: try again in %d min" % math.ceil(secs / 60), "retry": secs}, 429, {"retry-after": str(secs)})

    def who(self, h):
        t = now()
        tag = self.client_tag(h)
        minute = t // 60
        hit = self.admin_hits.get(tag)
        if not hit or hit[0] != minute:
            hit = self.admin_hits[tag] = [minute, 0]
            if len(self.admin_hits) > 10000:
                self.admin_hits = {tag: hit}
        hit[1] += 1
        if hit[1] > int(self.cfg.get("admin_per_min") or 30):
            fail(429, "slow down")
        row = self.one("SELECT n, first, until, locks FROM admin_fail WHERE tag = ?1", tag)
        if row and row["until"] > t:
            self.locked(row["until"] - t)
        g = self.one("SELECT until FROM admin_fail WHERE tag = '*'")
        if g and g["until"] > t:
            self.locked(g["until"] - t)
        m = re.match(r"^Admin (\S{16,200})$", h.headers.get("authorization") or "")
        hsh = sha256hex(m.group(1)) if m else ""
        u = None
        ak = self.cfg.get("admin_key") or ""
        if m and len(ak) >= 24 and hmac.compare_digest(hsh, sha256hex(ak)):
            u = {"role": "owner", "name": "owner"}
        elif m:
            mod = self.one("SELECT id, name FROM mods WHERE key_hash = ?1", hsh)
            if mod:
                u = {"role": "mod", "name": mod["name"], "id": mod["id"]}
        if u:
            if row:
                self.run("UPDATE admin_fail SET n = 0 WHERE tag = ?1", tag)
            return u
        if not m:
            fail(401, "no key")
        self.run("DELETE FROM admin_fail WHERE until < ?1 AND first < ?2", t, t - 86400)
        fresh = not row or t - row["first"] > 15 * 60
        n = 1 if fresh else row["n"] + 1
        until, locks = 0, (row["locks"] if row else 0)
        if n >= 5:
            until = t + min(24 * 3600, 15 * 60 * 2 ** locks)
            locks += 1
        self.run("INSERT INTO admin_fail (tag, n, first, until, locks) VALUES (?1, ?2, ?3, ?4, ?5) ON CONFLICT (tag) DO UPDATE SET n = ?2, first = ?3, until = ?4, locks = ?5",
                 tag, 0 if until else n, t if (fresh or until) else row["first"], until, locks)
        if until:
            self.log({"role": "system", "name": ""}, "a client was locked out for %d min after 5 wrong keys" % round((until - t) / 60))
        a = self.one("SELECT n, first FROM admin_fail WHERE tag = '+'")
        gn = a["n"] + 1 if a and t - a["first"] <= 600 else 1
        self.run("INSERT INTO admin_fail (tag, n, first, until, locks) VALUES ('+', ?1, ?2, 0, 0) ON CONFLICT (tag) DO UPDATE SET n = ?1, first = ?2",
                 gn, t if gn == 1 else a["first"])
        if gn >= 50:
            self.run("INSERT INTO admin_fail (tag, n, first, until, locks) VALUES ('*', 0, ?1, ?2, 0) ON CONFLICT (tag) DO UPDATE SET first = ?1, until = ?2", t, t + 600)
            self.run("UPDATE admin_fail SET n = 0, first = ?1 WHERE tag = '+'", t)
            self.log({"role": "system", "name": ""}, "signing in closed for 10 min: 50 wrong keys from all clients")
        e = json_answer({"error": "wrong key"} if not until else {"error": "too many wrong keys: try again in %d min" % math.ceil((until - t) / 60), "retry": until - t},
                        429 if until else 401)
        e.delay = 0.4  # (a wrong key answers slowly; the wait is outside the lock)
        raise e

    def log(self, u, what):
        who_ = "owner" if u["role"] == "owner" else "server" if u["role"] == "system" else "mod " + u["name"]
        self.run("INSERT INTO audit (at, who, what) VALUES (?1, ?2, ?3)", now(), who_[:60], what[:300])

    @staticmethod
    def owner_only(u):
        if u["role"] != "owner":
            fail(403, "the owner's only")

    @staticmethod
    def card_id(v):
        if not isinstance(v, str) or not HEX64.match(v):
            fail(400, "bad card")
        return v

    @staticmethod
    def card_row(c):
        return {"id": c["id"], "name": name_text(c["name"]), "maker": c["maker"], "car": c["car"], "created": c["created"], "seen": c["seen"],
                "flagged": c["flagged"], "banned": c["banned"]}

    def ta_args(self, o):
        cid = self.card_id(o.get("card"))

        def n(k, hi):
            v = o.get(k)
            try:
                v = float(v)
            except (TypeError, ValueError):
                fail(400, "bad " + k)
            if not v.is_integer() or v < 0 or v > hi:
                fail(400, "bad " + k)
            return int(v)

        return {"card": cid, "course": n("course", COURSES - 1), "maker": n("maker", 63), "car": n("car", 63)}

    def relay_status(self):
        s = self.settings()
        t = now()
        day = self.one("SELECT COUNT(*) AS n, COUNT(DISTINCT card) AS cards FROM relay_log WHERE at >= ?1", t - 86400)
        hour = self.one("SELECT COUNT(*) AS n FROM relay_log WHERE at >= ?1", t - 3600)
        live = self.one("SELECT COUNT(*) AS n FROM relay_log WHERE expires > ?1", t)
        hosts = self.one("SELECT COUNT(*) AS n FROM punch_hosts WHERE seen >= ?1", t - HOST_FRESH)
        tops = self.all("SELECT card, COUNT(*) AS n FROM relay_log WHERE at >= ?1 GROUP BY card ORDER BY n DESC LIMIT 10", t - 86400)
        alerts = self.all("SELECT at, text FROM alerts ORDER BY at DESC LIMIT 30")
        block = self.relay_block(s)
        nm = lambda k: float(s.get(k) or 0)
        d = self.day
        return {
            "self_hosted": True, "punch_on": s["punch_on"] == "1", "relay_on": s["relay_on"] == "1", "relay_works": block == "", "relay_block": block,
            "auto_off": s.get("auto_off") or "", "configured": bool(self.turn()), "watched": True, "test": False,
            "webhook": bool(self.cfg.get("webhook")), "email": s.get("alert_email") or "", "email_key": bool((self.cfg.get("smtp") or {}).get("host")),
            "req_day": "%s %d %d %d" % (d[0], d[1], d[2], t), "req_warn": s.get("req_warn") or "",
            "usage_bytes": 0, "usage_at": 0, "usage_month": "", "cap_gb": nm("relay_cap_gb"), "warn_gb": s.get("relay_warn_gb") or "",
            "card_day": nm("relay_card_day"), "hour_max": nm("relay_hour_max"), "ttl": nm("relay_ttl"), "poll_s": nm("poll_s"),
            "vs_on": s.get("vs_on") != "0", "ghosts_on": s.get("ghosts_on") != "0", "ta_on": s.get("ta_on") != "0", **pace(s),
            "panic": s.get("panic") == "1" or bool(self.cfg.get("panic")), "panic_env": bool(self.cfg.get("panic")), "min_build": nm("min_build"),
            "sessions_day": day["n"], "cards_day": day["cards"], "sessions_hour": hour["n"], "live": live["n"], "hosts": hosts["n"], "tops": tops, "alerts": alerts,
        }

    LIMITS = {"relay_card_day": (0, 1000), "relay_hour_max": (0, 100000), "relay_ttl": (600, 172800), "poll_s": (1, 120), "min_build": (0, 100000),
              "list_s": (0, 600), "refresh_s": (2, 120), "lobby_s": (20, 80), "link_s": (10, 600)}
    SWITCHES = {"vs_on": "online versus (lobby browser, listing, punching, relay)", "ghosts_on": "online ghost battles", "ta_on": "online time attack"}

    def relay_set(self, b, log):
        if "alert_email" in b:
            e = str(b.get("alert_email") or "").strip()
            if e and (len(e) > 120 or not re.match(r'^[^\s@<>",;]+@[^\s@<>",;]+\.[A-Za-z]{2,}$', e)):
                fail(400, "not an email address")
            self.set_setting("alert_email", e)
            log("set the warnings email" if e else "cleared the warnings email")
        if "punch_on" in b:
            self.set_setting("punch_on", "1" if b["punch_on"] else "0")
            log("punching " + ("on" if b["punch_on"] else "off"))
        for k, what in self.SWITCHES.items():
            if k in b:
                self.set_setting(k, "1" if b[k] else "0")
                if k == "vs_on" and not b[k]:
                    self.run("DELETE FROM lobbies")
                log(what + (" on" if b[k] else " off"))
        if "list_s" in b:
            try:
                if 0 < float(b["list_s"]) < 10:
                    fail(400, "bad list_s (0, or 10 and up)")
            except (TypeError, ValueError):
                fail(400, "bad list_s")
        if "relay_on" in b:
            self.set_setting("relay_on", "1" if b["relay_on"] else "0")
            self.set_setting("auto_off", "")
            if not b["relay_on"]:
                self.run("UPDATE relay_log SET expires = ?1 WHERE expires > ?1", now())
            log("relay " + ("on" if b["relay_on"] else "off"))
        if "panic" in b:
            self.set_setting("panic", "1" if b["panic"] else "0")
            if b["panic"]:
                self.set_setting("relay_on", "0")
            log("panic ON: every online service off" if b["panic"] else "panic off: online services back")
            self.alert("PANIC switch ON: every online service answers \"disabled\" until it is turned off. The relay is off too." if b["panic"]
                       else "Panic switch off: the online services are back (the relay stays off until you turn it on).")
        for k, (lo, hi) in self.LIMITS.items():
            if k in b:
                try:
                    v = float(b[k])
                except (TypeError, ValueError):
                    fail(400, "bad " + k)
                if not math.isfinite(v) or v < lo or v > hi:
                    fail(400, "bad " + k)
                self.set_setting(k, round(v))
                log("%s = %d" % (k, round(v)))
        if "req_warn" in b:
            w = []
            for x in str(b["req_warn"]).split(","):
                try:
                    v = round(float(x.strip()))
                except ValueError:
                    continue
                if 0 < v <= 10000000:
                    w.append(str(v))
            self.set_setting("req_warn", ",".join(w[:8]))
            log("req_warn = " + ",".join(w[:8]))

    def admin(self, h, method, path, q):
        if path == "/admin" and method == "GET":
            self.admin_file("index.html", "text/html; charset=utf-8")
        if path == "/admin/app.js" and method == "GET":
            self.admin_file("app.js", "text/javascript; charset=utf-8")
        if path == "/admin/app.css" and method == "GET":
            self.admin_file("app.css", "text/css; charset=utf-8")
        if not path.startswith("/admin/api/"):
            fail(404, "no such page")
        u = self.who(h)
        call = path[len("/admin/api/"):]
        get, post = method == "GET", method == "POST"
        inp = h.json_body(4096) if post else {}
        L = lambda what: self.log(u, what)

        if get and call == "me":
            ok({"role": u["role"], "name": u["name"]})
        if get and call == "crowns":
            s, t_now = self.settings(), now()
            rows = self.all("SELECT w.area, w.since, w.defences, w.decay, c.*, g.ms, g.run_len, g.at AS run_at, g.info FROM crowns w JOIN cards c ON c.id = w.card "
                            "LEFT JOIN ghosts g ON g.card = w.card AND g.area = w.area ORDER BY w.area")
            ok({"decay_days": s.get("crown_decay_days", "15"), "crowns": [{"area": r["area"], "since": r["since"], "defences": r["defences"], "decay": r["decay"],
                            "hours": crown_hours(r, s, t_now), "ms": r["ms"], "run_len": r["run_len"], "run_at": r["run_at"],
                            "card": self.card_row(r), "info": json.loads(r["info"]) if r["info"] else None} for r in rows]})
        if get and call == "cards":
            qq = q_str(q, "q").strip()[:64]
            if q_str(q, "flagged") == "1":
                rows = self.all("SELECT * FROM cards WHERE flagged != 0 ORDER BY seen DESC LIMIT 200")
            elif re.match(r"^[0-9a-f]{6,64}$", qq):
                rows = self.all("SELECT * FROM cards WHERE id LIKE ?1 ORDER BY seen DESC LIMIT 50", qq + "%")
            else:
                f = fold(qq)
                rows = [c for c in self.all("SELECT * FROM cards ORDER BY seen DESC LIMIT 5000")
                        if not qq or f in fold(name_text(c["name"])) or qq in name_text(c["name"])][:100]
            ok({"cards": [self.card_row(c) for c in rows]})
        if get and call == "card":
            cid = self.card_id(q_str(q, "id"))
            c = self.one("SELECT * FROM cards WHERE id = ?1", cid)
            if not c:
                fail(404, "no such card")
            races = self.one("SELECT COUNT(*) AS n, SUM(won) AS w FROM races WHERE card = ?1", cid)
            ok({"card": self.card_row(c), "ghosts": [ghost_row(r) for r in self.all("SELECT * FROM ghosts WHERE card = ?1 ORDER BY area", cid)],
                "crowns": [r["area"] for r in self.all("SELECT area FROM crowns WHERE card = ?1", cid)], "races": races["n"], "wins": races["w"] or 0})
        if get and call == "run":
            cid = self.card_id(q_str(q, "card"))
            area = q_int(q, "area")
            if not (area == area and float(area).is_integer() and 0 <= area < AREAS):
                fail(400, "bad area")
            area = int(area)
            g = self.one("SELECT * FROM ghosts WHERE card = ?1 AND area = ?2", cid, area)
            z = g and self.get("runs/%s/%d" % (cid, area))
            if not z:
                fail(404, "no run")
            L("downloaded the run of %s in area %d" % (cid[:12], area))
            hd = dict(self.SECURITY)
            hd["content-disposition"] = 'attachment; filename="ghost-%s-%d.s3dxghost"' % (cid[:12], area)
            raise Answer(200, json.dumps(ghost_row(g), separators=(",", ":")).encode() + b"\0" + z, "application/octet-stream", hd)
        if get and call == "ta":
            rows = self.ta_board(q, 100, True)
            for r in rows:
                c = self.one("SELECT name FROM cards WHERE id = ?1", r["card"])
                r["cname"] = name_text(c["name"]) if c else ""
            ok({"rows": rows})
        if get and call == "ta-flagged":
            out = []
            for r in self.all("SELECT t.*, c.name AS cname FROM ta t JOIN cards c ON c.id = t.card WHERE t.flagged != 0 ORDER BY t.at DESC LIMIT 200"):
                i = json.loads(r["info"])
                out.append({"card": r["card"], "cname": name_text(r["cname"]), "course": r["course"], "maker": r["maker"], "car": r["car"], "ms": r["ms"], "when": r["at"],
                            "flagged": r["flagged"], "run_len": r["run_len"], "power": i.get("power"), "handling": i.get("handling"),
                            "sections": i.get("sections") or [], "top_kmh": i.get("top_kmh") or 0})
            ok({"rows": out})
        if get and call == "ta-run":
            k = self.ta_args({kk: q_str(q, kk) for kk in ("card", "course", "maker", "car")})
            r = self.one("SELECT * FROM ta WHERE card = ?1 AND course = ?2 AND maker = ?3 AND car = ?4", k["card"], k["course"], k["maker"], k["car"])
            z = r and self.get(self.ta_key(k["card"], k["course"], k["maker"], k["car"]))
            if not z:
                fail(404, "no run")
            head = {"card": r["card"], "course": r["course"]}
            head.update(json.loads(r["info"]))
            head.update({"maker": r["maker"], "car": r["car"], "ms": r["ms"], "run_len": r["run_len"], "run_sum": r["run_sum"], "when": r["at"]})
            L("downloaded the time attack run of %s on course %d (%d/%d)" % (k["card"][:12], k["course"], k["maker"], k["car"]))
            hd = dict(self.SECURITY)
            hd["content-disposition"] = 'attachment; filename="ta-%s-%d.s3dxghost"' % (k["card"][:12], k["course"])
            raise Answer(200, json.dumps(head, separators=(",", ":")).encode() + b"\0" + z, "application/octet-stream", hd)
        if post and call == "ta-ok":
            k = self.ta_args(inp)
            self.run("UPDATE ta SET flagged = 0 WHERE card = ?1 AND course = ?2 AND maker = ?3 AND car = ?4", k["card"], k["course"], k["maker"], k["car"])
            self.ta_cache = None
            L("passed the time of %s on course %d (%d/%d)" % (k["card"][:12], k["course"], k["maker"], k["car"]))
            ok({"ok": True})
        if post and call == "ta-report":
            k = self.ta_args(inp)
            self.run("UPDATE ta SET flagged = 2 WHERE card = ?1 AND course = ?2 AND maker = ?3 AND car = ?4", k["card"], k["course"], k["maker"], k["car"])
            self.ta_cache = None
            L("reported the time of %s on course %d: %s" % (k["card"][:12], k["course"], str(inp.get("why") or "")[:200]))
            ok({"ok": True})
        if get and call == "lobbies":
            rows = self.all("SELECT l.card, l.name, l.players, l.max, l.locked, l.build, l.seen, c.name AS cname FROM lobbies l JOIN cards c ON c.id = l.card "
                            "WHERE l.seen >= ?1 ORDER BY l.seen DESC", now() - LOBBY_TTL)
            ok({"lobbies": [{"card": r["card"], "cname": name_text(r["cname"]), "name": r["name"], "players": r["players"], "max": r["max"],
                             "locked": bool(r["locked"]), "build": r["build"], "seen": r["seen"]} for r in rows]})
        if post and call == "lobby-close":
            self.owner_only(u)
            cid = self.card_id(inp.get("card"))
            self.run("DELETE FROM lobbies WHERE card = ?1", cid)
            L("took the lobby of %s off the list" % cid[:12])
            ok({"ok": True})
        if post and call == "name-ok":
            cid = self.card_id(inp.get("card"))
            n = self.run("UPDATE cards SET flagged = 0, name_ok = name WHERE id = ?1 AND flagged = 1", cid)
            L("passed the name of %s" % cid[:12])
            ok({"ok": True, "changed": n})
        if post and call == "report":
            cid = self.card_id(inp.get("card"))
            if inp.get("drop"):
                self.owner_only(u)
                self.run("UPDATE cards SET flagged = 0 WHERE id = ?1 AND flagged = 2", cid)
                L("dropped the report on %s" % cid[:12])
            else:
                self.run("UPDATE cards SET flagged = 2 WHERE id = ?1", cid)
                L("reported %s: %s" % (cid[:12], str(inp.get("why") or "")[:200]))
            ok({"ok": True})
        if post and call == "crown-remove":
            self.owner_only(u)
            area = inp.get("area")
            if isinstance(area, bool) or not isinstance(area, int) or not 0 <= area < AREAS:
                fail(400, "bad area")
            c = self.one("SELECT card FROM crowns WHERE area = ?1", area)
            self.run("DELETE FROM crowns WHERE area = ?1", area)
            L("removed the crown of area %d%s" % (area, " from " + c["card"][:12] if c else ""))
            ok({"ok": True})
        if post and call == "crown-decay":  # hours added to (or taken from) a crown's count: its ghost weakens as if held that much longer
            self.owner_only(u)
            area, add = inp.get("area"), inp.get("add")
            if isinstance(area, bool) or not isinstance(area, int) or not 0 <= area < AREAS:
                fail(400, "bad area")
            if isinstance(add, bool) or not isinstance(add, int) or not -100000 <= add <= 100000:
                fail(400, "bad hours")
            n = self.run("UPDATE crowns SET decay = MAX(0, MIN(100000, decay + ?2)) WHERE area = ?1", area, add)
            if not n:
                fail(404, "no crown there")
            L("%s %d hours %s the crown of area %d" % ("added" if add >= 0 else "took", abs(add), "to" if add >= 0 else "from", area))
            ok({"ok": True})
        if post and call == "crown-decay-days":
            self.owner_only(u)
            d = inp.get("days")
            if d != "off" and (isinstance(d, bool) or not isinstance(d, int) or not 0 <= d <= 3650):
                fail(400, "bad days (0 to 3650, or off)")
            self.set_setting("crown_decay_days", d)
            self.gate["at"] = 0.0
            L("crowns weaken on their own %s" % ("never" if d == "off" else "after %d days" % d))
            ok({"ok": True})
        if post and call == "ta-remove":
            self.owner_only(u)
            k = self.ta_args(inp)
            r = self.one("SELECT ms FROM ta WHERE card = ?1 AND course = ?2 AND maker = ?3 AND car = ?4", k["card"], k["course"], k["maker"], k["car"])
            self.delete(self.ta_key(k["card"], k["course"], k["maker"], k["car"]))
            self.run("DELETE FROM ta WHERE card = ?1 AND course = ?2 AND maker = ?3 AND car = ?4", k["card"], k["course"], k["maker"], k["car"])
            self.ta_cache = None
            L("removed the time of %s on course %d (%d/%d)%s" % (k["card"][:12], k["course"], k["maker"], k["car"], ", %.3f s" % (r["ms"] / 1000) if r else ""))
            ok({"ok": True})
        if post and call == "delete-runs":
            self.owner_only(u)
            cid = self.card_id(inp.get("card"))
            gs = self.all("SELECT area FROM ghosts WHERE card = ?1", cid)
            for r in gs:
                self.delete("runs/%s/%d" % (cid, r["area"]))
            ta = self.all("SELECT course, maker, car FROM ta WHERE card = ?1", cid)
            for r in ta:
                self.delete(self.ta_key(cid, r["course"], r["maker"], r["car"]))
            for sql in ("DELETE FROM ghosts WHERE card = ?1", "DELETE FROM crowns WHERE card = ?1", "DELETE FROM challenges WHERE card = ?1 OR rival = ?1",
                        "DELETE FROM ta WHERE card = ?1"):
                self.run(sql, cid)
            self.ta_cache = None
            L("deleted the runs of %s (%d ghosts, %d time attack), its crowns and challenges" % (cid[:12], len(gs), len(ta)))
            ok({"ok": True, "runs": len(gs), "ta": len(ta)})
        if post and call == "ban":
            self.owner_only(u)
            cid = self.card_id(inp.get("card"))
            self.run("UPDATE cards SET banned = ?2 WHERE id = ?1", cid, 1 if inp.get("ban") else 0)
            if inp.get("ban"):
                self.run("DELETE FROM crowns WHERE card = ?1", cid)
            self.ta_cache = None
            L("%s %s" % ("banned" if inp.get("ban") else "unbanned", cid[:12]))
            ok({"ok": True})
        if get and call == "mods":
            self.owner_only(u)
            ok({"mods": self.all("SELECT id, name, created FROM mods ORDER BY id")})
        if post and call == "mod-add":
            self.owner_only(u)
            name = re.sub(r"[^\w .-]", "", str(inp.get("name") or "")).strip()[:32]
            if not name:
                fail(400, "a name, please")
            key = secrets.token_hex(24)
            self.run("INSERT INTO mods (name, key_hash, created) VALUES (?1, ?2, ?3)", name, sha256hex(key), now())
            L("made moderator " + name)
            ok({"ok": True, "key": key})
        if post and call == "mod-remove":
            self.owner_only(u)
            mid = inp.get("id")
            if isinstance(mid, bool) or not isinstance(mid, int):
                fail(400, "bad id")
            m = self.one("SELECT name FROM mods WHERE id = ?1", mid)
            self.run("DELETE FROM mods WHERE id = ?1", mid)
            L("removed moderator %s" % (m["name"] if m else mid))
            ok({"ok": True})
        if get and call == "relay":
            self.owner_only(u)
            ok(self.relay_status())
        if post and call == "relay":
            self.owner_only(u)
            self.relay_set(inp, L)
            self.gate["at"] = 0
            ok(self.relay_status())
        if post and call == "relay-test-alert":
            self.owner_only(u)
            sent = self.alert("A test warning from the admin page. If you can read this, warnings reach you.")
            L("sent a test warning")
            ok({"ok": True, "sent": sent})
        if get and call == "log":
            self.owner_only(u)
            ok({"log": self.all("SELECT at, who, what FROM audit ORDER BY id DESC LIMIT 300")})
        fail(404, "no such call")


# ---------------------------------------------------------------- HTTP

class Handler(BaseHTTPRequestHandler):
    server_version = "Super3DX-server"
    sys_version = ""
    protocol_version = "HTTP/1.1"
    timeout = 10  # (a client that stops sending, or keeps a connection idle, is dropped)
    app = None  # type: Server

    def client_ip(self):
        if self.app.cfg.get("trust_proxy"):
            f = self.headers.get("x-forwarded-for")
            if f:
                return f.split(",")[0].strip()
        return self.client_address[0]

    def body(self, limit):
        try:
            n = int(self.headers.get("content-length") or 0)
        except ValueError:
            fail(400, "bad length")
        if n > limit or n < 0:
            fail(413, "too big")
        if self.headers.get("transfer-encoding"):
            fail(411, "a length, please")
        self.body_read = True
        return self.rfile.read(n) if n else b""

    def json_body(self, limit):
        b = self.body(limit)
        try:
            v = json.loads(b.decode() or "{}")
        except (ValueError, UnicodeDecodeError):
            fail(400, "bad JSON")
        if not isinstance(v, dict):
            fail(400, "bad JSON")
        return v

    def handle_any(self, method):
        u = urlsplit(self.path)
        path = re.sub(r"/+$", "", u.path) or "/"
        q = parse_qs(u.query, keep_blank_values=True)
        self.body_read = False
        a = None
        try:
            with self.app.lock:
                self.app.route(self, method, path, q)
            a = Answer(500, b'{"error":"server error"}')
        except Answer as e:
            a = e
        except Exception:
            import traceback
            traceback.print_exc()
            a = Answer(500, b'{"error":"server error"}')
        if a.delay:
            time.sleep(a.delay)
        with self.app.lock:
            self.app.count(a.status)
        self.send_response(a.status)
        self.send_header("content-type", a.ctype)
        self.send_header("content-length", str(len(a.body)))
        self.send_header("cache-control", "no-store")
        if not self.body_read and (self.headers.get("content-length") not in (None, "", "0") or self.headers.get("transfer-encoding")):
            self.close_connection = True  # (a body left unread would be taken for the next request)
            self.send_header("connection", "close")
        for k, v in a.headers.items():
            self.send_header(k, v)
        self.end_headers()
        if method != "HEAD":
            self.wfile.write(a.body)

    def do_GET(self):
        self.handle_any("GET")

    def do_POST(self):
        self.handle_any("POST")

    def log_message(self, fmt, *args):
        if self.app.cfg.get("log_requests"):
            sys.stderr.write("%s %s\n" % (time.strftime("%H:%M:%S"), fmt % args))


class BoundedServer(ThreadingHTTPServer):
    """At most max_connections requests at once: past that a connection is closed straight away, so a flood can't make a thread each."""
    daemon_threads = True
    request_queue_size = 64

    def __init__(self, addr, handler, limit, per_ip):
        self.slots = threading.BoundedSemaphore(limit)
        self.per_ip = per_ip  # (0: no cap per address, for a server behind a proxy, where every connection comes from the proxy)
        self.by_ip = {}
        self.ip_lock = threading.Lock()
        super().__init__(addr, handler)

    def _leave(self, ip):
        with self.ip_lock:
            n = self.by_ip.get(ip, 1) - 1
            if n > 0:
                self.by_ip[ip] = n
            else:
                self.by_ip.pop(ip, None)

    def process_request(self, request, client_address):
        ip = client_address[0]
        with self.ip_lock:
            if self.per_ip and self.by_ip.get(ip, 0) >= self.per_ip:
                ip = None
            else:
                self.by_ip[ip] = self.by_ip.get(ip, 0) + 1
        if ip is None:
            self.shutdown_request(request)
            return
        if not self.slots.acquire(blocking=False):
            self._leave(ip)
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, client_address)
        except Exception:
            self.slots.release()
            self._leave(ip)
            raise

    def process_request_thread(self, request, client_address):
        try:
            super().process_request_thread(request, client_address)
        finally:
            self.slots.release()
            self._leave(client_address[0])


# ---------------------------------------------------------------- start

def data_dir(cfg):
    """The data folder: as written, or beside the config file when relative"""
    d = cfg.get("data") or "data"
    return d if os.path.isabs(d) else os.path.join(cfg.get("_dir") or HERE, d)


def load_config(path):
    if not os.path.exists(path):
        cfg = {
            "name": "My Super3DX+ server",
            "listen": "0.0.0.0",
            "port": 8790,
            "data": "data",
            "admin_key": secrets.token_hex(20),
            "trust_proxy": False,
            "webhook": "",
            "smtp": {"host": "", "port": 587, "user": "", "password": "", "from": ""},
            "turn": {"host": "", "port": 3478, "secret": ""},
            "panic": False,
            "max_connections": 64,
            "per_address": 8,
            "admin_per_min": 30,
            "log_requests": False,
        }
        with open(path, "w", encoding="utf-8") as f:
            json.dump(cfg, f, indent=2)
        print("Made %s with a new admin key in it (admin_key). Keep it private: it signs in to /admin." % path)
    with open(path, encoding="utf-8") as f:
        cfg = json.load(f)
    cfg["_dir"] = os.path.dirname(os.path.abspath(path))
    return cfg


def lan_addr(b):
    """The host's LAN address "ip:port" (private ranges only), for a joiner behind the same public address"""
    ip, port = str(b.get("lan") or ""), b.get("lan_port")
    m = re.match(r"^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$", ip)
    if not m or any(int(x) > 255 for x in m.groups()) or not isinstance(port, int) or isinstance(port, bool) or not 0 < port < 65536:
        return None
    a, b2 = int(m.group(1)), int(m.group(2))
    return ip + ":" + str(port) if a == 10 or (a == 172 and 16 <= b2 < 32) or (a == 192 and b2 == 168) else None


def backup(cfg, to):
    """The database through SQLite's own backup (whole even mid-write) to `to`, and the runs folder copied to `to`.runs"""
    import shutil
    data = data_dir(cfg)
    src = sqlite3.connect(os.path.join(data, "super3dx.db"))
    dst = sqlite3.connect(to)
    with dst:
        src.backup(dst)
    dst.close()
    src.close()
    n = 0
    for sub in ("runs", "ta"):
        if os.path.isdir(os.path.join(data, sub)):
            shutil.copytree(os.path.join(data, sub), to + ".runs/" + sub, dirs_exist_ok=True)
            n += sum(len(f) for _, _, f in os.walk(os.path.join(data, sub)))
    print("backed up to %s (and %d runs in %s.runs)" % (to, n, to))
    return 0


def load_namedb():
    global NAMEDB
    p = os.path.join(HERE, "namedb.json")
    if os.path.exists(p):
        with open(p, encoding="utf-8") as f:
            NAMEDB = json.load(f)


def main():
    ap = argparse.ArgumentParser(description="The Super3DX+ online services server")
    ap.add_argument("--config", default=os.path.join(HERE, "config.json"))
    ap.add_argument("--port", type=int, help="overrides the config's port")
    ap.add_argument("--backup", metavar="FILE", help="copies the database to FILE (safe while the server runs) and the runs beside it, then stops")
    a = ap.parse_args()
    cfg = load_config(a.config)
    if a.port:
        cfg["port"] = a.port
    if a.backup:
        return backup(cfg, a.backup)
    load_namedb()
    app = Server(cfg)
    Handler.app = app
    srv = BoundedServer((cfg.get("listen") or "0.0.0.0", int(cfg.get("port") or 8790)), Handler, int(cfg.get("max_connections") or 64),
                        0 if cfg.get("trust_proxy") else int(cfg.get("per_address") or 8))

    def cron():
        while True:
            time.sleep(300)
            try:
                with app.lock:
                    app.watch()
            except Exception as e:
                print("watch:", e, file=sys.stderr)

    threading.Thread(target=cron, daemon=True).start()
    if len(cfg.get("admin_key") or "") < 24:
        print("No admin key of 24 characters or more in the config: the admin page can't be signed in to.", file=sys.stderr)
    print("Super3DX+ server %s: \"%s\" on port %d (Ctrl+C stops it)" % (VERSION, app.name, int(cfg.get("port") or 8790)))
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    sys.exit(main())
