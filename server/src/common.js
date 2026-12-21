// What the server's parts share.
export const AREAS = 8;
export const COURSES = 16; // time attack's courses (src/car.h CAR_COURSES)

export class Answer {
  constructor(res) {
    this.res = res;
  }
}
export const fail = (status, why) => {
  throw new Answer(json({ error: why }, status));
};
export function json(v, status = 200) {
  return new Response(JSON.stringify(v), { status, headers: { "content-type": "application/json", "cache-control": "no-store" } });
}
export async function sha256hex(s) {
  const d = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(s));
  return [...new Uint8Array(d)].map((b) => b.toString(16).padStart(2, "0")).join("");
}
// a ghost's row for the game (the ghosts table's)
export function ghostRow(r) {
  return { card: r.card, area: r.area, level: r.level, ...JSON.parse(r.info), run_len: r.run_len, run_sum: r.run_sum, ms: r.ms, when: r.at };
}

export const taKey = (card, course, maker, car) => `ta/${card}/${course}/${maker}-${car}`;

// a course's ranking: each card's best (in that car, when maker and car are given), fastest first; banned cards left out. all: with the flagged
// times (the admin page's), else without them
export async function taBoard(env, url, limit, all) {
  const q = url.searchParams;
  const course = Number(q.get("course"));
  if (!Number.isInteger(course) || course < 0 || course >= COURSES) fail(400, "bad course");
  const carSet = q.get("maker") !== null && q.get("maker") !== "" && q.get("car") !== null && q.get("car") !== "";
  const maker = Number(q.get("maker")), car = Number(q.get("car"));
  if (carSet && !(Number.isInteger(maker) && Number.isInteger(car))) fail(400, "bad car");
  const { results } = await env.DB.prepare(
    "SELECT * FROM (SELECT t.*, ROW_NUMBER() OVER (PARTITION BY t.card ORDER BY t.ms, t.at) AS rn FROM ta t JOIN cards c ON c.id = t.card " +
      "WHERE t.course = ?1 AND c.banned = 0" + (all ? "" : " AND t.flagged = 0") + (carSet ? " AND t.maker = ?2 AND t.car = ?3" : "") + ") WHERE rn = 1 ORDER BY ms, at LIMIT ?4"
  )
    .bind(course, carSet ? maker : 0, carSet ? car : 0, limit)
    .all();
  return results.map((r) => ({ card: r.card, course: r.course, ...JSON.parse(r.info), maker: r.maker, car: r.car, ms: r.ms, run_len: r.run_len, run_sum: r.run_sum, when: r.at, flagged: r.flagged }));
}

// The hours a crown counts as held, sent to the game for its crown ghost (the arcade's weakens from 48 h held to 288 h, a little slower each hour;
// an older game counts from since itself): from crown_decay_days on (the 48 h start moved there; "off": never on its own), plus the hours
// the owner added (crowns.decay). "off": none at all, the hours added by hand included
export function crownHours(c, s, now) {
  if (s.crown_decay_days === "off") return 0;
  const d = Number(s.crown_decay_days);
  const held = Math.max(0, Math.floor((now - c.since) / 3600));
  const auto = s.crown_decay_days !== "off" && Number.isFinite(d) && d >= 0 && held > d * 24 ? held - d * 24 + 48 : 0;
  return Math.min(100000, auto + (c.decay || 0));
}

// A game before 1.3.1 (versus protocol under 182) has no "hours": it counts the hours from since itself. It is sent the time that gives the
// server's count instead (later than the real one, never earlier), so decay off, or a later start, holds for it too (its plate's date moves with it)
export const HOURS_BUILD = 182;
export function crownSince(c, hours, now, build) {
  return build >= HOURS_BUILD ? c.since : Math.max(c.since, now - hours * 3600);
}

// crowns.decay on a database made before it (the Worker has no migrations of its own): added once, the first time a Worker instance needs it
let decayCol = false;
export async function crownDecayColumn(env) {
  if (decayCol) return;
  try {
    await env.DB.prepare("SELECT decay FROM crowns LIMIT 1").all();
  } catch (e) {
    try {
      await env.DB.prepare("ALTER TABLE crowns ADD COLUMN decay INTEGER NOT NULL DEFAULT 0").run();
    } catch (e2) {} // (another instance added it at the same moment)
  }
  decayCol = true;
}
