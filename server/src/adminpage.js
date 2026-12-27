// The admin page's files (src/admin.js serves them). Plain DOM, no libraries; text from the database only ever goes in as textContent.

export const PAGE = `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="robots" content="noindex">
<title>Super3DX+ server admin</title>
<link rel="stylesheet" href="/admin/app.css">
<script src="/admin/app.js" defer></script>
</head>
<body>
<header><h1>Super3DX+ server admin</h1><span id="who"></span><button id="out" hidden>Sign out</button></header>
<main id="main"></main>
</body>
</html>
`;

export const STYLE = `
:root { color-scheme: light dark; --line: #8884; --accent: #e8711c; }
* { box-sizing: border-box; }
body { margin: 0; font: 15px/1.45 system-ui, sans-serif; }
header { display: flex; gap: 1em; align-items: center; padding: .6em 1.2em; border-bottom: 1px solid var(--line); }
header h1 { font-size: 1.1em; margin: 0; flex: 1; }
main { padding: 1em 1.2em; max-width: 1100px; }
nav { display: flex; gap: .4em; margin-bottom: 1em; flex-wrap: wrap; }
nav button.on { background: var(--accent); color: #fff; border-color: var(--accent); }
button { font: inherit; padding: .3em .8em; border: 1px solid var(--line); border-radius: 6px; background: none; cursor: pointer; }
button.danger { border-color: #c33; color: #c33; }
select { font: inherit; padding: .3em .5em; border: 1px solid var(--line); border-radius: 6px; background: none; color: inherit; }
select option { background: Canvas; color: CanvasText; }
input { font: inherit; padding: .3em .5em; border: 1px solid var(--line); border-radius: 6px; }
table { border-collapse: collapse; width: 100%; }
th, td { text-align: left; padding: .35em .5em; border-bottom: 1px solid var(--line); vertical-align: top; }
th { font-weight: 600; font-size: .9em; opacity: .8; }
td .acts { display: flex; gap: .3em; flex-wrap: wrap; }
.mono { font-family: ui-monospace, monospace; font-size: .9em; }
.note { opacity: .75; margin: .5em 0 1em; }
.err { color: #c33; }
.key { padding: .6em; border: 1px dashed var(--accent); margin: .6em 0; word-break: break-all; }
.meter { width: 30em; max-width: 100%; }
.tag { font-size: .8em; padding: 0 .4em; border-radius: 4px; border: 1px solid var(--line); margin-left: .3em; }
.tag.bad { border-color: #c33; color: #c33; }
`;

export const SCRIPT = `"use strict";
const AREAS = ["C1", "New Belt Line", "Wangan", "Yokohane", "Nagoya", "Osaka", "Hakone", "Fukuoka"];
const COURSES = ["C1 Inner", "C1 Outer", "New Belt Line CCW", "New Belt Line CW", "Wangan", "Yokohane", "Nagoya", "Osaka", "Fukuoka", "Hakone", "Tokyo",
  "Kanagawa", "Wangan Eastbound", "Yokohane Downward", "Hakone Inbound", "Hakone Outbound"];
const CARS = /*CARS*/[];
const carName = (m, c) => (CARS[m] && CARS[m][c]) || m + "/" + c;
let taCourse = 0, taCar = "";
const main = document.getElementById("main");
let key = sessionStorage.getItem("key") || "", me = null, tab = "crowns";

function el(tag, attrs, ...kids) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs || {})) {
    if (k === "on") for (const [ev, f] of Object.entries(v)) e.addEventListener(ev, f);
    else if (k === "class") e.className = v;
    else e.setAttribute(k, v);
  }
  for (const k of kids.flat()) if (k != null) e.append(k instanceof Node ? k : document.createTextNode(String(k)));
  return e;
}
const when = (t) => (t ? new Date(t * 1000).toLocaleString() : "");
const time = (ms) => (ms ? Math.floor(ms / 60000) + "'" + String(((ms % 60000) / 1000).toFixed(3)).padStart(6, "0") + '"' : "");
const short = (id) => id.slice(0, 12);

async function api(path, body) {
  const r = await fetch("/admin/api/" + path, {
    method: body ? "POST" : "GET",
    headers: Object.assign({ authorization: "Admin " + key }, body ? { "content-type": "application/json" } : {}),
    body: body ? JSON.stringify(body) : undefined,
  });
  if (r.status === 401) { signOut(); throw new Error("signed out"); }
  if (r.status === 429) { const j = await r.json().catch(() => ({})); if (!me) { key = ""; login(j.error || "Too many tries: wait a while."); } throw new Error(j.error || "too many tries"); }
  const ct = r.headers.get("content-type") || "";
  if (!ct.includes("json")) { if (!r.ok) throw new Error("HTTP " + r.status); return r; }
  const j = await r.json();
  if (!r.ok) throw new Error(j.error || "HTTP " + r.status);
  return j;
}

function signOut() {
  key = ""; me = null; sessionStorage.removeItem("key");
  document.getElementById("who").textContent = "";
  document.getElementById("out").hidden = true;
  login();
}
document.getElementById("out").addEventListener("click", signOut);

function login(msg) {
  const input = el("input", { type: "password", placeholder: "admin or moderator key", autocomplete: "current-password", size: "50" });
  const go = async () => {
    key = input.value.trim();
    try {
      me = await api("me");
      sessionStorage.setItem("key", key);
      document.getElementById("who").textContent = me.role === "owner" ? "owner" : "moderator " + me.name;
      document.getElementById("out").hidden = false;
      show();
    } catch (e) { if (!/too many|slow down/.test(e.message)) login(e.message === "signed out" ? "That key is not one of this server's." : e.message); }
  };
  input.addEventListener("keydown", (e) => { if (e.key === "Enter") go(); });
  main.replaceChildren(el("p", {}, "Sign in with the owner's key (the server's ADMIN_KEY, or admin_key in a self-hosted server's config.json) or a moderator's key."), input, " ", el("button", { on: { click: go } }, "Sign in"),
    msg ? el("p", { class: "err" }, msg) : null);
  input.focus();
}

function nav() {
  const tabs = [["crowns", "Crowns"], ["ta", "Time attack"], ["lobbies", "Lobbies"], ["names", "To look at"], ["cards", "Cards"]];
  if (me.role === "owner") tabs.push(["relay", "Relay"], ["mods", "Moderators"], ["log", "Log"]);
  return el("nav", {}, tabs.map(([t, label]) => el("button", { class: t === tab ? "on" : "", on: { click: () => { tab = t; show(); } } }, label)));
}

async function act(what, path, body, ask) {
  if (ask && !confirm(ask)) return;
  try { await api(path, body); show(); } catch (e) { alert(what + ": " + e.message); }
}
async function download(card, area) {
  try {
    const r = await api("run?card=" + card + "&area=" + area);
    const b = await r.blob();
    const a = el("a", { href: URL.createObjectURL(b), download: "ghost-" + short(card) + "-" + area + ".s3dxghost" });
    document.body.append(a); a.click(); a.remove();
  } catch (e) { alert("Download: " + e.message); }
}

function cardCell(c) {
  return el("span", {}, el("a", { href: "#", on: { click: (e) => { e.preventDefault(); openCard(c.id); } } }, c.name || "(no name)"),
    c.banned ? el("span", { class: "tag bad" }, "banned") : null, c.flagged === 1 ? el("span", { class: "tag" }, "name") : null,
    c.flagged === 2 ? el("span", { class: "tag bad" }, "reported") : null, el("div", { class: "mono" }, short(c.id)));
}
function cardActs(c) {
  const owner = me.role === "owner";
  return el("div", { class: "acts" },
    c.flagged === 1 ? el("button", { on: { click: () => act("Pass", "name-ok", { card: c.id }) } }, "Name is fine") : null,
    c.flagged !== 2 ? el("button", { on: { click: () => { const why = prompt("Report to the owner: why?"); if (why) act("Report", "report", { card: c.id, why }); } } }, "Report") : null,
    owner && c.flagged === 2 ? el("button", { on: { click: () => act("Drop", "report", { card: c.id, drop: true }) } }, "Drop report") : null,
    owner ? el("button", { class: "danger", on: { click: () => act("Delete", "delete-runs", { card: c.id }, "Delete every run of " + (c.name || short(c.id)) + ", its crowns and its challenges? This cannot be undone.") } }, "Delete runs") : null,
    owner ? el("button", { class: "danger", on: { click: () => act("Ban", "ban", { card: c.id, ban: !c.banned }, c.banned ? null : "Ban " + (c.name || short(c.id)) + "? Its runs stop being served and its crowns go back.") } }, c.banned ? "Unban" : "Ban") : null);
}

async function show() {
  main.replaceChildren(nav(), el("p", {}, "Loading..."));
  try {
    const body = await ({ crowns: showCrowns, ta: showTa, lobbies: showLobbies, relay: showRelay, names: showLook, cards: () => showCards(false), mods: showMods, log: showLog }[tab])();
    main.replaceChildren(nav(), body);
  } catch (e) { if (e.message !== "signed out") main.replaceChildren(nav(), el("p", { class: "err" }, e.message)); }
}

async function showCrowns() {
  const { crowns, decay_days } = await api("crowns");
  const by = new Map(crowns.map((c) => [c.area, c]));
  const owner = me.role === "owner";
  // decay: the game's crown ghost weakens with the hours its crown has been held (the arcade's: from 48 h to 288 h), counted from decay_days on
  const weak = (h) => h <= 48 ? "full strength" : h >= 288 ? "weakest" : Math.round((h - 48) / 2.4) + "% weakened";
  const setDays = () => {
    const v = prompt("Crowns start to weaken after how many days held? (0 to 3650, or off: no crown weakens, in any version of the game)", decay_days);
    if (v === null) return;
    const t = v.trim().toLowerCase();
    act("Decay", "crown-decay-days", { days: t === "off" ? "off" : Number(t) });
  };
  return el("div", {}, el("p", { class: "note" }, "An area with no holder is still the arcade's first holder's. Download a run to race it with the game's MT3DX_GHOST_REVIEW switch."),
    el("p", {}, decay_days === "off" ? "Crown decay is off: no crown's ghost weakens, the hours added here included. " :
      "A crown's ghost weakens a little each hour from 2 days held to 12 (as the arcade's), counted from " + decay_days + " days held. ",
      owner ? el("button", { on: { click: setDays } }, "Change") : null),
    el("table", {}, el("tr", {}, ["Area", "Holder", "Since", "Defences", "Decay", "Run", ""].map((h) => el("th", {}, h))),
      AREAS.map((name, a) => {
        const c = by.get(a);
        if (!c) return el("tr", {}, el("td", {}, name), el("td", { colspan: "6", class: "note" }, "the arcade's first holder"));
        const decay = (add, label, ask) => el("button", { on: { click: () => act("Decay", "crown-decay", { area: a, add }, ask) } }, label);
        return el("tr", {}, el("td", {}, name), el("td", {}, cardCell(c.card)), el("td", {}, when(c.since)), el("td", {}, c.defences),
          el("td", {}, c.hours + " h: " + weak(c.hours), el("div", { class: "note" }, c.decay ? c.decay + " h added here" : ""),
            owner ? el("div", { class: "acts" }, decay(24, "+1 day"), decay(120, "+5 days"), c.decay ? decay(-c.decay, "Undo", "Take back the " + c.decay + " hours added to the " + name + " crown?") : null) : null),
          el("td", {}, time(c.ms), el("div", { class: "note" }, c.info ? c.info.power + c.info.handling + " tune, " + when(c.run_at) : "")),
          el("td", {}, el("div", { class: "acts" }, el("button", { on: { click: () => download(c.card.id, a) } }, "Download run"),
            owner ? el("button", { class: "danger", on: { click: () => act("Remove", "crown-remove", { area: a }, "Take the " + name + " crown from " + (c.card.name || short(c.card.id)) + "? It goes back to the arcade's first holder.") } }, "Remove crown") : null)));
      })));
}

// time attack: a course's board, a car filter; each time: download, pass (when flagged), report, remove (the owner's)
function taActs(r) {
  const k = { card: r.card, course: r.course, maker: r.maker, car: r.car };
  const who = (r.cname || short(r.card)) + "'s " + time(r.ms) + " on " + COURSES[r.course];
  return el("div", { class: "acts" },
    r.run_len ? el("button", { on: { click: () => downloadTa(k) } }, "Download run") : null,
    r.flagged ? el("button", { on: { click: () => act("Pass", "ta-ok", k) } }, "Time is fine") : null,
    r.flagged !== 2 ? el("button", { on: { click: () => { const why = prompt("Report " + who + " to the owner: why?"); if (why) act("Report", "ta-report", Object.assign({ why }, k)); } } }, "Report") : null,
    me.role === "owner" ? el("button", { class: "danger", on: { click: () => act("Remove", "ta-remove", k, "Remove " + who + " from the rankings? Its run is deleted. This cannot be undone.") } }, "Remove") : null,
    me.role === "owner" ? el("button", { class: "danger", on: { click: () => act("Ban", "ban", { card: r.card, ban: true }, "Ban " + (r.cname || short(r.card)) + "? All its times and ghosts stop being shown and its crowns go back.") } }, "Ban card") : null);
}
// a time's sections and top speed (what there is to review when there is no run)
function splits(r) {
  const s = (r.sections || []).map((v) => (v / 1000).toFixed(3)).join(" / ");
  return s || r.top_kmh ? el("div", { class: "note" }, (s ? "sections " + s : "") + (r.top_kmh ? (s ? ", " : "") + "top " + r.top_kmh + " km/h" : "")) : null;
}
function flagTag(r) {
  return r.flagged === 1 ? el("span", { class: "tag bad" }, "too fast?") : r.flagged === 2 ? el("span", { class: "tag bad" }, "reported") : null;
}
async function downloadTa(k) {
  try {
    const r = await api("ta-run?" + new URLSearchParams(k));
    const b = await r.blob();
    const a = el("a", { href: URL.createObjectURL(b), download: "ta-" + short(k.card) + "-" + k.course + ".s3dxghost" });
    document.body.append(a); a.click(); a.remove();
  } catch (e) { alert("Download: " + e.message); }
}
async function showTa() {
  const sel = el("select", { on: { change: () => { taCourse = Number(sel.value); show(); } } }, COURSES.map((n, i) => { const o = el("option", { value: String(i) }, n); if (i === taCourse) o.selected = true; return o; }));
  const cars = el("select", { on: { change: () => { taCar = cars.value; show(); } } }, el("option", { value: "" }, "All cars"),
    CARS.map((list, m) => list.map((n, c) => { const o = el("option", { value: m + "/" + c }, n); if (taCar === m + "/" + c) o.selected = true; return o; })));
  const [m, c] = taCar ? taCar.split("/") : ["", ""];
  const { rows } = await api("ta?" + new URLSearchParams({ course: taCourse, maker: m, car: c }));
  const best = rows.length ? rows.find((r) => !r.flagged) : null;
  return el("div", {}, el("p", {}, sel, " ", cars),
    el("p", { class: "note" }, "Each card's best time, fastest first. Times marked too fast? beat the course's best by more than 3% when they came in and are hidden from players until passed."),
    rows.length ? el("table", {}, el("tr", {}, ["#", "Card", "Time", "Car", "Tune", "When", ""].map((h) => el("th", {}, h))),
      rows.map((r, i) => el("tr", {}, el("td", {}, i + 1),
        el("td", {}, el("a", { href: "#", on: { click: (e) => { e.preventDefault(); openCard(r.card); } } }, r.cname || "(no name)"), flagTag(r), el("div", { class: "mono" }, short(r.card))),
        el("td", {}, time(r.ms), best && r !== best && !r.flagged ? el("div", { class: "note" }, "+" + ((r.ms - best.ms) / 1000).toFixed(3)) : null, splits(r)),
        el("td", {}, carName(r.maker, r.car)), el("td", {}, (r.power || 0) + (r.handling || 0)), el("td", {}, when(r.when)), el("td", {}, taActs(r)))))
      : el("p", { class: "note" }, "No times on this course" + (taCar ? " in this car." : ".")));
}

async function showLobbies() {
  const { lobbies } = await api("lobbies");
  return el("div", {}, el("p", { class: "note" }, "Versus lobbies listed in the server browser now. A lobby leaves the list 90 s after its host stops refreshing it. Room codes are never shown here: they carry the host's address."),
    lobbies.length ? el("table", {}, el("tr", {}, ["Lobby", "Host", "Players", "Build", "Refreshed", ""].map((h) => el("th", {}, h))),
      lobbies.map((l) => el("tr", {}, el("td", {}, l.name, l.locked ? el("span", { class: "tag" }, "password") : null),
        el("td", {}, el("a", { href: "#", on: { click: (e) => { e.preventDefault(); openCard(l.card); } } }, l.cname || short(l.card))),
        el("td", {}, l.players + " / " + l.max), el("td", {}, l.build), el("td", {}, when(l.seen)),
        el("td", {}, me.role === "owner" ? el("button", { class: "danger", on: { click: () => act("Take off", "lobby-close", { card: l.card }, "Take " + l.name + " off the list? The host can list it again; ban the card to stop that.") } }, "Take off list") : null))))
      : el("p", { class: "note" }, "No lobbies listed."));
}

// the relay (the owner's): its switches, the month's use against the cap, limits, today's sessions and the warnings sent
async function showRelay() {
  const r = await api("relay");
  const gb = r.usage_bytes / 1e9;
  const set = (b, ask) => act("Relay", "relay", b, ask);
  const field = (k, label, v, note) => {
    const i = el("input", { value: String(v), size: "12" });
    return el("tr", {}, el("td", {}, label), el("td", {}, i, " ", el("button", { on: { click: () => set({ [k]: k === "relay_warn_gb" || k === "req_warn" ? i.value : Number(i.value) }) } }, "Save")), el("td", { class: "note" }, note));
  };
  const bar = Math.min(100, r.cap_gb ? (gb / r.cap_gb) * 100 : 0);
  const own = !!r.self_hosted; // (the Python server: its own TURN server and mail, no Cloudflare analytics)
  return el("div", {},
    el("h3", {}, "Panic switch"),
    el("p", { class: r.panic ? "err" : "note" }, r.panic ? "ON: every online service is off. Players see: online, but currently disabled." : "Off: the online services run.",
      r.panic_env ? " (set by the PANIC variable in Cloudflare: remove it there to turn it off)" : ""),
    el("p", {}, r.panic ? el("button", { ...(r.panic_env ? { disabled: "" } : {}), on: { click: () => set({ panic: false }, "Turn the online services back on? (The relay stays off until you turn it on.)") } }, "Turn services back on")
      : el("button", { class: "danger", on: { click: () => set({ panic: true }, "PANIC: turn every online service off now? Ghosts, time attack, lobbies and punching stop; the relay goes off and its credentials are revoked. Players can still race on LAN and by direct connect.") } }, "PANIC: turn everything off")),
    el("h3", {}, "Services"),
    el("p", { class: "note" }, "Each one off on its own: its calls are refused before any database work, and players see that service as switched off on this server (the others keep working). The game notices within a few minutes."),
    el("table", {}, [
      ["vs_on", "Online versus", "the lobby browser, PUBLIC games' listing, hole punching and the relay. Most of the requests: browsers refreshing and hosts asking for joiners. LAN and direct connect still work.", "the lobby browser empties and hosts stop being listed"],
      ["ghosts_on", "Online ghost battles", "a few requests a race. Players can still race their own ghosts (OFFLINE MODE).", "online ghost battles stop"],
      ["ta_on", "Online time attack", "a few requests a race, and the rankings every 5 minutes on the course select. Players keep their own records.", "time attack rankings and uploads stop"],
    ].map(([k, label, note, off]) => el("tr", {}, el("td", {}, label), el("td", {}, el("b", { class: r[k] ? "" : "err" }, r[k] ? "ON" : "OFF")),
      el("td", {}, r[k] ? el("button", { class: "danger", on: { click: () => set({ [k]: false }, "Turn " + label.toLowerCase() + " off? " + off.charAt(0).toUpperCase() + off.slice(1) + ".") } }, "Turn off")
        : el("button", { on: { click: () => set({ [k]: true }) } }, "Turn on")), el("td", { class: "note" }, note)))),
    el("h3", {}, "Switches"),
    el("p", {}, "Hole punching (free): ", el("b", {}, r.punch_on ? "ON" : "OFF"), " ",
      el("button", { on: { click: () => set({ punch_on: !r.punch_on }) } }, r.punch_on ? "Turn off" : "Turn on"), " ", el("span", { class: "note" }, r.hosts + " games registered now")),
    el("p", {}, own ? "Relay (your TURN server): " : "Relay (costs past 1,000 GB a month): ", el("b", {}, r.relay_on ? "ON" : "OFF"), r.auto_off ? el("span", { class: "tag bad" }, "turned off: " + r.auto_off) : null, " ",
      r.relay_on ? el("button", { class: "danger", on: { click: () => set({ relay_on: false }, "Turn the relay off? Every live relay credential is revoked: players racing through it lose their connection.") } }, "Turn off now")
        : el("button", { on: { click: () => set({ relay_on: true }, "Turn the relay on?") } }, "Turn on")),
    el("p", { class: r.relay_works ? "note" : "err" }, r.relay_works ? "The relay is being given out." : "The relay is not given out: " + r.relay_block + "."),
    own ? null : el("h3", {}, "This month (" + (r.usage_month || "-") + ")"),
    own ? null : el("p", {}, gb.toFixed(2) + " GB of " + r.cap_gb + " GB cap", el("div", {}, el("progress", { class: "meter", max: "100", value: bar.toFixed(1) })),
      el("span", { class: "note" }, r.usage_at ? "read " + when(r.usage_at) + " from Cloudflare's analytics (every 5 minutes)" : "not read yet")),
    el("h3", {}, "Server requests today (UTC)"),
    (() => {
      const [d, n, e, at] = (r.req_day || "").split(" ");
      return el("p", {}, d ? Number(n).toLocaleString() + " requests, " + Number(e).toLocaleString() + " errors (" + d + ", read " + when(Number(at)) + ")" + (own || !r.day_limit ? "" : "; the plan stops answering at " + Number(r.day_limit).toLocaleString())
        : el("span", { class: "note" }, "not read yet (needs CF_ACCOUNT_ID and CF_API_TOKEN)"));
    })(),
    el("h3", {}, "Setup"),
    el("ul", {}, own ? el("li", {}, "TURN server (config.json, turn): " + (r.configured ? "set" : "NOT SET")) : el("li", {}, "TURN key (TURN_KEY_ID, TURN_KEY_TOKEN): " + (r.configured ? "set" : r.test ? "test relay (TURN_TEST)" : "NOT SET")),
      own ? null : el("li", {}, "Analytics (CF_ACCOUNT_ID, CF_API_TOKEN): " + (r.watched ? "set" : "NOT SET (the relay stays off without it)")),
      el("li", {}, (own ? "Warnings webhook (config.json, webhook): " : "Warnings webhook (ALERT_WEBHOOK): ") + (r.webhook ? "set " : "NOT SET (warnings only show below) "), el("button", { on: { click: async () => { try { const x = await api("relay-test-alert", {}); alert(x.sent ? "Sent." : "Not sent: no webhook or email, or it failed. It is in the list below."); show(); } catch (e) { alert(e.message); } } } }, "Send a test warning")),
      (() => {
        const i = el("input", { value: r.email, size: "28", placeholder: "you@example.com", type: "email" });
        return el("li", {}, "Warnings by email: ", i, " ", el("button", { on: { click: () => set({ alert_email: i.value }) } }, "Save"), " ",
          el("span", { class: r.email_key ? "note" : "err" }, r.email_key ? (r.email ? "warnings are mailed here too" : "no address: none mailed") : own ? "needs a mail server (config.json, smtp) before anything is mailed" : "needs the RESEND_KEY secret (a free resend.com key) before anything is mailed"));
      })()),
    el("h3", {}, "Limits"),
    el("table", {}, own ? null : field("relay_cap_gb", "Monthly cap (GB)", r.cap_gb, "the relay turns itself off here, and revokes live credentials"),
      own ? null : field("relay_warn_gb", "Warnings at (GB)", r.warn_gb, "comma separated"),
      field("req_warn", "Requests a day, warnings at", r.req_warn, "comma separated"),
      own ? null : field("day_limit", "Daily request limit", r.day_limit, "the Workers plan's: 100000 on the free plan, 0 on Workers Paid (no daily limit)"),
      field("relay_card_day", "Sessions per card a day", r.card_day, "a session: one player's game through the relay"),
      field("relay_hour_max", "Sessions an hour, everyone", r.hour_max, "past it new sessions are refused (with a warning)"),
      field("relay_ttl", "Credential life (s)", r.ttl, "600 to 172800"),
      field("poll_s", "Host poll every (s)", r.poll_s, "raise it if the server's requests run high"),
      field("list_s", "Lobby browser refresh (s)", r.list_s, "how often an open lobby browser reloads its list by itself; 0 = only when REFRESH is pressed (10 to 600). It also stops after 3 minutes without a key press"),
      field("refresh_s", "REFRESH press gap (s)", r.refresh_s, "the least time between two lists asked for by pressing REFRESH (2 to 120)"),
      field("lobby_s", "Lobby listing refresh (s)", r.lobby_s, "how often a PUBLIC game refreshes its listing (20 to 80; a listing goes after 90 s without one)"),
      field("link_s", "Ghost race check (s)", r.link_s, "how often an online ghost race checks the server is still there (10 to 600)"),
      field("min_build", "Oldest game let in", r.min_build, "the versus protocol (VS_BUILD in src/app.c); older games are told to update. 0 lets every game in")),
    el("h3", {}, "Last 24 hours"),
    el("p", {}, r.sessions_day + " relay sessions by " + r.cards_day + " cards; " + r.sessions_hour + " in the last hour; " + r.live + " credentials live"),
    r.tops.length ? el("table", {}, el("tr", {}, el("th", {}, "Card"), el("th", {}, "Sessions")), r.tops.map((t) => el("tr", {}, el("td", {}, el("a", { href: "#", on: { click: (e) => { e.preventDefault(); openCard(t.card); } } }, short(t.card))), el("td", {}, t.n)))) : null,
    el("h3", {}, "Warnings"),
    r.alerts.length ? el("table", {}, r.alerts.map((a) => el("tr", {}, el("td", {}, when(a.at)), el("td", {}, a.text)))) : el("p", { class: "note" }, "None."));
}

async function showLook() {
  const [cards, ta] = await Promise.all([showCards(true), api("ta-flagged")]);
  return el("div", {}, el("h3", {}, "Time attack"),
    ta.rows.length ? el("table", {}, el("tr", {}, ["Course", "Card", "Time", "Car", "When", ""].map((h) => el("th", {}, h))),
      ta.rows.map((r) => el("tr", {}, el("td", {}, COURSES[r.course]), el("td", {}, r.cname || short(r.card), flagTag(r)), el("td", {}, time(r.ms), splits(r)),
        el("td", {}, carName(r.maker, r.car)), el("td", {}, when(r.when)), el("td", {}, taActs(r)))))
      : el("p", { class: "note" }, "No times to look at."),
    el("h3", {}, "Cards"), cards);
}

async function showCards(flagged) {
  const q = flagged ? "" : sessionStorage.getItem("q") || "";
  const { cards } = await api("cards?" + (flagged ? "flagged=1" : "q=" + encodeURIComponent(q)));
  const input = el("input", { value: q, placeholder: "name or card id" });
  const search = () => { sessionStorage.setItem("q", input.value); show(); };
  input.addEventListener("keydown", (e) => { if (e.key === "Enter") search(); });
  return el("div", {},
    flagged ? el("p", { class: "note" }, "Names with a word on the list, and cards a moderator reported.") : el("p", {}, input, " ", el("button", { on: { click: search } }, "Search")),
    cards.length ? el("table", {}, el("tr", {}, ["Card", "Car", "Made", "Last seen", ""].map((h) => el("th", {}, h))),
      cards.map((c) => el("tr", {}, el("td", {}, cardCell(c)), el("td", { class: "mono" }, c.maker + "/" + c.car), el("td", {}, when(c.created)), el("td", {}, when(c.seen)), el("td", {}, cardActs(c)))))
      : el("p", { class: "note" }, flagged ? "Nothing to look at." : "No cards."));
}

async function openCard(id) {
  main.replaceChildren(nav(), el("p", {}, "Loading..."));
  try {
    const d = await api("card?id=" + id);
    const c = d.card;
    main.replaceChildren(nav(), el("h2", {}, c.name || "(no name)"), el("p", { class: "mono" }, c.id),
      el("p", {}, d.races + " races, " + d.wins + " won. Crowns: " + (d.crowns.length ? d.crowns.map((a) => AREAS[a]).join(", ") : "none") + "."), cardActs(c),
      el("table", {}, el("tr", {}, ["Area", "Time", "Tune", "When", ""].map((h) => el("th", {}, h))),
        d.ghosts.map((g) => el("tr", {}, el("td", {}, AREAS[g.area]), el("td", {}, time(g.ms)), el("td", {}, g.power + g.handling), el("td", {}, when(g.when)),
          el("td", {}, el("button", { on: { click: () => download(c.id, g.area) } }, "Download run"))))));
  } catch (e) { main.replaceChildren(nav(), el("p", { class: "err" }, e.message)); }
}

async function showMods() {
  const { mods } = await api("mods");
  const name = el("input", { placeholder: "moderator's name" });
  const out = el("div");
  const add = async () => {
    try {
      const r = await api("mod-add", { name: name.value });
      const all = await showMods();
      main.replaceChildren(nav(), all);
      main.append(el("div", { class: "key" }, "Key for " + name.value + " (shown only now, send it to them privately): ", el("span", { class: "mono" }, r.key)));
    } catch (e) { out.replaceChildren(el("p", { class: "err" }, e.message)); }
  };
  return el("div", {}, el("p", { class: "note" }, "Moderators can look at everything here, download runs, pass names and report cards. They cannot remove crowns, delete runs or ban."),
    el("p", {}, name, " ", el("button", { on: { click: add } }, "Make a moderator")), out,
    el("table", {}, el("tr", {}, ["Name", "Since", ""].map((h) => el("th", {}, h))),
      mods.map((m) => el("tr", {}, el("td", {}, m.name), el("td", {}, when(m.created)),
        el("td", {}, el("button", { class: "danger", on: { click: () => act("Remove", "mod-remove", { id: m.id }, "Remove moderator " + m.name + "? Their key stops working.") } }, "Remove"))))));
}

async function showLog() {
  const { log } = await api("log");
  return el("table", {}, el("tr", {}, ["When", "Who", "What"].map((h) => el("th", {}, h))), log.map((l) => el("tr", {}, el("td", {}, when(l.at)), el("td", {}, l.who), el("td", {}, l.what))));
}

if (key) api("me").then((m) => { me = m; document.getElementById("who").textContent = m.role === "owner" ? "owner" : "moderator " + m.name; document.getElementById("out").hidden = false; show(); }).catch(() => login());
else login();
`;
