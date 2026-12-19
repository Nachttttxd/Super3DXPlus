# Super3DX+ server (Python)

A Super3DX+ online server anyone can run: one Python file, nothing to install but Python 3.8 or newer. The game can't tell it apart from the
official server (the Cloudflare Worker in `../server`). It has ghost battle (ghosts, crowns, re-matches, the battle history), time attack
rankings, the server browser, hole punching, a relay through your own TURN server, the panic switch, the oldest-version gate, warnings and the
admin page.

> **Status: a skeleton.** Not released or committed yet. Every one of the Worker's test scripts passes against it, and a real game has raced
> on it. It hasn't run on the internet yet. The relay has carried a race with a test TURN server that checks credentials the way coturn's
> `use-auth-secret` does, but not with coturn itself.

## Start it

    python s3dx_server.py

The first start writes `config.json` with a new admin key, then listens on port 8790. In the game, go to **NETWORK OPTIONS > CHANGE SERVER >
ADD** and enter `http://<your address>:8790`. Players reach it the same way. Open TCP port 8790 on your router or firewall.

The admin page is at `http://<your address>:8790/admin`. Sign in with `admin_key` from `config.json`.

## config.json

| Key | What it does |
|---|---|
| `name` | The server's name, as the game shows it ("CONNECTED: ..."). |
| `listen`, `port` | Where it listens. `0.0.0.0` means every network. |
| `data` | The folder for the database and the runs. |
| `admin_key` | The owner's key for /admin, 24 characters or more. Keep it private. |
| `trust_proxy` | `true` behind a proxy (see HTTPS): the client address is read from `X-Forwarded-For`, and the cap per address is off. |
| `webhook` | A Discord or Slack webhook address for warnings. |
| `smtp` | A mail server for warnings by email: `host`, `port` (587, or 465 for SSL), `user`, `password`, `from`. The address to mail is set on the admin page. |
| `turn` | Your TURN server for the relay (see below). |
| `panic` | `true` turns every online service off, as the admin page's PANIC button does. |
| `max_connections`, `per_address` | Requests at once in all (64), and from one address (8). |
| `admin_per_min` | Admin page calls a minute per client (30). |
| `log_requests` | `true` prints every request. |

Everything else (punching, the relay switch and limits, the oldest game let in, request warnings) is on the admin page's **Relay** tab.

## HTTPS (for a public server)

Card tokens and admin keys travel with every request, so a public server should use HTTPS. The game still talks plain http, on every
platform (Android included), so a server on your own network works without a certificate; anyone on the network between a player and a plain
http server can read that player's card token and use their card. The easy way is [Caddy](https://caddyserver.com),
which gets a certificate on its own. Point a domain at your machine, then use this Caddyfile:

    s3dx.example.com {
        reverse_proxy 127.0.0.1:8790
    }

In `config.json`, set `"listen": "127.0.0.1"` and `"trust_proxy": true`. Players then add `https://s3dx.example.com`.

## The relay (optional)

When hole punching fails, the game can play through a TURN relay. This server doesn't relay anything itself. It hands out credentials for a
TURN server you run, such as [coturn](https://github.com/coturn/coturn). The traffic is about 10–20 KB/s per player in a relayed race,
and it goes through your connection.

coturn, `/etc/turnserver.conf`:

    listening-port=3478
    fingerprint
    use-auth-secret
    static-auth-secret=<a long random secret>
    realm=s3dx.example.com
    no-tcp-relay
    no-multicast-peers
    denied-peer-ip=10.0.0.0-10.255.255.255
    denied-peer-ip=172.16.0.0-172.31.255.255
    denied-peer-ip=192.168.0.0-192.168.255.255
    total-quota=100
    max-bps=64000

`config.json`:

    "turn": {"host": "<your public address>", "port": 3478, "secret": "<the same secret>"}

Then turn the relay on on the Relay tab. Each credential runs out after the credential life set there (3 hours by default). Per-card and hourly
limits apply as on the official server.

## Running it as a service (Linux)

`/etc/systemd/system/s3dx.service`:

    [Unit]
    Description=Super3DX+ server
    After=network-online.target

    [Service]
    User=s3dx
    WorkingDirectory=/opt/s3dx
    ExecStart=/usr/bin/python3 /opt/s3dx/s3dx_server.py
    Restart=on-failure

    [Install]
    WantedBy=multi-user.target

Then run `sudo systemctl enable --now s3dx`.

On Windows, double-click `start.bat`. Leave its window open while the server runs.

With Docker:

    docker build -t s3dx .
    docker run -d --name s3dx -p 8790:8790 -v s3dx-data:/srv/s3dx s3dx

Its config and data live in the `s3dx-data` volume (`/srv/s3dx/config.json`).

## Backups

    python s3dx_server.py --backup backup-2026-12-18.db

This copies the database (safe while the server runs) and the runs beside it (`backup-2026-12-18.db.runs`). To restore, stop the server, put
the database back as `data/super3dx.db` and the two runs folders back in `data/`.

## Tests

    python tests/run_all.py

This starts a fresh server on a free port and runs every test against it: ghosts, crowns (with two challengers at once), re-matches, time
attack, the server browser, punching, the relay's credentials and limits, the admin page's calls and its lockout. The same scripts test the
Worker: set `S3DX_URL`.

## Files

- `s3dx_server.py`: the server.
- `schema.sql`: the tables (the Worker's).
- `admin/`: the admin page (the Worker's).
- `namedb.json`: the game's name characters.
- `tools/export.mjs`: remakes those last three from `../server` after it changes (needs Node): `node tools/export.mjs`.

## Not done yet

- **Estimated ping in the server browser.** The Worker gets a rough location from Cloudflare. This server would need a GeoIP database, so it
  shows no ping, and full games go last.
- **The relay's monthly traffic.** It isn't watched: a self-hosted relay's traffic is your own. Use coturn's own quotas (`total-quota`, `max-bps`).
- **The game asks Cloudflare's STUN server** for its address while hole punching, whatever server it uses. A STUN server of your own would need
  a game setting.
- **One database connection.** Every request takes its turn. That's plenty for a community server; a very busy one would want more. Until then,
  raising the host poll and lobby times on the admin page (Relay tab, Limits) cuts most of the load: most requests are hosts waiting for joiners.
- **A Docker image and Windows service notes.**
