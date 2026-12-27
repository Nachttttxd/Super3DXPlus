-- The Super3DX+ server's database (D1 / SQLite). No IP addresses are kept anywhere.
-- A card is known by the SHA-256 of its token (the game's cardkey.c): the token itself is never stored.
CREATE TABLE IF NOT EXISTS cards (
  id TEXT PRIMARY KEY,          -- hex SHA-256 of the card's token
  name TEXT NOT NULL,           -- the card's name as the game spells it (5 namedb characters, as numbers "a,b,c,d,e")
  maker INTEGER, car INTEGER,   -- the car (src/cardb.h)
  created INTEGER NOT NULL,     -- unix seconds
  seen INTEGER NOT NULL,
  flagged INTEGER NOT NULL DEFAULT 0, -- 1: the name is to be looked at (a word on the list), 2: a moderator reported the card
  name_ok TEXT,                 -- the name as last passed by a moderator (not flagged again while it stays so)
  banned INTEGER NOT NULL DEFAULT 0   -- 1: its runs are not served and new ones refused
);
-- a card's latest ghost in each area (the server keeps only the latest)
CREATE TABLE IF NOT EXISTS ghosts (
  card TEXT NOT NULL,
  area INTEGER NOT NULL,
  level INTEGER NOT NULL,       -- power level 0..8
  info TEXT NOT NULL,           -- the ghost as JSON (src/ghost.h's struct, but id)
  run_len INTEGER NOT NULL,     -- the run's bytes, inflated
  run_sum INTEGER NOT NULL,     -- its CRC-32
  zlen INTEGER NOT NULL,        -- as stored (zlib)
  ms INTEGER NOT NULL,          -- the race's time
  at INTEGER NOT NULL,          -- unix seconds
  PRIMARY KEY (card, area)
);
CREATE INDEX IF NOT EXISTS ghosts_level ON ghosts (area, level, at);
-- requests per card per minute (rate limits)
CREATE TABLE IF NOT EXISTS rate (
  card TEXT NOT NULL,
  minute INTEGER NOT NULL,
  n INTEGER NOT NULL,
  PRIMARY KEY (card, minute)
);
-- the races run against ghosts: who ran (card), against whom (opp: a card, or "s:<a>,<b>" a starter ghost), how it went
CREATE TABLE IF NOT EXISTS races (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  card TEXT NOT NULL,
  opp TEXT NOT NULL,
  area INTEGER NOT NULL,
  won INTEGER NOT NULL,
  metres INTEGER NOT NULL,      -- between the two at the end
  at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS races_card ON races (card, at);
CREATE INDEX IF NOT EXISTS races_opp ON races (opp, at);
-- the mailbox: a card whose ghost was beaten may race the winner again (30 days, the newest 10)
CREATE TABLE IF NOT EXISTS challenges (
  card TEXT NOT NULL,           -- who was beaten
  rival TEXT NOT NULL,          -- who beat it
  area INTEGER NOT NULL,
  metres INTEGER NOT NULL,
  at INTEGER NOT NULL,
  shown INTEGER NOT NULL DEFAULT 0, -- told on opening Ghost Battle once
  PRIMARY KEY (card, rival, area)
);
-- the crowns, an area each; none: the arcade's first holder still has it
CREATE TABLE IF NOT EXISTS crowns (
  area INTEGER PRIMARY KEY,
  card TEXT NOT NULL,
  since INTEGER NOT NULL,
  defences INTEGER NOT NULL DEFAULT 0,
  decay INTEGER NOT NULL DEFAULT 0 -- hours the owner added (the admin page's Decay): the crown ghost weakens as if held that much longer
);
-- (a database made before decay: ALTER TABLE crowns ADD COLUMN decay INTEGER NOT NULL DEFAULT 0;)
-- the players a card found by name
CREATE TABLE IF NOT EXISTS found (
  card TEXT NOT NULL,
  target TEXT NOT NULL,
  at INTEGER NOT NULL,
  PRIMARY KEY (card, target)
);
CREATE INDEX IF NOT EXISTS cards_name ON cards (name);
-- the admin page: moderators (the owner's key is the Worker's ADMIN_KEY secret) and what was done there
CREATE TABLE IF NOT EXISTS mods (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  name TEXT NOT NULL,
  key_hash TEXT NOT NULL UNIQUE, -- SHA-256 of the key (the key is shown once, when made)
  created INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS audit (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  at INTEGER NOT NULL,
  who TEXT NOT NULL,
  what TEXT NOT NULL
);
-- time attack: each card's best time per course and car; flagged: 1 when it beat the course's best by a lot (for a moderator), 0 once passed
CREATE TABLE IF NOT EXISTS ta (
  card TEXT NOT NULL,
  course INTEGER NOT NULL,      -- src/car.h's course numbers, 0..15
  maker INTEGER NOT NULL,
  car INTEGER NOT NULL,
  ms INTEGER NOT NULL,
  info TEXT NOT NULL,           -- the ghost's fields (as the ghosts table's)
  run_len INTEGER NOT NULL,
  run_sum INTEGER NOT NULL,
  zlen INTEGER NOT NULL,
  at INTEGER NOT NULL,
  flagged INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (card, course, maker, car)
);
CREATE INDEX IF NOT EXISTS ta_board ON ta (course, ms);
-- wrong admin keys: per client (tag: a keyed hash of its address that changes daily, never the address), '+' all clients' count, '*' all closed
CREATE TABLE IF NOT EXISTS admin_fail (
  tag TEXT PRIMARY KEY,
  n INTEGER NOT NULL,
  first INTEGER NOT NULL,
  until INTEGER NOT NULL,
  locks INTEGER NOT NULL
);
-- the versus lobbies listed in the server browser: one per hosting card, gone when not refreshed for LOBBY_TTL s. code: the room code to join by
-- (it carries the host's address: given only to a card asking to join, never listed)
CREATE TABLE IF NOT EXISTS lobbies (
  card TEXT PRIMARY KEY,
  id TEXT NOT NULL UNIQUE,      -- random, what the list shows
  name TEXT NOT NULL,
  code TEXT NOT NULL,
  players INTEGER NOT NULL,
  max INTEGER NOT NULL,
  locked INTEGER NOT NULL,
  build INTEGER NOT NULL,
  seen INTEGER NOT NULL,
  lat REAL,                     -- the host's rough place (Cloudflare's city guess, rounded to a degree), for the list's estimated ping; no address
  lon REAL
);
-- (a database made before lat/lon: ALTER TABLE lobbies ADD COLUMN lat REAL; ALTER TABLE lobbies ADD COLUMN lon REAL;)

-- getting through routers (src/relay.js): a hosted game's public address by its room code, while it is hosted (swept 2 minutes after its last
-- poll), and the joiners' for its host to send to (60 s)
CREATE TABLE IF NOT EXISTS punch_hosts (
  code TEXT PRIMARY KEY,
  card TEXT NOT NULL,
  ip TEXT NOT NULL,
  port INTEGER NOT NULL,
  seen INTEGER NOT NULL,
  pub TEXT, -- (the address the host asked from, and its LAN address "ip:port": for a joiner in the same house)
  lan TEXT
);
-- (a database made before pub/lan: ALTER TABLE punch_hosts ADD COLUMN pub TEXT; ALTER TABLE punch_hosts ADD COLUMN lan TEXT;)
CREATE TABLE IF NOT EXISTS punch_joins (
  code TEXT NOT NULL,
  ip TEXT NOT NULL,
  port INTEGER NOT NULL,
  at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS punch_joins_code ON punch_joins (code);
-- a hosted game that let its code go (its race begun, or its lobby full): kept out of the server browser until it registers again (an hour at most)
CREATE TABLE IF NOT EXISTS punch_closed (
  code TEXT PRIMARY KEY,
  at INTEGER NOT NULL
);
-- the relay's sessions given out (their limits; revoked at the cap), 40 days. code: the game's room code (a card's tries at the same game count as
-- one session; rows from before it have none). A database made before it needs: ALTER TABLE relay_log ADD COLUMN code TEXT;
CREATE TABLE IF NOT EXISTS relay_log (
  card TEXT NOT NULL,
  username TEXT NOT NULL,
  at INTEGER NOT NULL,
  expires INTEGER NOT NULL,
  code TEXT
);
CREATE INDEX IF NOT EXISTS relay_log_at ON relay_log (at);
CREATE INDEX IF NOT EXISTS relay_log_card ON relay_log (card, at);
-- the owner's switches and limits, and the relay's use as last read (src/relay.js DEFAULTS)
CREATE TABLE IF NOT EXISTS settings (
  k TEXT PRIMARY KEY,
  v TEXT NOT NULL
);
-- the warnings sent (also to ALERT_WEBHOOK), 90 days
CREATE TABLE IF NOT EXISTS alerts (
  at INTEGER NOT NULL,
  text TEXT NOT NULL
);
