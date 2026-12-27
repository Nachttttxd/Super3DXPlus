# Super3DX+ online services server

The server behind the game's online features (Ghost VS battles now; time attack rankings and the lobby browser next). It runs on Cloudflare Workers, with D1 for the tables and R2 for the ghosts' runs. Anyone can run one: players add it under NETWORK OPTIONS > CHANGE SERVER > ADD SERVER.

It keeps no IP addresses, except while players connect to a versus game: the hosts' and joiners' public addresses for hole punching, deleted within 2 minutes (RELAY.md). A card is known only by the SHA-256 of a token the game makes for this server alone (`src/cardkey.c`), so a server can't pose as a player on another server.

## Run it on your PC

Needs Node.js.

    npm install
    npm run db:local
    npx wrangler dev --port 8790

Then in the game, ADD SERVER `127.0.0.1:8790`. `work/online/apitest.py` (in the dev tree) runs through the calls.

## Put it online

Copy `wrangler.example.toml` to `wrangler.toml` (it is not committed) and choose the names in it: the Worker's (`name` and `SCRIPT_NAME`), the database's and the bucket's.

    npx wrangler login
    npx wrangler d1 create <your-d1-database-name>      # put the database_id it prints in wrangler.toml
    npx wrangler r2 bucket create <your-r2-bucket-name>
    npm run db:remote
    npx wrangler deploy

It answers at `https://<your-worker-name>.<your account>.workers.dev`. `SERVER_NAME` in `wrangler.toml` is the name the game shows for it.

On the free Workers plan the server stops answering for the rest of the day (UTC) after 100,000 requests. Most of them come from players hosting online versus games while they wait for others to join, then from open lobby browsers; ghost battles and time attack use far fewer. If the requests run high, raise the host poll and the lobby times on the admin page first (Relay tab, Limits), or switch online versus off there for a while: LAN and direct connect keep working. Workers Paid ($5 a month) has no daily limit: set "Daily request limit" to 0 on the Relay tab then.

## The admin page

Signing in is guarded: 5 wrong keys from one client lock it out for 15 minutes (twice as long each time after, up to a day); 50 wrong keys from everyone in 10 minutes close signing in for 10 minutes; every admin call is limited to 30 a minute per client. Clients are told apart by a keyed hash of their address that changes daily; no address is kept. Locks are in the `admin_fail` table (`DELETE FROM admin_fail` with `wrangler d1 execute --remote` opens it again).

`https://<your server>/admin`. Set the owner's key once, as a secret (24 characters or more; keep it somewhere safe):

    npx wrangler secret put ADMIN_KEY

On your PC, put `ADMIN_KEY=...` in `server/.dev.vars` instead (it is not committed).

- **Crowns:** each area's holder, since when, defences, the run's time. Download the run, or remove the crown (it goes back to the arcade's first holder).
  Crown decay: as in the arcade, a crown ghost gets weaker the longer it is held (full strength until 48 hours, weakest at 288). On the server the
  clock starts after `crown_decay_days` ("off" by default: no crown weakens, in any version of the game, the hours added by hand included; Change it); the owner can add or take away days for one crown (+1 day, +5 days, Undo).
  A database from before it gets the `crowns.decay` column on its own the first time it is used.
- **Time attack:** each course's ranking (every card's best, or one car's), with the gap to the best. Download a run, pass a time, report it, remove it (the owner's), ban the card. A time more than 3% faster than the course's best when it comes in is marked "too fast?" and hidden from players until someone passes it.
- **To look at:** names with a word on the list (`src/names.js`; mild swearing is left alone) and cards a moderator reported. A name passed as fine isn't flagged again unless it changes.
- **Cards:** search by name or id; a card's ghosts, races and crowns. Delete all its runs (and its crowns and challenges), ban or unban it.
- **Lobbies:** the server browser's games now (name, host, players, build); the owner can take one off the list. Room codes are never shown.
- **Relay** (the owner's): the panic switch; each service's own switch (online versus, online ghost battles, online time attack: one off is refused before any database work, and players see it as switched off while the others keep working); hole punching and the relay's switches, the month's relay traffic against its cap, the limits, the last day's sessions and the warnings sent. Setting it up: [RELAY.md](RELAY.md).
- **The game's pace** (Relay tab, Limits): how often an open lobby browser reloads by itself (0: only on REFRESH; it also stops after 3 minutes without a key press), the least gap between two REFRESH presses, a PUBLIC game's listing refresh, an online ghost race's check, and the host's poll for joiners. Sent in `/api/info` and in the answers that use them; games pick a change up within a few minutes. Raise them when the requests run high.
- **Moderators:** the owner makes them; each gets a key shown once. A moderator can look at everything, download runs, pass names and report cards, but can't remove crowns, delete runs, ban or see the log.
- **Log:** everything done on the page, by whom.

A downloaded run (`.s3dxghost`) can be raced in the game: start it with `MT3DX_GHOST_REVIEW=<file>` and ONLINE SERVICES off, and it comes first in its area's level list in Ghost Battle.

## Calls

| Call | What |
| --- | --- |
| `GET /api/info` | `{game, name, api, min_build}`; the game's server list checks it |
| `POST /api/race` | a ghost battle just run: JSON (the card's ghost, who against, won, metres, time), a 0 byte, the run (zlib). The run is checked (format, checksum, length against the time), kept as the card's ghost for the area, and the crown and the mailbox are settled. Answers `{crown, rematch_done}` |
| `GET /api/ghosts?area=&level=` | up to 10 other cards' ghosts at that level |
| `GET /api/top` | the crowns, an area each (null: the arcade's first holder) |
| `GET /api/history` | the ghosts this card raced lately |
| `GET /api/rematch` | the mailbox: who beat this card's ghost and hasn't been beaten back (30 days, newest 10) |
| `GET /api/challenge` | the newest challenge not shown yet |
| `GET /api/met` | who raced this card's ghost |
| `GET /api/name?name=` , `GET /api/player?card=&found=1`, `GET /api/searched` | the name search |
| `GET /api/run?card=&area=` | a ghost's run |
| `POST /api/hello`, `POST /api/ghost` | a card's name; a ghost on its own (tests) |
| `POST /api/mine/delete` | the player deletes the card's own ghosts, crowns, challenges and time attack times (only the card of the token: no card id is taken) |

Every call except `/api/info` sends `Authorization: Card <token>`, and each card is limited to 120 calls a minute. A new card costs nothing, so each address is limited too, by Cloudflare's rate limiting (counted in memory, never stored): 300 calls a minute, and 30 a minute of the calls that write (`API_LIMIT` and `WRITE_LIMIT` in wrangler.toml). A player makes about 5 writes a minute. They are off when `ALLOW_LAN=1` (local tests only).

A ghost's start ramp must be one of its area's and its route one of that ramp's; a lobby name with a word on the name list is listed as PLAYER; the room code of a listed game is given only to a card that has said hello.

Time attack: `POST /api/ta` (a card's run: time, sections, top speed, car, tune; a recorded run after a 0 byte when there is one), `GET /api/ta/all` (every course's top ten, no card needed, cached a minute), `GET /api/ta/top?course=&maker=&car=`, `GET /api/ta/run`. The game records the run of each time attack and sends it with the time.

Server browser: `POST /api/lobby` (a host lists its online game: name, room code, players, max, password or not, build; again every 30 s), `POST /api/lobby/close`, `GET /api/lobbies?build=` (no card needed; never the room codes, which carry the host's address; each with an estimated ping from Cloudflare's city-level location of the host and of the asker, kept rounded to a degree and only while the lobby is listed; lowest first, full ones last), `GET /api/lobby/join?id=` (a card asking to join gets the code). A lobby not refreshed for 90 s leaves the list. A build older than `VS_BUILD_NOW` (index.js, the game's VS_BUILD) gets 426 and is told to update: raise it whenever VS_BUILD goes up.

No port forwarding (hole punching, and the relay with its limits and warnings): see [RELAY.md](RELAY.md).
