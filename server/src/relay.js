// Getting players through their routers (the game's src/punch.h): hole punching by room code, and the relay (Cloudflare's TURN) for when
// that fails, with its limits. Nothing here costs money but the relay, and the relay is off until the owner turns it on (admin page, Relay).
//
// Punching: the host registers the public address its game socket is seen at (STUN) under its room code and polls for joiners; a joiner
// leaves its own and gets the host's; each sends to the other. Those addresses are kept only while they are needed: a joiner's for 60 s, a
// host's till 2 minutes after its last poll (the cron sweeps them). The room code itself already carries the host's address.
//
// The relay: short-lived credentials from Cloudflare (TURN_KEY_ID, TURN_KEY_TOKEN secrets), only for a game that is registered, a few a day per
// card (relay_card_day), a few an hour for everyone (relay_hour_max). Every 5 minutes the cron reads the month's relay traffic from Cloudflare's
// analytics (CF_ACCOUNT_ID, CF_API_TOKEN with Account Analytics: Read) and warns (ALERT_WEBHOOK, a Discord or Slack webhook) at each warning
// level; at the cap it turns the relay off and revokes every credential still live. If the traffic cannot be read for an hour, the relay goes
// off too: no relay is ever given out without a known, low use. See server/RELAY.md.

import { fail, json } from "./common.js";

const DEFAULTS = {
  punch_on: "1",
  relay_on: "0", // (off until the owner turns it on)
  relay_cap_gb: "800", // under the 1,000 GB a month Cloudflare does not charge for
  relay_warn_gb: "100,400,700",
  relay_card_day: "8", // relay sessions a card may start a day
  relay_hour_max: "60", // relay sessions everyone together may start an hour
  relay_ttl: "10800", // a credential's life (s): a session; revoked at the cap
  poll_s: "2", // how often a host asks for joiners (raise it under load)
  panic: "0", // the panic switch: every /api/ call answered "disabled" (the game shows the server as online but disabled), nothing else done
  req_warn: "70000,90000", // warnings at these Worker requests in a day (UTC)
  day_limit: "100000", // the Workers plan's requests a day (UTC): the free plan stops answering at 100,000; 0 on Workers Paid, which has no daily limit
  min_build: "180", // the oldest game (its versus protocol, src/app.c VS_BUILD, sent as X-S3DX-Build) let in; older ones are told to update
  // each service's own switch (the admin page): off, its calls answer 503 {"error":"off","service":...} before anything is read or written, and the
  // game shows that service as switched off (the others keep working). versus: the lobby browser, listing, punching and the relay
  vs_on: "1",
  ghosts_on: "1",
  ta_on: "1",
  // the game's pace, sent in /api/info and the answers that use them (src/app.c gate_frame, src/lobby.c): the server browser's own refresh (s,
  // 0 = only when REFRESH is pressed), the least time between two REFRESH presses, a hosted lobby's listing refresh, an online ghost race's check
  list_s: "30",
  refresh_s: "5",
  lobby_s: "30",
  link_s: "20",
  // the crowns (common.js crownHours): a crown ghost starts to weaken once held this many days (the arcade: 2); "off": never, in any game
  crown_decay_days: "off",
};
const HOST_FRESH = 45; // (a host refreshes its registration every 30 s, and its polls mark it seen at most every 20)
const SEEN_EVERY = 20;
const JOIN_KEEP = 60;
const USAGE_STALE = 3600;
const CODE = /^[A-Za-z0-9]{8,15}$/;
const TURN_API = "https://rtc.live.cloudflare.com/v1/turn/keys/";

const now = () => Math.floor(Date.now() / 1000);

export async function settings(env) {
  const s = { ...DEFAULTS };
  const { results } = await env.DB.prepare("SELECT k, v FROM settings").all();
  for (const r of results) s[r.k] = r.v;
  return s;
}
export async function setSetting(env, k, v) {
  await env.DB.prepare("INSERT INTO settings (k, v) VALUES (?1, ?2) ON CONFLICT (k) DO UPDATE SET v = ?2").bind(k, String(v)).run();
}
// the panic switch and the oldest build let in (the admin page's Relay tab; PANIC=1 as a Worker variable too, for when the database itself is
// the cost), and the other settings with them (gate.s: the switches, the pace, punching): read at most every 30 s per Worker instance, so a server
// under a flood does one small read, not one a request
let gate = { at: 0, panic: false, min_build: 0, s: { ...DEFAULTS } };
export async function gateNow(env) {
  const t = Date.now();
  if (t - gate.at > 30000) {
    let s = { ...gate.s, panic: "0", min_build: "0" };
    if (env.PANIC !== "1") {
      try {
        s = await settings(env);
      } catch (e) {
        s = { ...gate.s, panic: gate.panic ? "1" : "0", min_build: String(gate.min_build) }; // (the database not answering: as last read)
      }
    }
    gate = { at: t, panic: env.PANIC === "1" || s.panic === "1", min_build: Number(s.min_build) || 0, s };
  }
  return gate;
}
export function gateForget() {
  gate.at = 0;
}
const live = async (env) => (await gateNow(env)).s;
export const liveSettings = live;

// which service a call belongs to (its switch: SERVICE_KEY), "" for none (/api/info, /api/hello)
const SERVICE_KEY = { versus: "vs_on", ghosts: "ghosts_on", ta: "ta_on" };
export function serviceOf(p) {
  if (p === "/api/lobbies" || p.startsWith("/api/lobby") || p.startsWith("/api/punch/") || p === "/api/relay") return "versus";
  if (p === "/api/ta" || p.startsWith("/api/ta/")) return "ta";
  if (["/api/ghost", "/api/ghosts", "/api/run", "/api/race", "/api/top", "/api/history", "/api/rematch", "/api/challenge", "/api/met", "/api/name", "/api/player", "/api/searched"].includes(p)) return "ghosts";
  return "";
}
export const serviceOn = (s, service) => !service || s[SERVICE_KEY[service]] !== "0";
// the pace the game is told (bounded again here: a hand-edited setting can't make it ask more often than this)
const clampNum = (v, lo, hi, d) => (Number.isFinite(Number(v)) && v !== "" ? Math.min(hi, Math.max(lo, Math.round(Number(v)))) : d);
export function pace(s) {
  const l = clampNum(s.list_s, 0, 600, 30);
  return {
    list_s: l > 0 && l < 10 ? 10 : l,
    refresh_s: clampNum(s.refresh_s, 2, 120, 5),
    lobby_s: clampNum(s.lobby_s, 20, 80, 30),
    link_s: clampNum(s.link_s, 10, 600, 20),
  };
}

const num = (s, k) => Number(s[k]) || 0;
const configured = (env) => !!(env.TURN_KEY_ID && env.TURN_KEY_TOKEN);
const testRelay = (env) => !configured(env) && env.TURN_TEST ? env.TURN_TEST.split("|") : null; // (local tests: "host:port|user|pass", wrangler dev only)
const watched = (env) => !!(env.CF_ACCOUNT_ID && env.CF_API_TOKEN);

// why the relay cannot be given now ("" when it can)
export function relayBlock(env, s) {
  if (s.relay_on !== "1") return s.auto_off ? "off (" + s.auto_off + ")" : "off";
  if (testRelay(env)) return "";
  if (!configured(env)) return "no TURN key set";
  if (!watched(env)) return "no analytics token set (the use could not be watched)";
  if (num(s, "usage_at") < now() - USAGE_STALE) return "the use is not known yet";
  if (num(s, "usage_bytes") >= num(s, "relay_cap_gb") * 1e9) return "the month's cap is reached";
  return "";
}

async function body(req) {
  if (Number(req.headers.get("content-length") || 0) > 512) fail(413, "too big");
  const t = await req.text();
  if (t.length > 512) fail(413, "too big");
  let v;
  try {
    v = JSON.parse(t);
  } catch {}
  if (!v || typeof v !== "object") fail(400, "bad JSON"); // (null, a number, a string: not a call)
  return v;
}
function addr(b, env) {
  const ip = String(b.ip || ""),
    port = Number(b.port);
  const m = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(ip);
  if (!m || m.slice(1).some((x) => Number(x) > 255) || !Number.isInteger(port) || port < 1 || port > 65535) return null;
  const [a, b2] = [Number(m[1]), Number(m[2])];
  if (env && env.ALLOW_LAN === "1") return { ip, port }; // (local tests only: wrangler dev's .dev.vars)
  if (a === 0 || a === 127 || a >= 224 || a === 10 || (a === 172 && b2 >= 16 && b2 < 32) || (a === 192 && b2 === 168) || (a === 169 && b2 === 254)) return null; // (only the internet's)
  return { ip, port };
}
// the host's LAN address ("ip:port", private ranges only): handed only to a joiner behind the same public address, whose router may not loop the
// public one back inside the house
function lanAddr(b) {
  const ip = String(b.lan || ""),
    port = Number(b.lan_port);
  const m = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(ip);
  if (!m || m.slice(1).some((x) => Number(x) > 255) || !Number.isInteger(port) || port < 1 || port > 65535) return null;
  const [a, b2] = [Number(m[1]), Number(m[2])];
  if (!(a === 10 || (a === 172 && b2 >= 16 && b2 < 32) || (a === 192 && b2 === 168))) return null;
  return ip + ":" + port;
}
const fromIp = (req) => req.headers.get("cf-connecting-ip") || "local";

function code(b) {
  const c = String(b.code || "");
  if (!CODE.test(c)) fail(400, "bad code");
  return c.toUpperCase();
}

// ---- punching ----
export async function punchHost(req, env, card) {
  if (!card.known) fail(403, "say hello first");
  if (card.banned) fail(403, "banned");
  const b = await body(req),
    c = code(b),
    a = addr(b, env);
  if (!a) fail(400, "bad address");
  const s = await live(env);
  if (s.punch_on !== "1") return json({ ok: false, off: true, next: 60 });
  const t = now();
  const other = await env.DB.prepare("SELECT card, pub FROM punch_hosts WHERE code = ?1 AND seen >= ?2").bind(c, t - HOST_FRESH).first();
  // (the code is the host's public address and port: a different card asking from the same public address is the same machine, its player
  // on another car or hosting again after a close or a crash, and takes the code over instead of waiting for the old entry to run out)
  if (other && other.card !== card.id && !(other.pub && other.pub === fromIp(req))) fail(409, "another game has that code");
  await env.DB.prepare(
    "INSERT INTO punch_hosts (code, card, ip, port, seen, pub, lan) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7) ON CONFLICT (code) DO UPDATE SET card = ?2, ip = ?3, port = ?4, seen = ?5, pub = ?6, lan = ?7",
  )
    .bind(c, card.id, a.ip, a.port, t, fromIp(req), lanAddr(b))
    .run();
  await env.DB.prepare("DELETE FROM punch_closed WHERE code = ?1").bind(c).run(); // (back in its lobby: listed again)
  return json({ ok: true, next: num(s, "poll_s") || 2 });
}

export async function punchPoll(req, env, card) {
  const c = code(await body(req));
  const t = now();
  // (the host's row marked seen only every SEEN_EVERY s: a poll every few seconds is then a read, not a write)
  const h = await env.DB.prepare("SELECT card, seen FROM punch_hosts WHERE code = ?1").bind(c).first();
  if (!h || h.card !== card.id) fail(404, "not registered");
  if (h.seen < t - SEEN_EVERY) await env.DB.prepare("UPDATE punch_hosts SET seen = ?3 WHERE code = ?1 AND card = ?2").bind(c, card.id, t).run();
  const { results } = await env.DB.prepare("DELETE FROM punch_joins WHERE code = ?1 RETURNING ip, port, at").bind(c).all();
  const s = await live(env);
  return json({ joins: results.filter((r) => r.at >= t - JOIN_KEEP).map((r) => ({ ip: r.ip, port: r.port })), next: num(s, "poll_s") || 2 });
}

export async function punchClose(req, env, card) {
  const c = code(await body(req));
  const { results } = await env.DB.prepare("DELETE FROM punch_hosts WHERE code = ?1 AND card = ?2 RETURNING code").bind(c, card.id).all();
  await env.DB.prepare("DELETE FROM punch_joins WHERE code = ?1").bind(c).run();
  // (the game goes on without new players, its race begun or its lobby full: out of the server browser, whose joiners would find no game here, until
  // it registers again)
  if (results.length) await env.DB.prepare("INSERT INTO punch_closed (code, at) VALUES (?1, ?2) ON CONFLICT (code) DO UPDATE SET at = ?2").bind(c, now()).run();
  return json({ ok: true });
}

export async function punchJoin(req, env, card) {
  if (!card.known) fail(403, "say hello first");
  if (card.banned) fail(403, "banned");
  const b = await body(req),
    c = code(b),
    a = b.ip ? addr(b, env) : null;
  if (b.ip && !a) fail(400, "bad address");
  const s = await settings(env);
  if (s.punch_on !== "1") fail(404, "punching is off");
  const h = await env.DB.prepare("SELECT ip, port, pub, lan FROM punch_hosts WHERE code = ?1 AND seen >= ?2").bind(c, now() - HOST_FRESH).first();
  if (!h) fail(404, "no such game");
  const same = h.lan && h.pub && h.pub === fromIp(req); // (one house: the host's LAN address too)
  if (a) {
    const n = await env.DB.prepare("SELECT COUNT(*) AS n FROM punch_joins WHERE code = ?1").bind(c).first();
    if (n.n < 20) await env.DB.prepare("INSERT INTO punch_joins (code, ip, port, at) VALUES (?1, ?2, ?3, ?4)").bind(c, a.ip, a.port, now()).run();
  }
  const out = { ip: h.ip, port: h.port, relay: relayBlock(env, s) === "" };
  if (same) [out.lan, out.lan_port] = [h.lan.split(":")[0], Number(h.lan.split(":")[1])];
  return json(out);
}

// ---- the relay ----
export async function relayGet(req, env, card) {
  if (!card.known) fail(403, "say hello first");
  if (card.banned) fail(403, "banned");
  const c = code(await body(req));
  const s = await settings(env);
  const why = relayBlock(env, s);
  if (why) fail(503, "relay " + why);
  const t = now();
  const h = await env.DB.prepare("SELECT 1 FROM punch_hosts WHERE code = ?1 AND seen >= ?2").bind(c, t - HOST_FRESH).first();
  if (!h) fail(404, "no such game");
  // (a session is a card's game: the game asks again on every try at joining, and a player whose router always needs the relay would spend the
  // day's sessions on one game's tries. Its tries at a game it has had a session for today are free)
  const mine = await env.DB.prepare(
    "SELECT COUNT(DISTINCT COALESCE(code, 'r' || rowid)) AS n, MAX(code = ?3) AS again FROM relay_log WHERE card = ?1 AND at >= ?2"
  )
    .bind(card.id, t - 86400, c)
    .first();
  if (!mine.again && mine.n >= num(s, "relay_card_day")) fail(429, "relay limit for today");
  const all = await env.DB.prepare("SELECT COUNT(DISTINCT card || ' ' || COALESCE(code, 'r' || rowid)) AS n FROM relay_log WHERE at >= ?1").bind(t - 3600).first();
  if (!mine.again && all.n >= num(s, "relay_hour_max")) {
    if (num(s, "busy_warned") < t - 3600) {
      await setSetting(env, "busy_warned", t);
      await alert(env, `Relay busy: ${all.n} sessions in the last hour (limit ${s.relay_hour_max}).`);
    }
    fail(503, "relay busy");
  }
  const ttl = Math.max(600, Math.min(172800, num(s, "relay_ttl") || 10800));
  let host, port, username, credential;
  const test = testRelay(env);
  if (test) {
    [host, port] = test[0].split(":");
    port = Number(port);
    [username, credential] = [test[1], test[2]];
  } else {
    const r = await fetch(TURN_API + env.TURN_KEY_ID + "/credentials/generate-ice-servers", {
      method: "POST",
      headers: { authorization: "Bearer " + env.TURN_KEY_TOKEN, "content-type": "application/json" },
      body: JSON.stringify({ ttl, customIdentifier: card.id.slice(0, 32) }),
    });
    if (!r.ok) {
      console.error("turn credentials", r.status, await r.text());
      fail(502, "the relay service said no");
    }
    const ice = (await r.json()).iceServers;
    const servers = Array.isArray(ice) ? ice : [ice];
    for (const sv of servers) {
      const urls = Array.isArray(sv.urls) ? sv.urls : [sv.urls];
      const u = urls.find((x) => /^turn:[^?]+:\d+\?transport=udp$/.test(x)) || urls.find((x) => /^turn:[^?]+:\d+$/.test(x));
      if (u && sv.username && sv.credential) {
        const m = /^turn:([^:?]+):(\d+)/.exec(u);
        [host, port, username, credential] = [m[1], Number(m[2]), sv.username, sv.credential];
        break;
      }
    }
    if (!username) fail(502, "the relay service gave no UDP relay");
  }
  await env.DB.prepare("INSERT INTO relay_log (card, username, at, expires, code) VALUES (?1, ?2, ?3, ?4, ?5)").bind(card.id, username, t, t + ttl, c).run();
  return json({ host, port, username, credential, ttl });
}

// ---- warnings ----
export async function alert(env, text) {
  const t = now();
  await env.DB.prepare("INSERT INTO alerts (at, text) VALUES (?1, ?2)").bind(t, text.slice(0, 500)).run();
  console.log("alert: " + text);
  const name = env.SERVER_NAME || "Super3DX+ server";
  let sent = false;
  if (env.ALERT_WEBHOOK)
    try {
      const r = await fetch(env.ALERT_WEBHOOK, {
        method: "POST",
        headers: { "content-type": "application/json" },
        body: JSON.stringify({ content: "[" + name + "] " + text, text: "[" + name + "] " + text }),
      });
      sent = r.ok;
    } catch (e) {
      console.error("webhook", String(e));
    }
  // and by email, to the address the owner set on the admin page, through Resend's API (RESEND_KEY, a free account's key; ALERT_FROM a sender
  // on a domain verified there, else Resend's test sender, which only mails the account's own address)
  const to = env.RESEND_KEY ? (await settings(env)).alert_email : "";
  if (to)
    try {
      const r = await fetch("https://api.resend.com/emails", {
        method: "POST",
        headers: { authorization: "Bearer " + env.RESEND_KEY, "content-type": "application/json" },
        body: JSON.stringify({ from: env.ALERT_FROM || name + " <onboarding@resend.dev>", to: [to], subject: "[" + name + "] warning", text: text + "\n\n(" + new Date().toISOString() + ")" }),
      });
      sent = r.ok || sent;
      if (!r.ok) console.error("email", r.status, (await r.text()).slice(0, 200));
    } catch (e) {
      console.error("email", String(e));
    }
  return sent;
}

// every credential still live revoked (the cap, or the owner's switch)
export async function revokeAll(env) {
  const { results } = await env.DB.prepare("SELECT username FROM relay_log WHERE expires > ?1").bind(now()).all();
  let n = 0;
  for (const r of results) {
    if (!configured(env)) break;
    const res = await fetch(TURN_API + env.TURN_KEY_ID + "/credentials/" + encodeURIComponent(r.username) + "/revoke", {
      method: "POST",
      headers: { authorization: "Bearer " + env.TURN_KEY_TOKEN },
    });
    if (res.ok || res.status === 404) n++;
  }
  await env.DB.prepare("UPDATE relay_log SET expires = ?1 WHERE expires > ?1").bind(now()).run();
  return n;
}

// the month's relay traffic from Cloudflare's analytics (bytes sent to the players), null when it cannot be read
async function monthBytes(env) {
  const d = new Date();
  const first = d.toISOString().slice(0, 8) + "01",
    today = d.toISOString().slice(0, 10);
  const query = `query($a: String!, $k: String!, $from: Date!, $to: Date!) { viewer { accounts(filter: { accountTag: $a }) {
    callsTurnUsageAdaptiveGroups(limit: 1, filter: { date_geq: $from, date_leq: $to, keyId: $k }) { sum { egressBytes } } } } }`;
  const r = await fetch("https://api.cloudflare.com/client/v4/graphql", {
    method: "POST",
    headers: { authorization: "Bearer " + env.CF_API_TOKEN, "content-type": "application/json" },
    body: JSON.stringify({ query, variables: { a: env.CF_ACCOUNT_ID, k: env.TURN_KEY_ID || "", from: first, to: today } }),
  });
  if (!r.ok) {
    console.error("analytics", r.status, await r.text());
    return null;
  }
  const j = await r.json();
  if (j.errors && j.errors.length) {
    console.error("analytics", JSON.stringify(j.errors));
    return null;
  }
  const g = j.data && j.data.viewer && j.data.viewer.accounts && j.data.viewer.accounts[0] && j.data.viewer.accounts[0].callsTurnUsageAdaptiveGroups;
  if (!Array.isArray(g)) return null;
  return g.length ? Number(g[0].sum.egressBytes) || 0 : 0;
}

// the Worker's requests and errors on a day (UTC; today when none is given), from the same analytics: {requests, errors}, or null when unreadable
async function dayRequests(env, date) {
  const today = date || new Date().toISOString().slice(0, 10);
  const query = `query($a: String!, $s: String!, $d: Date!) { viewer { accounts(filter: { accountTag: $a }) {
    workersInvocationsAdaptive(limit: 1, filter: { scriptName: $s, date_geq: $d, date_leq: $d }) { sum { requests errors } } } } }`;
  try {
    const r = await fetch("https://api.cloudflare.com/client/v4/graphql", {
      method: "POST",
      headers: { authorization: "Bearer " + env.CF_API_TOKEN, "content-type": "application/json" },
      body: JSON.stringify({ query, variables: { a: env.CF_ACCOUNT_ID, s: env.SCRIPT_NAME, d: today } }),
    });
    if (!r.ok) return console.error("analytics (requests)", r.status, await r.text()), null;
    const j = await r.json();
    if (j.errors && j.errors.length) return console.error("analytics (requests)", JSON.stringify(j.errors)), null;
    const g = j.data && j.data.viewer && j.data.viewer.accounts && j.data.viewer.accounts[0] && j.data.viewer.accounts[0].workersInvocationsAdaptive;
    if (!Array.isArray(g)) return null;
    return g.length ? { requests: Number(g[0].sum.requests) || 0, errors: Number(g[0].sum.errors) || 0 } : { requests: 0, errors: 0 };
  } catch (e) {
    console.error("analytics (requests)", String(e));
    return null;
  }
}

// the day's requests read and warned about (each threshold once a day; errors past 5% once a day)
async function watchRequests(env, s) {
  const today = new Date().toISOString().slice(0, 10);
  // a new day (UTC): the daily limit has reset; how the day before ended, read whole now that it is over
  const before = (s.req_day || "").split(" ")[0];
  const limit = Number(s.day_limit) || 0;
  const f = (x) => x.toLocaleString("en-US");
  if (before && before !== today && s.req_reset_told !== today) {
    await setSetting(env, "req_reset_told", today);
    const last = await dayRequests(env, before);
    const n = last ? last.requests : Number((s.req_day || "").split(" ")[1]) || 0;
    await alert(env, !limit ? `${before}: ${f(n)} requests.`
      : n >= limit ? `Daily limit reset. ${before} hit the ${f(limit)} limit.`
      : `Daily limit reset. ${before}: ${f(n)} requests, ${f(limit - n)} under the ${f(limit)} limit (${((100 * n) / limit).toFixed(1)}%).`);
  }
  const day = await dayRequests(env);
  if (!day) return;
  await setSetting(env, "req_day", `${today} ${day.requests} ${day.errors} ${now()}`);
  const [wd, wlist] = (s.req_warned || "").split(":");
  const warned = new Set(wd === today ? (wlist || "").split(",").filter(Boolean) : []);
  for (const w of (s.req_warn || "").split(",").map(Number).filter((x) => x > 0))
    if (day.requests >= w && !warned.has(String(w))) {
      warned.add(String(w));
      await alert(env, `Requests today: ${f(day.requests)} (warning at ${f(w)}${limit ? `, daily limit ${f(limit)}` : ""}).`);
    }
  if (day.requests >= 500 && day.errors / day.requests > 0.05 && !warned.has("errors")) {
    warned.add("errors");
    await alert(env, `Errors today: ${day.errors} of ${day.requests} requests (${((100 * day.errors) / day.requests).toFixed(1)}%).`);
  }
  await setSetting(env, "req_warned", today + ":" + [...warned].join(","));
}

// the cron (every 5 minutes): the use read, warned about, capped; old addresses swept
export async function watch(env) {
  const t = now();
  await env.DB.prepare("DELETE FROM punch_joins WHERE at < ?1").bind(t - JOIN_KEEP).run();
  await env.DB.prepare("DELETE FROM punch_hosts WHERE seen < ?1").bind(t - 120).run();
  await env.DB.prepare("DELETE FROM punch_closed WHERE at < ?1").bind(t - 3600).run();
  await env.DB.prepare("DELETE FROM relay_log WHERE at < ?1").bind(t - 40 * 86400).run();
  await env.DB.prepare("DELETE FROM alerts WHERE at < ?1").bind(t - 90 * 86400).run();
  const s = await settings(env);
  const month = new Date().toISOString().slice(0, 7);
  if (s.usage_month !== month) {
    await setSetting(env, "usage_month", month);
    await setSetting(env, "warned", "");
    s.warned = "";
    if (s.usage_month && s.relay_on !== "1" && s.auto_off === "the month's cap") await alert(env, `New month (${month}): the relay is still off after last month's cap.`);
  }
  if (watched(env)) await watchRequests(env, s);
  if (!watched(env) || !configured(env)) return;
  const bytes = await monthBytes(env);
  if (bytes === null) {
    const fails = num(s, "usage_fails") + 1;
    await setSetting(env, "usage_fails", fails);
    if (s.relay_on === "1" && num(s, "usage_at") < t - USAGE_STALE) {
      await setSetting(env, "relay_on", "0");
      await setSetting(env, "auto_off", "the use could not be read");
      const n = await revokeAll(env);
      await alert(env, `Relay turned off: its use could not be read for an hour. ${n} credentials revoked.`);
    } else if (fails === 3) {
      await alert(env, "Relay use could not be read 3 times in a row.");
    }
    return;
  }
  await setSetting(env, "usage_bytes", bytes);
  await setSetting(env, "usage_at", t);
  await setSetting(env, "usage_fails", 0);
  const gb = bytes / 1e9,
    cap = num(s, "relay_cap_gb");
  const warned = new Set((s.warned || "").split(",").filter(Boolean));
  for (const w of (s.relay_warn_gb || "").split(",").map(Number).filter((x) => x > 0)) {
    if (gb >= w && !warned.has(String(w))) {
      warned.add(String(w));
      await alert(env, `Relay use this month: ${gb.toFixed(1)} GB (warning at ${w} GB, cap ${cap} GB).`);
    }
  }
  await setSetting(env, "warned", [...warned].join(","));
  if (gb >= cap && s.relay_on === "1") {
    await setSetting(env, "relay_on", "0");
    await setSetting(env, "auto_off", "the month's cap");
    const n = await revokeAll(env);
    await alert(env, `Relay turned off: ${gb.toFixed(1)} GB this month reached the ${cap} GB cap. ${n} credentials revoked.`);
  }
}

// ---- the admin page's Relay tab (the owner's) ----
export async function relayStatus(env) {
  const s = await settings(env);
  const t = now();
  const day = await env.DB.prepare("SELECT COUNT(*) AS n, COUNT(DISTINCT card) AS cards FROM relay_log WHERE at >= ?1").bind(t - 86400).first();
  const hour = await env.DB.prepare("SELECT COUNT(*) AS n FROM relay_log WHERE at >= ?1").bind(t - 3600).first();
  const live = await env.DB.prepare("SELECT COUNT(*) AS n FROM relay_log WHERE expires > ?1").bind(t).first();
  const hosts = await env.DB.prepare("SELECT COUNT(*) AS n FROM punch_hosts WHERE seen >= ?1").bind(t - HOST_FRESH).first();
  const tops = (await env.DB.prepare("SELECT card, COUNT(*) AS n FROM relay_log WHERE at >= ?1 GROUP BY card ORDER BY n DESC LIMIT 10").bind(t - 86400).all()).results;
  const alerts = (await env.DB.prepare("SELECT at, text FROM alerts ORDER BY at DESC LIMIT 30").all()).results;
  const block = relayBlock(env, s);
  return {
    punch_on: s.punch_on === "1",
    relay_on: s.relay_on === "1",
    relay_works: block === "",
    relay_block: block,
    auto_off: s.auto_off || "",
    configured: configured(env),
    watched: watched(env),
    test: !!testRelay(env),
    webhook: !!env.ALERT_WEBHOOK,
    email: s.alert_email || "",
    email_key: !!env.RESEND_KEY,
    req_day: s.req_day || "",
    req_warn: s.req_warn,
    day_limit: num(s, "day_limit"),
    usage_bytes: num(s, "usage_bytes"),
    usage_at: num(s, "usage_at"),
    usage_month: s.usage_month || "",
    cap_gb: num(s, "relay_cap_gb"),
    warn_gb: s.relay_warn_gb,
    card_day: num(s, "relay_card_day"),
    hour_max: num(s, "relay_hour_max"),
    ttl: num(s, "relay_ttl"),
    poll_s: num(s, "poll_s"),
    vs_on: s.vs_on !== "0",
    ghosts_on: s.ghosts_on !== "0",
    ta_on: s.ta_on !== "0",
    ...pace(s),
    panic: s.panic === "1" || env.PANIC === "1",
    panic_env: env.PANIC === "1",
    min_build: num(s, "min_build"),
    sessions_day: day.n,
    cards_day: day.cards,
    sessions_hour: hour.n,
    live: live.n,
    hosts: hosts.n,
    tops,
    alerts,
  };
}

const LIMITS = {
  relay_cap_gb: [1, 100000],
  relay_card_day: [0, 1000],
  relay_hour_max: [0, 100000],
  relay_ttl: [600, 172800],
  poll_s: [1, 120],
  min_build: [0, 100000],
  day_limit: [0, 100000000],
  list_s: [0, 600],
  refresh_s: [2, 120],
  lobby_s: [20, 80],
  link_s: [10, 600],
};
const SWITCHES = { vs_on: "online versus (lobby browser, listing, punching, relay)", ghosts_on: "online ghost battles", ta_on: "online time attack" };
export async function relaySet(env, b, log) {
  if ("alert_email" in b) {
    const e = String(b.alert_email || "").trim();
    if (e && (e.length > 120 || !/^[^\s@<>",;]+@[^\s@<>",;]+\.[A-Za-z]{2,}$/.test(e))) fail(400, "not an email address");
    await setSetting(env, "alert_email", e);
    await log(e ? "set the warnings email" : "cleared the warnings email");
  }
  if ("punch_on" in b) await setSetting(env, "punch_on", b.punch_on ? "1" : "0"), await log(`punching ${b.punch_on ? "on" : "off"}`);
  for (const [k, what] of Object.entries(SWITCHES))
    if (k in b) {
      await setSetting(env, k, b[k] ? "1" : "0");
      if (k === "vs_on" && !b[k]) await env.DB.prepare("DELETE FROM lobbies").run(); // (the browser's list emptied: nothing listed while it is off)
      await log(`${what} ${b[k] ? "on" : "off"}`);
    }
  if ("list_s" in b && Number(b.list_s) > 0 && Number(b.list_s) < 10) fail(400, "bad list_s (0, or 10 and up)");
  if ("relay_on" in b) {
    await setSetting(env, "relay_on", b.relay_on ? "1" : "0");
    await setSetting(env, "auto_off", "");
    let n = 0;
    if (!b.relay_on) n = await revokeAll(env);
    await log(`relay ${b.relay_on ? "on" : "off"}${b.relay_on ? "" : ", " + n + " credentials revoked"}`);
  }
  if ("panic" in b) {
    await setSetting(env, "panic", b.panic ? "1" : "0");
    if (b.panic) await setSetting(env, "relay_on", "0"), await revokeAll(env);
    await log(`panic ${b.panic ? "ON: every online service off" : "off: online services back"}`);
    await alert(env, b.panic ? "Online services turned off." : "Online services back on.");
  }
  for (const [k, [lo, hi]] of Object.entries(LIMITS))
    if (k in b) {
      const v = Number(b[k]);
      if (!Number.isFinite(v) || v < lo || v > hi) fail(400, `bad ${k}`);
      await setSetting(env, k, Math.round(v));
      await log(`${k} = ${Math.round(v)}`);
    }
  if ("relay_warn_gb" in b) {
    const w = String(b.relay_warn_gb)
      .split(",")
      .map((x) => Number(x.trim()))
      .filter((x) => Number.isFinite(x) && x > 0)
      .slice(0, 8);
    await setSetting(env, "relay_warn_gb", w.join(","));
    await log(`relay_warn_gb = ${w.join(",")}`);
  }
  if ("req_warn" in b) {
    const w = String(b.req_warn)
      .split(",")
      .map((x) => Math.round(Number(x.trim())))
      .filter((x) => Number.isFinite(x) && x > 0 && x <= 100000000)
      .slice(0, 8);
    await setSetting(env, "req_warn", w.join(","));
    await log(`req_warn = ${w.join(",")}`);
  }
}
