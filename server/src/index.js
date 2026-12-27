// The Super3DX+ online services server, for Cloudflare Workers (D1 for the tables, R2 for the ghosts' runs).
// The game finds it at <address>/api/... (src/app.c online_frame, the ghost store). Every request but /api/info carries the card's token:
//   Authorization: Card <64 hex>
// The server keeps the token's SHA-256 as the card's id and never the token. It keeps no IP addresses beyond a hosted versus game's, for the
// minutes the game is open (src/relay.js), and the per-address rate limits (Cloudflare's, in memory: API_LIMIT and WRITE_LIMIT, wrangler.toml).
// A run is never trusted: its size, its time and its checksum are checked before it is kept (docs/GHOST.md).

import { admin } from "./admin.js";
import { AREAS, Answer, crownDecayColumn, crownHours, crownSince, fail, ghostRow, json, sha256hex, COURSES, taBoard, taKey } from "./common.js";
import { nameText, rude } from "./names.js";
import { addTail, servedLen } from "./runtail.js";
import { punchClose, punchHost, punchJoin, punchPoll, gateNow, liveSettings, pace, relayGet, serviceOf, serviceOn, watch } from "./relay.js";

const UPDATE_URL = "https://github.com/smolderyguest/Super3DXPlus/releases/latest";

const API = 1;
const LEVELS = 9;
const SAMPLE = 48; // bytes per sample of a run, 20 a second, after its header (src/car.c car_run_ok)
const RUN_CUT = 5401; // a run's samples when the recorder of the builds to 1.3.3 filled (270 s: 20 a second, and one)
const RUN_MAX = 4 << 20; // a run's bytes, inflated
const ZRUN_MAX = 2 << 20; // as sent

export default {
  async fetch(req, env, ctx) {
    try {
      return await route(req, env, ctx);
    } catch (e) {
      if (e instanceof Answer) return e.res;
      console.error(e && e.stack ? e.stack : String(e));
      return json({ error: "server error" }, 500);
    }
  },
  // the cron (wrangler.toml): the relay's use watched and capped, old addresses swept (src/relay.js)
  async scheduled(event, env, ctx) {
    ctx.waitUntil(watch(env));
  },
};


async function route(req, env, ctx) {
  const url = new URL(req.url);
  const p = url.pathname.replace(/\/+$/, "");
  const name = env.SERVER_NAME || "Super3DX+ server";
  if (p === "/admin" || p.startsWith("/admin/")) return admin(req, env, url, p);
  if (!p.startsWith("/api/")) return new Response("Super3DX+ server\n", { status: 404 });
  const g = await gateNow(env);
  await ipLimit(req, env, p);
  if (p === "/api/info" && req.method === "GET")
    return json({ game: "super3dx", name, api: API, min_build: g.min_build, disabled: g.panic, update: UPDATE_URL,
      vs: serviceOn(g.s, "versus"), ghosts: serviceOn(g.s, "ghosts"), ta: serviceOn(g.s, "ta"), ...pace(g.s) });
  // the panic switch: nothing done, the game told the server is disabled (503 "disabled", src/http.c); then a build too old (426 "outdated")
  if (g.panic) return json({ error: "disabled", name }, 503);
  const build = Number(req.headers.get("X-S3DX-Build") || 0);
  if (g.min_build > 0 && !(build >= g.min_build)) return json({ error: "outdated", name, min_build: g.min_build, build, update: UPDATE_URL }, 426);
  // a service switched off on the admin page: answered before the card is looked at, so it costs no database work (the game shows it as off)
  const service = serviceOf(p);
  if (!serviceOn(g.s, service)) return json({ error: "off", service, name }, 503);

  if (p === "/api/ta/all" && req.method === "GET") return taAll(req, env, ctx);
  if (p === "/api/lobbies" && req.method === "GET") return lobbyList(req, url, env, g.s); // (no card needed: the browser's list)

  const card = await auth(req, env);
  if (p === "/api/hello" && req.method === "POST") return hello(req, env, card);
  if (p === "/api/ghost" && req.method === "POST") return ghostPut(req, env, card);
  if (p === "/api/mine/delete" && req.method === "POST") return mineDelete(env, card);
  if (p === "/api/ghosts" && req.method === "GET") return ghostList(url, env, card);
  if (p === "/api/run" && req.method === "GET") return runGet(url, env);
  if (p === "/api/race" && req.method === "POST") return race(req, env, card);
  if (p === "/api/top" && req.method === "GET") return top(env, build);
  if (p === "/api/history" && req.method === "GET") return history(env, card);
  if (p === "/api/rematch" && req.method === "GET") return rematch(env, card);
  if (p === "/api/challenge" && req.method === "GET") return challenge(env, card);
  if (p === "/api/met" && req.method === "GET") return met(env, card);
  if (p === "/api/name" && req.method === "GET") return byName(url, env, card);
  if (p === "/api/player" && req.method === "GET") return player(url, env, card);
  if (p === "/api/searched" && req.method === "GET") return searched(env, card);
  if (p === "/api/lobby" && req.method === "POST") return lobbyPut(req, env, card, g.s);
  if (p === "/api/lobby/close" && req.method === "POST") return lobbyClose(env, card);
  if (p === "/api/lobby/join" && req.method === "GET") return lobbyJoin(url, env, card);
  if (p === "/api/ta" && req.method === "POST") return taPut(req, env, card);
  if (p === "/api/ta/top" && req.method === "GET") return json({ top: await taBoard(env, url, 10, false) });
  if (p === "/api/ta/run" && req.method === "GET") return taRun(url, env);
  if (p === "/api/punch/host" && req.method === "POST") return punchHost(req, env, card);
  if (p === "/api/punch/poll" && req.method === "POST") return punchPoll(req, env, card);
  if (p === "/api/punch/close" && req.method === "POST") return punchClose(req, env, card);
  if (p === "/api/punch/join" && req.method === "POST") return punchJoin(req, env, card);
  if (p === "/api/relay" && req.method === "POST") return relayGet(req, env, card);
  fail(404, "no such call");
}

// ---- the address's rate: a new card costs nothing, so the card's own limit alone does not hold anyone back. Cloudflare's rate limiting
// (wrangler.toml), counted in memory per address and never written anywhere: every call, and the calls that write (a ghost, a race, a time,
// a card, a lobby) tighter ----
const WRITES = new Set(["/api/hello", "/api/ghost", "/api/race", "/api/ta", "/api/lobby", "/api/punch/host", "/api/punch/join", "/api/relay", "/api/mine/delete"]);
async function ipLimit(req, env, p) {
  const ip = req.headers.get("cf-connecting-ip");
  if (!ip || env.ALLOW_LAN === "1") return; // (wrangler dev's local tests: .dev.vars, never set on a real server)
  if (env.API_LIMIT && !(await env.API_LIMIT.limit({ key: ip })).success) fail(429, "too many requests");
  if (env.WRITE_LIMIT && req.method === "POST" && WRITES.has(p) && !(await env.WRITE_LIMIT.limit({ key: ip })).success) fail(429, "too many requests");
}

// ---- the card: its id from its token, its rate ----

async function auth(req, env) {
  const m = /^Card ([0-9a-f]{64})$/.exec(req.headers.get("authorization") || "");
  if (!m) fail(401, "no card");
  const id = await sha256hex(m[1]);
  // the card's rate: Cloudflare's in-memory counter (CARD_LIMIT, wrangler.toml: 120 a minute), not a database write per call
  if (env.CARD_LIMIT && !(await env.CARD_LIMIT.limit({ key: id })).success) fail(429, "too many requests");
  const c = await env.DB.prepare("SELECT banned FROM cards WHERE id = ?1").bind(id).first();
  return { id, known: !!c, banned: c ? !!c.banned : false };
}

// a name as the game keeps it: five namedb.h characters, -1 past the end
function checkName(n) {
  if (!Array.isArray(n) || n.length !== 5 || !n.every((v) => Number.isInteger(v) && v >= -1 && v < 1024)) fail(400, "bad name");
  return n.join(",");
}
const int = (v, lo, hi, what) => {
  if (!Number.isInteger(v) || v < lo || v > hi) fail(400, "bad " + what);
  return v;
};

// a card made known or brought up to date; a name with a word on the list is flagged for a moderator (unless it was passed as it is)
async function putCard(env, id, name, maker, car, now) {
  const flag = rude(nameText(name)) ? 1 : 0;
  await env.DB.prepare(
    "INSERT INTO cards (id, name, maker, car, created, seen, flagged) VALUES (?1, ?2, ?3, ?4, ?5, ?5, ?6) ON CONFLICT (id) DO UPDATE SET name = ?2, maker = ?3, car = ?4, seen = ?5, " +
      "flagged = CASE WHEN flagged = 2 THEN 2 WHEN ?6 = 1 AND (name_ok IS NULL OR name_ok != ?2) THEN 1 ELSE 0 END"
  )
    .bind(id, name, maker, car, now, flag)
    .run();
}

// JSON from the game; not JSON: 400 (not the server's own error)
function parseJson(bytes) {
  try {
    const v = JSON.parse(new TextDecoder().decode(bytes));
    if (v && typeof v === "object") return v;
  } catch {}
  fail(400, "bad JSON");
}

async function body(req, max) {
  const n = Number(req.headers.get("content-length") || 0);
  if (n > max) fail(413, "too big");
  const b = new Uint8Array(await req.arrayBuffer());
  if (b.length > max) fail(413, "too big");
  return b;
}

// POST /api/hello {name, maker, car}: the card made known, or its name and car brought up to date
async function hello(req, env, card) {
  const b = parseJson(await body(req, 4096));
  const name = checkName(b.name);
  const maker = int(b.maker, 0, 63, "maker"),
    car = int(b.car, 0, 63, "car");
  const now = Math.floor(Date.now() / 1000);
  await putCard(env, card.id, name, maker, car, now);
  return json({ ok: true, id: card.id, banned: card.banned });
}

// ---- ghosts ----
const CRC = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();
function crc32(b) {
  let c = 0xffffffff;
  for (let i = 0; i < b.length; i++) c = CRC[(c ^ b[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
async function inflate(z, max) {
  const s = new Blob([z]).stream().pipeThrough(new DecompressionStream("deflate")); // (zlib's format)
  const out = [];
  let n = 0;
  try {
    for await (const part of s) {
      n += part.length;
      if (n > max) fail(400, "run too long");
      out.push(part);
    }
  } catch (e) {
    if (e instanceof Answer) throw e;
    fail(400, "run damaged"); // (not deflate data: the sender's fault, not the server's)
  }
  const b = new Uint8Array(n);
  let at = 0;
  for (const part of out) b.set(part, at), (at += part.length);
  return b;
}

// a run as the game records it (src/car.c car_run_ok): its samples, or 0 if it is not one
function runSamples(run) {
  if (run.length < 28) return 0;
  const v = new DataView(run.buffer, run.byteOffset, run.byteLength);
  const areas = v.getUint32(4, true);
  if (v.getUint32(0, true) !== 0x70426a || areas < 1 || areas > 64 || run.length < 28 + 4 * areas) return 0;
  for (let i = 0; i < areas; i++) if (v.getUint32(8 + 4 * i, true) >= 74) return 0;
  const step = v.getUint32(16 + 4 * areas, true); // (the sampling step: 3 in every run the arcade records; 0 crashes the game that races it)
  if (step < 1 || step > 60) return 0;
  const n = v.getUint32(20 + 4 * areas, true);
  if (n < 2 || n > 36000 || run.length !== 28 + 4 * areas + SAMPLE * n) return 0; // (30 minutes: the long Tokyo and Kanagawa runs take 12, and its check stays a few ms of the request's CPU)
  let sum = 0;
  for (let i = 0; i + 4 < run.length; i++) sum = (sum + run[i]) >>> 0;
  if (sum !== v.getUint32(run.length - 4, true)) return 0;
  return samplesOk(run, 24 + 4 * areas, n, v, areas, step) ? n : 0;
}

// a run a car could drive (the odometer +0 in mm, the speed +0xc in mm/s): no sample over SPEED_MAX, no jump along the road faster than it, the
// odometer keeping to the speed, and the race's average under AVG_MAX. Every arcade run (1,223) and this port's (28 distinct) pass with room:
// the fastest sample 100 m/s, the fastest average 87 m/s. A made-up run can still be fast, but not impossibly so
const SPEED_MAX = 125000, // (450 km/h)
  AVG_MAX = 95000, // (342 km/h over the whole run)
  OFF_ROAD = 25000; // (a sample whose odometer and speed differ by more: 2% at most in real runs)
function plausible(odo, spd, n, step) {
  const dt = step / 60;
  let ahead = 0,
    off = 0;
  for (let i = 0; i < n; i++) {
    if (spd[i] > SPEED_MAX || spd[i] < -SPEED_MAX) return false;
    if (i === 0) continue;
    const d = odo[i] - odo[i - 1];
    if (Math.abs(d) > SPEED_MAX * dt) return false;
    if (d > 0) ahead += d;
    if (Math.abs(d / dt - spd[i]) > OFF_ROAD) off++;
  }
  return ahead / (n * dt) <= AVG_MAX && off <= n * 0.05;
}

// the samples, as the game checks them before its replay (src/car.c samples_ok): bytes each the sum of those before it, byte j of sample i at
// j * n + i; each sample's floats finite and in range, +0x18 small, +0x1c one of the run's areas, +0x2e a small hit type. A run out of range
// crashes the game that races it
const SAMPLE_LIM = [2e9, 1e6, 1e6, 1e6, 1e3, 1e8, 1e8],
  SAMPLE_OFF = [0, 4, 8, 12, 32, 36, 40];
function samplesOk(run, at, n, v, areas, step) {
  const d = new Uint8Array(SAMPLE * n);
  let acc = 0;
  for (let i = 0; i < d.length; i++) d[i] = acc = (acc + run[at + i]) & 0xff;
  const s = new Uint8Array(SAMPLE),
    sv = new DataView(s.buffer),
    want = new Set(),
    odo = new Float64Array(n),
    spd = new Float64Array(n);
  for (let a = 0; a < areas; a++) want.add(v.getUint32(8 + 4 * a, true));
  for (let i = 0; i < n; i++) {
    for (let j = 0; j < SAMPLE; j++) s[j] = d[j * n + i];
    for (let k = 0; k < 7; k++) {
      const f = sv.getFloat32(SAMPLE_OFF[k], true);
      if (!(f > -SAMPLE_LIM[k] && f < SAMPLE_LIM[k])) return false;
    }
    const x18 = sv.getInt32(0x18, true),
      type = sv.getInt16(0x2e, true);
    if (x18 < 0 || x18 > 16 || type < 0 || type > 255 || !want.has(sv.getUint32(0x1c, true))) return false;
    odo[i] = sv.getFloat32(0, true);
    spd[i] = sv.getFloat32(12, true);
  }
  return plausible(odo, spd, n, step);
}

// the start ramps (src/ghostdb.h GHOSTDB_RAMP, by the game's ramp number): each one's area and how many routes it has. A ghost's ramp must be
// one of its area's and its route one of the ramp's: the game that races it starts it there
const RAMPS = [[0, 11], [0, 18], [0, 13], [0, 10], [1, 12], [1, 9], [2, 9], [2, 3], [2, 1], [2, 10], [3, 14], [3, 9], [3, 13], [3, 1], [5, 59], [6, 1], [6, 1], [4, 1],
  [7, 1], [7, 1], [7, 1], [7, 1]];
function rampOk(info, area) {
  const r = RAMPS[info.ramp];
  if (!r || r[0] !== area || info.route >= r[1]) fail(400, "bad ramp");
}

// the ghost's fields the server keeps and gives back (src/ghost.h), each checked
const GHOST_FIELDS = {
  ramp: [0, 21], route: [0, 255], title: [-1, 32767], cls: [0, 46], maker: [0, 63], car: [0, 63], color: [0, 63],
  ccolor: [0, 255], vinyl: [0, 255], bonnet: [0, 255], wing: [0, 255], aero: [0, 255], mirror: [0, 255], wheel: [0, 255], neon: [0, 255],
  power: [0, 24], handling: [0, 24], dress: [0, 255], wins: [0, 1e9], odo: [0, 1e9], cool_wild: [0, 255], smooth_rough: [0, 255],
};
const TUNE_MAX = 34; // power + handling: the game's full tune (24 at most each)
function ghostFields(g) {
  const info = { name: checkName(g.name).split(",").map(Number) };
  for (const [k, [lo, hi]] of Object.entries(GHOST_FIELDS)) info[k] = int(g[k] ?? 0, lo, hi, k);
  if (info.power + info.handling > TUNE_MAX) fail(400, "bad tune");
  return info;
}

// POST /api/mine/delete: the player deletes the card's own online runs (its ghosts, its time attack times, the crowns those ghosts held, its
// challenges). Only the card the token proves: no other card's id is taken.
async function mineDelete(env, card) {
  if (!card.known) return json({ ok: true, runs: 0, ta: 0 });
  const id = card.id;
  const { results } = await env.DB.prepare("SELECT area FROM ghosts WHERE card = ?1").bind(id).all();
  for (const r of results) await env.RUNS.delete(`runs/${id}/${r.area}`);
  const ta = (await env.DB.prepare("SELECT course, maker, car FROM ta WHERE card = ?1").bind(id).all()).results;
  for (const r of ta) await env.RUNS.delete(taKey(id, r.course, r.maker, r.car));
  await env.DB.batch([
    env.DB.prepare("DELETE FROM ghosts WHERE card = ?1").bind(id),
    env.DB.prepare("DELETE FROM crowns WHERE card = ?1").bind(id),
    env.DB.prepare("DELETE FROM challenges WHERE card = ?1 OR rival = ?1").bind(id),
    env.DB.prepare("DELETE FROM ta WHERE card = ?1").bind(id),
  ]);
  return json({ ok: true, runs: results.length, ta: ta.length });
}

// POST /api/ghost: the card's ghost for an area, from a race it ran just now. The body: the ghost as JSON, a 0 byte, the run (zlib).
async function ghostPut(req, env, card) {
  if (!card.known) fail(403, "say hello first");
  if (card.banned) fail(403, "banned");
  const b = await body(req, ZRUN_MAX + 8192);
  const cut = b.indexOf(0);
  if (cut < 0) fail(400, "no run");
  const g = parseJson(b.subarray(0, cut));
  const z = b.subarray(cut + 1);
  const area = int(g.area, 0, AREAS - 1, "area"),
    level = int(g.level, 0, LEVELS - 1, "level");
  const ms = int(g.ms, 10000, 3600000, "time");
  const run_len = int(g.run_len, 28, RUN_MAX, "run length"),
    run_sum = int(g.run_sum, 0, 0xffffffff, "run checksum");
  const run = await inflate(z, RUN_MAX);
  if (run.length !== run_len || crc32(run) !== run_sum) fail(400, "run damaged");
  // a run the game can drive, its samples (20 a second) against the race's time
  const samples = runSamples(run),
    want = (ms / 1000) * 20;
  if (!samples) fail(400, "not a run");
  if (samples < want * 0.9 - 20 || samples > want * 1.1 + 100) fail(400, "run does not match its time");
  const info = ghostFields(g);
  rampOk(info, area);
  const now = Math.floor(Date.now() / 1000);
  await env.RUNS.put(`runs/${card.id}/${area}`, z);
  await env.DB.prepare(
    "INSERT INTO ghosts (card, area, level, info, run_len, run_sum, zlen, ms, at) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) " +
      "ON CONFLICT (card, area) DO UPDATE SET level = ?3, info = ?4, run_len = ?5, run_sum = ?6, zlen = ?7, ms = ?8, at = ?9"
  )
    .bind(card.id, area, level, JSON.stringify(info), run_len, run_sum, z.length, ms, now)
    .run();
  return json({ ok: true });
}


// GET /api/ghosts?area=&level=: up to ten other cards' ghosts at that power level in that area, the latest hundred shuffled
async function ghostList(url, env, card) {
  const area = int(Number(url.searchParams.get("area")), 0, AREAS - 1, "area"),
    level = int(Number(url.searchParams.get("level")), 0, LEVELS - 1, "level");
  const { results } = await env.DB.prepare(
    "SELECT g.* FROM ghosts g JOIN cards c ON c.id = g.card WHERE g.area = ?1 AND g.level = ?2 AND g.card != ?3 AND c.banned = 0 ORDER BY g.at DESC LIMIT 100"
  )
    .bind(area, level, card.id)
    .all();
  for (let i = results.length - 1; i > 0; i--) {
    const j = Math.floor(Math.random() * (i + 1));
    [results[i], results[j]] = [results[j], results[i]];
  }
  return json({ ghosts: results.slice(0, 10).map(servedRow) });
}

// a ghost's row as the game is given it: its run as runGet gives it (with the stretch past the goal, src/runtail.js), whose byte sum the game
// checks (a 0 run_sum: no CRC)
function servedRow(r) {
  return { ...ghostRow(r), run_len: servedLen(r.run_len), run_sum: 0 };
}

// GET /api/run?card=&area=: a ghost's run, as it was sent with the stretch past the goal added (zlib)
async function runGet(url, env) {
  const id = url.searchParams.get("card") || "";
  if (!/^[0-9a-f]{64}$/.test(id)) fail(400, "bad card");
  const area = int(Number(url.searchParams.get("area")), 0, AREAS - 1, "area");
  const g = await env.DB.prepare("SELECT g.info, g.run_len FROM ghosts g JOIN cards c ON c.id = g.card WHERE g.card = ?1 AND g.area = ?2 AND c.banned = 0")
    .bind(id, area)
    .first();
  if (!g) fail(404, "no run");
  const o = await env.RUNS.get(`runs/${id}/${area}`);
  if (!o) fail(404, "no run");
  const run = await inflate(await o.arrayBuffer(), RUN_MAX);
  if (run.length !== g.run_len || !runSamples(run)) fail(404, "no run");
  const info = JSON.parse(g.info);
  const z = await new Response(new Blob([addTail(run, info.ramp, info.route)]).stream().pipeThrough(new CompressionStream("deflate"))).arrayBuffer();
  return new Response(z, { headers: { "content-type": "application/octet-stream", "cache-control": "no-store" } });
}

// ---- the races, the crowns, the mailbox ----
const CHALLENGE_DAYS = 30;
const CHALLENGE_KEEP = 10;
// the arcade's power levels by total tune (the game's ghost_level)
function ghostLevel(tune) {
  const top = [5, 12, 19, 24, 29, 30, 31, 32, 127];
  let l = 0;
  while (l < LEVELS - 1 && tune > top[l]) ++l;
  return l;
}

// a ghost's fields from the game, checked; the card made known (or brought up to date) with its name and car
async function takeGhost(env, card, g, now, area) {
  const info = ghostFields(g);
  rampOk(info, area);
  await putCard(env, card.id, info.name.join(","), info.maker, info.car, now);
  return info;
}

// POST /api/race: a ghost battle run just now. The body: JSON (the card's ghost as it raced, who against: opp a card or starter [a, b], won,
// metres, ms, rematch, crown: the game thought its rival held the crown; run_len, run_sum), a 0 byte, the run (zlib).
// The answer: {crown, rematch_done}.
async function race(req, env, card) {
  if (card.banned) fail(403, "banned");
  const b = await body(req, ZRUN_MAX + 8192);
  const cut = b.indexOf(0);
  if (cut < 0) fail(400, "no run");
  const g = parseJson(b.subarray(0, cut));
  const z = b.subarray(cut + 1);
  const area = int(g.area, 0, AREAS - 1, "area");
  const won = g.won ? 1 : 0;
  const metres = int(g.metres, -100000, 100000, "metres");
  const ms = int(g.ms, 10000, 3600000, "time");
  const now = Math.floor(Date.now() / 1000);
  let opp;
  if (typeof g.opp === "string") {
    if (!/^[0-9a-f]{64}$/.test(g.opp) || g.opp === card.id) fail(400, "bad rival");
    opp = g.opp;
  } else if (Array.isArray(g.starter) && g.starter.length === 2) opp = "s:" + g.starter.map((v) => int(v, 0, 0xffffffff, "starter")).join(",");
  else fail(400, "no rival");

  // the run: checked before anything is kept
  const run_len = int(g.run_len, 28, RUN_MAX, "run length"),
    run_sum = int(g.run_sum, 0, 0xffffffff, "run checksum");
  const run = await inflate(z, RUN_MAX);
  if (run.length !== run_len || crc32(run) !== run_sum) fail(400, "run damaged");
  // a run the game can drive, its samples (20 a second) against the race's time
  const samples = runSamples(run),
    want = (ms / 1000) * 20;
  if (!samples) fail(400, "not a run");
  if (samples < want * 0.9 - 20 || samples > want * 1.1 + 100) fail(400, "run does not match its time");
  const info = await takeGhost(env, card, g, now, area);
  const level = ghostLevel(info.power + info.handling);
  await crownDecayColumn(env);

  // the card's ghost in the area: this run (the latest is kept, won or lost)
  await env.RUNS.put(`runs/${card.id}/${area}`, z);
  const st = [
    env.DB.prepare(
      "INSERT INTO ghosts (card, area, level, info, run_len, run_sum, zlen, ms, at) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) " +
        "ON CONFLICT (card, area) DO UPDATE SET level = ?3, info = ?4, run_len = ?5, run_sum = ?6, zlen = ?7, ms = ?8, at = ?9"
    ).bind(card.id, area, level, JSON.stringify(info), run_len, run_sum, z.length, ms, now),
    env.DB.prepare("INSERT INTO races (card, opp, area, won, metres, at) VALUES (?1, ?2, ?3, ?4, ?5, ?6)").bind(card.id, opp, area, won, metres, now),
  ];
  // the mailbox: the beaten card may race back; a re-match won settles the one this card had
  let rematch_done = false;
  if (!opp.startsWith("s:")) {
    if (won)
      st.push(
        env.DB.prepare(
          "INSERT INTO challenges (card, rival, area, metres, at, shown) VALUES (?1, ?2, ?3, ?4, ?5, 0) ON CONFLICT (card, rival, area) DO UPDATE SET metres = ?4, at = ?5, shown = 0"
        ).bind(opp, card.id, area, metres, now)
      );
    const had = await env.DB.prepare("SELECT 1 AS x FROM challenges WHERE card = ?1 AND rival = ?2 AND area = ?3").bind(card.id, opp, area).first();
    if (won && had) {
      rematch_done = true;
      st.push(env.DB.prepare("DELETE FROM challenges WHERE card = ?1 AND rival = ?2 AND area = ?3").bind(card.id, opp, area));
    }
  }
  // the crown: taken from its holder (or, none yet, from the arcade's first holder, a starter), kept and counted when its holder's ghost wins
  const c = await env.DB.prepare("SELECT card FROM crowns WHERE area = ?1").bind(area).first();
  // Two challengers of one crown at once: the first win in takes it. The write only lands while the crown is still the raced ghost's (or, none yet,
  // still nobody's), so two wins in the same moment cannot both take it; the one too late is told who has it now (taken) and may race them for it.
  const holderRaced = c ? c.card === opp : opp.startsWith("s:") && !!g.crown;
  const raced = !!g.crown || holderRaced; // (the game raced it as the crown's ghost)
  let crownAt = -1;
  if (holderRaced && won) {
    crownAt = st.length;
    st.push(
      c
        ? env.DB.prepare("UPDATE crowns SET card = ?2, since = ?3, defences = 0, decay = 0 WHERE area = ?1 AND card = ?4").bind(area, card.id, now, opp)
        : env.DB.prepare("INSERT INTO crowns (area, card, since, defences) VALUES (?1, ?2, ?3, 0) ON CONFLICT (area) DO NOTHING").bind(area, card.id, now)
    );
  } else if (c && c.card === opp && !won) st.push(env.DB.prepare("UPDATE crowns SET defences = defences + 1 WHERE area = ?1 AND card = ?2").bind(area, opp));
  const res = await env.DB.batch(st);
  const crown = crownAt >= 0 && (res[crownAt]?.meta?.changes || 0) > 0;
  let taken = null;
  if (won && raced && !crown) {
    const now_c = await env.DB.prepare("SELECT card, since, defences, decay FROM crowns WHERE area = ?1").bind(area).first();
    if (now_c && now_c.card !== card.id && now_c.card !== opp) {
      const t = await ghostOf(env, now_c.card, area);
      if (t) {
        const hours = crownHours(now_c, await liveSettings(env), now);
        taken = { ...t, since: crownSince(now_c, hours, now, Number(req.headers.get("X-S3DX-Build") || 0)), defences: now_c.defences, hours };
      }
    }
  }
  return json({ ok: true, crown, rematch_done, taken });
}

// a card's ghost in an area, as a row for the game (null: none, or the card is banned)
async function ghostOf(env, id, area) {
  const r = await env.DB.prepare("SELECT g.* FROM ghosts g JOIN cards c ON c.id = g.card WHERE g.card = ?1 AND g.area = ?2 AND c.banned = 0").bind(id, area).first();
  return r ? servedRow(r) : null;
}
function starterRow(opp, area) {
  const [a, b] = opp.slice(2).split(",").map(Number);
  return { starter: [a, b], area };
}

// GET /api/top: the crowns, an area each (null: the arcade's first holder still has it)
async function top(env, build) {
  await crownDecayColumn(env);
  // (the holders' ghosts in the same query: one trip to the database, not one per area)
  const [{ results }, s] = await Promise.all([
    env.DB.prepare(
      "SELECT g.*, w.since AS w_since, w.defences AS w_defences, w.decay AS w_decay FROM crowns w " +
        "JOIN ghosts g ON g.card = w.card AND g.area = w.area JOIN cards c ON c.id = g.card WHERE c.banned = 0"
    ).all(),
    liveSettings(env),
  ]);
  const crowns = Array(AREAS).fill(null);
  const now = Math.floor(Date.now() / 1000);
  for (const r of results) {
    const c = { area: r.area, card: r.card, since: r.w_since, defences: r.w_defences, decay: r.w_decay };
    const hours = crownHours(c, s, now);
    crowns[c.area] = { ...servedRow(r), since: crownSince(c, hours, now, build), defences: c.defences, hours };
  }
  return json({ crowns });
}

// GET /api/history: the ghosts this card raced lately, the latest first (metres < 0: it won by so much)
async function history(env, card) {
  const { results } = await env.DB.prepare("SELECT * FROM races WHERE card = ?1 ORDER BY at DESC LIMIT 30").bind(card.id).all();
  const out = [],
    seen = new Set();
  for (const r of results) {
    if (out.length >= 10 || seen.has(r.opp)) continue;
    seen.add(r.opp);
    const g = r.opp.startsWith("s:") ? starterRow(r.opp, r.area) : await ghostOf(env, r.opp, r.area);
    if (g) out.push({ ...g, metres: r.won ? -r.metres : r.metres, when: r.at });
  }
  return json({ ghosts: out });
}

// the card's mailbox: those that beat its ghost, not beaten back yet (30 days, the newest 10)
async function mailbox(env, card) {
  const since = Math.floor(Date.now() / 1000) - CHALLENGE_DAYS * 86400;
  await env.DB.prepare("DELETE FROM challenges WHERE card = ?1 AND at < ?2").bind(card.id, since).run();
  const { results } = await env.DB.prepare("SELECT * FROM challenges WHERE card = ?1 ORDER BY at DESC LIMIT ?2").bind(card.id, CHALLENGE_KEEP).all();
  return results;
}

// GET /api/rematch: the mailbox, as ghosts to race
async function rematch(env, card) {
  const out = [];
  for (const c of await mailbox(env, card)) {
    const g = await ghostOf(env, c.rival, c.area);
    if (g) out.push({ ...g, metres: c.metres, when: c.at });
  }
  return json({ ghosts: out });
}

// GET /api/challenge: the newest challenge not shown yet (one, or none), shown now
async function challenge(env, card) {
  for (const c of await mailbox(env, card)) {
    if (c.shown) continue;
    const g = await ghostOf(env, c.rival, c.area);
    if (!g) continue;
    await env.DB.prepare("UPDATE challenges SET shown = 1 WHERE card = ?1 AND rival = ?2 AND area = ?3").bind(card.id, c.rival, c.area).run();
    return json({ ghosts: [{ ...g, metres: c.metres, when: c.at }] });
  }
  return json({ ghosts: [] });
}

// GET /api/met: the cards that raced this card's ghost lately (metres > 0: the ghost won)
async function met(env, card) {
  const { results } = await env.DB.prepare("SELECT * FROM races WHERE opp = ?1 ORDER BY at DESC LIMIT 30").bind(card.id).all();
  const out = [],
    seen = new Set();
  for (const r of results) {
    if (out.length >= 10 || seen.has(r.card)) continue;
    seen.add(r.card);
    const g = await ghostOf(env, r.card, r.area);
    if (g) out.push({ ...g, metres: r.won ? -r.metres : r.metres, when: r.at });
  }
  return json({ ghosts: out });
}

// a card's ghosts, an area each
async function ghostsOf(env, id) {
  const { results } = await env.DB.prepare("SELECT g.* FROM ghosts g JOIN cards c ON c.id = g.card WHERE g.card = ?1 AND c.banned = 0 ORDER BY g.area").bind(id).all();
  return results.map(servedRow);
}

// GET /api/name?name=a,b,c,d,e: the players called so (each one's first area's ghost)
async function byName(url, env, card) {
  const name = checkName((url.searchParams.get("name") || "").split(",").map(Number));
  const { results } = await env.DB.prepare("SELECT id FROM cards WHERE name = ?1 AND id != ?2 AND banned = 0 ORDER BY seen DESC LIMIT 10").bind(name, card.id).all();
  const out = [];
  for (const c of results) {
    const g = (await ghostsOf(env, c.id))[0];
    if (g) out.push(g);
  }
  return json({ ghosts: out });
}

// GET /api/player?card=&found=1: a player's ghosts, an area each (found: remembered for /api/searched)
async function player(url, env, card) {
  const id = url.searchParams.get("card") || "";
  if (!/^[0-9a-f]{64}$/.test(id)) fail(400, "bad card");
  const out = await ghostsOf(env, id);
  if (out.length && url.searchParams.get("found") === "1")
    await env.DB.prepare("INSERT INTO found (card, target, at) VALUES (?1, ?2, ?3) ON CONFLICT (card, target) DO UPDATE SET at = ?3")
      .bind(card.id, id, Math.floor(Date.now() / 1000))
      .run();
  return json({ ghosts: out });
}

// GET /api/searched: the players this card found by name lately
async function searched(env, card) {
  const { results } = await env.DB.prepare("SELECT target FROM found WHERE card = ?1 ORDER BY at DESC LIMIT 10").bind(card.id).all();
  const out = [];
  for (const f of results) {
    const g = (await ghostsOf(env, f.target))[0];
    if (g) out.push(g);
  }
  return json({ ghosts: out });
}


// ---- time attack ----
const TA_FLAG = 0.03; // a time this much faster than the course's best so far (any car) is flagged for a moderator

// POST /api/ta: a time attack run, as /api/ghost's (the ghost as JSON with course and ms, a 0 byte, the run). Kept when it is the card's best on
// that course in that car.
async function taPut(req, env, card) {
  if (!card.known) fail(403, "say hello first");
  if (card.banned) fail(403, "banned");
  const b = await body(req, ZRUN_MAX + 8192);
  let cut = b.indexOf(0);
  const sentRun = cut >= 0;
  if (!sentRun) cut = b.length;
  const g = parseJson(b.subarray(0, cut));
  let z = sentRun ? b.subarray(cut + 1) : null;
  const course = int(g.course, 0, COURSES - 1, "course");
  const ms = int(g.ms, 10000, 3600000, "time");
  const info = ghostFields(g);
  // the section times (ms each) add up to the time, the top speed is a car's
  const sections = Array.isArray(g.sections) ? g.sections.slice(0, 8).map((v) => int(v, 0, 3600000, "section")) : [];
  if (sections.length && Math.abs(sections.reduce((a, v) => a + v, 0) - ms) > 50 + 10 * sections.length) fail(400, "sections do not add up");
  info.sections = sections;
  info.top_kmh = int(g.top_kmh ?? 0, 0, 500, "top speed");
  const old = await env.DB.prepare("SELECT ms FROM ta WHERE card = ?1 AND course = ?2 AND maker = ?3 AND car = ?4").bind(card.id, course, info.maker, info.car).first();
  if (old && old.ms <= ms) return json({ ok: true, kept: false, best: old.ms, ...(await taPlace(env, card.id, course, info.maker, info.car)) });
  let run_len = 0,
    run_sum = 0;
  let hasRun = sentRun;
  if (sentRun) {
    run_len = int(g.run_len, 28, RUN_MAX, "run length");
    run_sum = int(g.run_sum, 0, 0xffffffff, "run checksum");
    const run = await inflate(z, RUN_MAX);
    if (run.length !== run_len || crc32(run) !== run_sum) fail(400, "run damaged");
    const samples = runSamples(run),
      want = (ms / 1000) * 20;
    if (!samples) fail(400, "not a run");
    // (the builds to 1.3.3 stop recording at 270 s, a full 5401 samples: a longer time keeps without its run, as a time sent with none does)
    if (samples === RUN_CUT && ms > 270000) (hasRun = false), (z = null), (run_len = run_sum = 0);
    else if (samples < want * 0.9 - 20 || samples > want * 1.1 + 100) fail(400, "run does not match its time");
  }
  const best = await env.DB.prepare("SELECT MIN(ms) AS ms FROM ta WHERE course = ?1 AND flagged = 0").bind(course).first();
  const flagged = best && best.ms && ms < best.ms * (1 - TA_FLAG) ? 1 : 0;
  const now = Math.floor(Date.now() / 1000);
  if (hasRun) await env.RUNS.put(taKey(card.id, course, info.maker, info.car), z);
  else await env.RUNS.delete(taKey(card.id, course, info.maker, info.car)); // (an older run of a slower time goes)
  await env.DB.prepare(
    "INSERT INTO ta (card, course, maker, car, ms, info, run_len, run_sum, zlen, at, flagged) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11) " +
      "ON CONFLICT (card, course, maker, car) DO UPDATE SET ms = ?5, info = ?6, run_len = ?7, run_sum = ?8, zlen = ?9, at = ?10, flagged = ?11"
  )
    .bind(card.id, course, info.maker, info.car, ms, JSON.stringify(info), run_len, run_sum, z ? z.length : 0, now, flagged)
    .run();
  if (!flagged) await caches.default.delete(new Request(new URL("/api/ta/all", req.url).toString())); // (the ranking as it is now, for the next one asking)
  return json({ ok: true, kept: true, flagged: !!flagged, ...(flagged ? {} : await taPlace(env, card.id, course, info.maker, info.car)) });
}

// where a card's bests stand on a course's board, for the game's notice after a run: rank of of (its best in any car), car_rank of car_of (its best
// in this car, among the cards with a time in it: the "model ranking"). Flagged times and banned cards left out; none when it has no time there.
async function taPlace(env, id, course, maker, car) {
  const m = await env.DB.prepare("SELECT (SELECT MIN(ms) FROM ta WHERE card = ?1 AND course = ?2 AND flagged = 0) AS mine, (SELECT ms FROM ta WHERE card = ?1 AND course = ?2 AND maker = ?3 AND car = ?4 AND flagged = 0) AS mine_car").bind(id, course, maker, car).first();
  if (!m || m.mine == null) return {};
  const r = await env.DB.prepare(
    "SELECT COUNT(DISTINCT t.card) AS n, COUNT(DISTINCT CASE WHEN t.ms < ?5 AND t.card != ?1 THEN t.card END) AS a, " +
      "COUNT(DISTINCT CASE WHEN t.maker = ?3 AND t.car = ?4 THEN t.card END) AS cn, COUNT(DISTINCT CASE WHEN t.maker = ?3 AND t.car = ?4 AND t.ms < ?6 AND t.card != ?1 THEN t.card END) AS ca " +
      "FROM ta t JOIN cards c ON c.id = t.card WHERE t.course = ?2 AND t.flagged = 0 AND c.banned = 0"
  )
    .bind(id, course, maker, car, m.mine, m.mine_car ?? 0)
    .first();
  const o = { rank: r.a + 1, of: r.n };
  if (m.mine_car != null) Object.assign(o, { car_rank: r.ca + 1, car_of: r.cn });
  return o;
}

// GET /api/ta/run?card=&course=&maker=&car=: a ranked run (zlib)
async function taRun(url, env) {
  const q = url.searchParams;
  const card = q.get("card") || "";
  if (!/^[0-9a-f]{64}$/.test(card)) fail(400, "bad card");
  const course = int(Number(q.get("course")), 0, COURSES - 1, "course"),
    maker = int(Number(q.get("maker")), 0, 63, "maker"),
    car = int(Number(q.get("car")), 0, 63, "car");
  const o = await env.RUNS.get(taKey(card, course, maker, car));
  if (!o) fail(404, "no run");
  return new Response(o.body, { headers: { "content-type": "application/octet-stream", "cache-control": "no-store" } });
}

// GET /api/ta/all: every course's top ten (no card needed: the ranking screen's), kept a minute in Cloudflare's cache
async function taAll(req, env, ctx) {
  const key = new Request(new URL("/api/ta/all", req.url).toString());
  const cache = caches.default;
  const hit = await cache.match(key);
  if (hit) return hit;
  const { results } = await env.DB.prepare(
    "SELECT * FROM (SELECT t.course, t.card, t.maker, t.car, t.ms, t.info, t.at, ROW_NUMBER() OVER (PARTITION BY t.course, t.card ORDER BY t.ms, t.at) AS rn " +
      "FROM ta t JOIN cards c ON c.id = t.card WHERE c.banned = 0 AND t.flagged = 0) WHERE rn = 1 ORDER BY course, ms, at"
  ).all();
  const rows = [],
    per = new Map();
  for (const r of results) {
    const n = per.get(r.course) || 0;
    if (n >= 10) continue;
    per.set(r.course, n + 1);
    const i = JSON.parse(r.info);
    rows.push({ course: r.course, ms: r.ms, name: i.name, maker: r.maker, car: r.car, power: i.power, handling: i.handling, cls: i.cls });
  }
  const res = new Response(JSON.stringify({ rows }), { headers: { "content-type": "application/json", "cache-control": "public, max-age=60" } });
  if (ctx) ctx.waitUntil(cache.put(key, res.clone()));
  return res;
}

// ---- the server browser: versus lobbies a host chose to list ----
const LOBBY_TTL = 90; // s without a refresh (the game refreshes every 30)
// the game's versus protocol now (src/app.c VS_BUILD): an older build is told to update (426) instead of seeing an empty list. Raise it with VS_BUILD.
const VS_BUILD_NOW = 182;
const LOBBY_NAME = /^[ -~]{1,24}$/; // (the game's font: plain characters)
const ROOM_CODE = /^[0-9A-Za-z.:-]{4,21}$/;

// POST /api/lobby {name, code, players, max, locked, build}: the card's lobby listed, or refreshed
async function lobbyPut(req, env, card, s) {
  if (!card.known) fail(403, "say hello first");
  if (card.banned) fail(403, "banned");
  const b = parseJson(await body(req, 2048));
  let name = String(b.name || "").trim();
  if (!LOBBY_NAME.test(name)) fail(400, "bad name");
  if (rude(name)) name = "PLAYER"; // (the card's name is looked at too, below: a flagged one shows as PLAYER)
  const code = String(b.code || "");
  if (!ROOM_CODE.test(code)) fail(400, "bad code");
  const max = int(b.max ?? 4, 2, 4, "max"),
    players = int(b.players ?? 1, 1, max, "players"),
    build = int(b.build, 1, 100000, "build");
  if (build < VS_BUILD_NOW) fail(426, "update the game");
  const now = Math.floor(Date.now() / 1000);
  const id = [...crypto.getRandomValues(new Uint8Array(8))].map((x) => x.toString(16).padStart(2, "0")).join("");
  const [lat, lon] = place(req);
  await env.DB.prepare(
    "INSERT INTO lobbies (card, id, name, code, players, max, locked, build, seen, lat, lon) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11) " +
      "ON CONFLICT (card) DO UPDATE SET name = ?3, code = ?4, players = ?5, max = ?6, locked = ?7, build = ?8, seen = ?9, lat = ?10, lon = ?11"
  )
    .bind(card.id, id, name, code, players, max, b.locked ? 1 : 0, build, now, lat, lon)
    .run();
  if (Math.random() < 0.1) await env.DB.prepare("DELETE FROM lobbies WHERE seen < ?1").bind(now - LOBBY_TTL).run(); // (the gone ones swept now and then)
  const row = await env.DB.prepare("SELECT id FROM lobbies WHERE card = ?1").bind(card.id).first();
  return json({ ok: true, id: row.id, refresh: pace(s).lobby_s });
}

async function lobbyClose(env, card) {
  await env.DB.prepare("DELETE FROM lobbies WHERE card = ?1").bind(card.id).run();
  return json({ ok: true });
}

// a request's rough place: Cloudflare's guess of its city, rounded to a whole degree (about 100 km); [null, null] unknown
function place(req) {
  const c = req.cf || {},
    lat = Number(c.latitude),
    lon = Number(c.longitude);
  return Number.isFinite(lat) && Number.isFinite(lon) && (lat || lon) ? [Math.round(lat), Math.round(lon)] : [null, null];
}

// an estimated round trip between two places, ms: light in fibre (~200 km/ms) over a route half again as long as the great circle, both ways, and
// 15 ms of the two homes' own lines; null when either place is unknown. Only an estimate: the host's address is never given out to measure it.
function pingGuess(a, b) {
  if (a[0] === null || b[0] === null) return null;
  const r = Math.PI / 180,
    dl = (b[0] - a[0]) * r,
    dn = (b[1] - a[1]) * r;
  const h = Math.sin(dl / 2) ** 2 + Math.cos(a[0] * r) * Math.cos(b[0] * r) * Math.sin(dn / 2) ** 2;
  const km = 2 * 6371 * Math.asin(Math.min(1, Math.sqrt(h)));
  return Math.round(15 + (km * 1.5 * 2) / 200);
}

// (a lobby whose host let its room code go, its race begun or its lobby full: src/relay.js punchClose; the lobby's code has dashes, the punch code not.
// And one whose host has gone quiet, its lobby and its registration both 45 s without a word (relay.js HOST_FRESH; the cron sweeps the registration
// at 120 s, after the lobby's 90): a game closed or cut off without leaving the list, where a joiner would find no game)
const BUSY =
  "AND NOT EXISTS (SELECT 1 FROM punch_closed p WHERE p.code = REPLACE(UPPER(l.code), '-', '')) " +
  "AND NOT (l.seen < CAST(strftime('%s', 'now') AS INTEGER) - 45 AND EXISTS (SELECT 1 FROM punch_hosts h WHERE h.code = REPLACE(UPPER(l.code), '-', '') " +
  "AND h.seen < CAST(strftime('%s', 'now') AS INTEGER) - 45)) ";

// GET /api/lobbies?build=: the lobbies of that build (a game of another can't join them), the lowest estimated ping first, full ones last; no codes
async function lobbyList(req, url, env, s) {
  const build = Number(url.searchParams.get("build"));
  if (!Number.isInteger(build)) fail(400, "bad build");
  if (build < VS_BUILD_NOW) fail(426, "update the game");
  const now = Math.floor(Date.now() / 1000);
  const { results } = await env.DB.prepare(
    "SELECT l.id, l.name, c.flagged, l.players, l.max, l.locked, l.lat, l.lon FROM lobbies l JOIN cards c ON c.id = l.card WHERE l.build = ?1 AND l.seen >= ?2 AND c.banned = 0 " +
      BUSY + "ORDER BY l.seen DESC LIMIT 500"
  )
    .bind(build, now - LOBBY_TTL)
    .all();
  const me = place(req);
  // (the host's card name; one flagged for a moderator is not shown until passed)
  const rows = results.map((r) => ({ id: r.id, name: r.flagged === 1 ? "PLAYER" : r.name, players: r.players, max: r.max, locked: !!r.locked, ping: pingGuess(me, [r.lat, r.lon]) }));
  const key = (x) => [x.players >= x.max ? 1 : 0, x.ping === null ? 1e9 : x.ping];
  rows.sort((a, b) => {
    const ka = key(a), kb = key(b);
    return ka[0] - kb[0] || ka[1] - kb[1];
  });
  const { list_s, refresh_s } = pace(s);
  return json({ lobbies: rows.slice(0, 50), list_s, refresh_s });
}

// GET /api/lobby/join?id=: the room code to join a listed lobby by
async function lobbyJoin(url, env, card) {
  if (!card.known) fail(403, "say hello first"); // (a host's address only to a card that has said hello, not to any made-up token)
  if (card.banned) fail(403, "banned");
  const id = url.searchParams.get("id") || "";
  if (!/^[0-9a-f]{16}$/.test(id)) fail(400, "bad id");
  const r = await env.DB.prepare("SELECT code, players, max FROM lobbies l WHERE id = ?1 AND seen >= ?2 " + BUSY)
    .bind(id, Math.floor(Date.now() / 1000) - LOBBY_TTL)
    .first();
  if (!r) fail(404, "gone");
  if (r.players >= r.max) fail(409, "full");
  return json({ code: r.code });
}
