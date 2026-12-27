# No port forwarding: hole punching and the relay

With online services on, players can host and join online games without touching their router.

1. **UPnP** (as before): the game asks the router to open its port.
2. **Hole punching** (free): the host's game asks Cloudflare's STUN server what address its socket is seen at, and registers it with this server under its room code. A joiner asks this server for that address and leaves its own. The host then sends a few packets to the joiner, and both routers let the other's packets in. This works on most home routers.
3. **The relay** (Cloudflare TURN, paid past a free allowance): if nothing has got through after 6 seconds, the joiner asks this server for relay credentials and plays through Cloudflare. The host doesn't need to do anything. It always works, but it costs money past 1,000 GB a month ($0.05 a GB after that).

Players don't choose any of this. The log says which way the game connected.

**Punching is on by default. The relay is off until you turn it on in the admin page.**

## Setting up the relay

You need four values and one webhook.

1. **A TURN key.** In the Cloudflare dashboard, go to **Realtime > TURN Server > Create**. Copy the **Key ID** and the **API token**. The token is shown only once.
2. **An analytics token**, so the server can watch how much the relay is used, and how many requests the server gets. Go to **My Profile > API Tokens > Create Token > Custom token**. Set the permission to **Account > Account Analytics > Read**, limited to your account. Copy the token.
3. **Your account ID.** It's on the right side of **Workers & Pages > Overview**.
4. **A webhook for warnings.** In Discord, open the channel settings and go to **Integrations > Webhooks > New Webhook > Copy Webhook URL**. A Slack incoming webhook works too.

Then, from `server/`:

    npx wrangler secret put TURN_KEY_ID
    npx wrangler secret put TURN_KEY_TOKEN
    npx wrangler secret put CF_ACCOUNT_ID
    npx wrangler secret put CF_API_TOKEN
    npx wrangler secret put ALERT_WEBHOOK

Then open the admin page's **Relay** tab:

- Press **Send a test warning** and check that it arrives.
- Wait up to 5 minutes until "This month" says it was read from Cloudflare's analytics.
- Set the limits, then press **Turn on**.

## What keeps the bill down

The server enforces all of these. None of them depends on the game behaving.

- **Monthly cap**, 800 GB by default, under the 1,000 GB Cloudflare doesn't charge for. Every 5 minutes a cron reads the month's relay traffic from Cloudflare. At the cap it turns the relay off, revokes every live credential (games on the relay drop), and sends a warning. It stays off until you turn it on again, even in the next month.
- **Warnings** at 100, 400 and 700 GB by default. These go to the webhook and are listed on the Relay tab.
- **Fails safe.** If the traffic can't be read for an hour, the relay turns itself off and warns you. A relay credential is never given out unless the use is known and under the cap. Without `CF_API_TOKEN` the relay can't be turned on at all.
- **Per card:** 8 relay sessions a day.
- **Everyone together:** 60 relay sessions an hour. Past that new sessions are refused, and you get a warning.
- **Only for real games:** a credential is given only to someone joining a game that is registered right now. Each credential lasts 3 hours and is tied to the card in Cloudflare's analytics (`customIdentifier`).
- **Off switch:** **Turn off now** on the Relay tab stops it at once and revokes all live credentials. Punching has its own switch.

A race uses roughly 10–20 KB/s per player through the relay, so 800 GB is thousands of hours of racing. Worst case past the cap: a check runs every 5 minutes, so traffic in the minutes before the cron notices can go over. With the default hourly limit and Cloudflare's per-session speed limit, that's at most a few dollars.

## On your Cloudflare account

Cloudflare has no hard spending cap. It's still worth doing these:

- **Billing alerts:** under **Notifications > Add > Billing**, add a **Usage Based Billing** alert if Realtime/TURN is listed for your account. It's a second warning that doesn't depend on this server.
- **A card with a limit:** pay Cloudflare with a card that has its own spending limit (a virtual card, or one with a low limit). Then a mistake can't become a large charge.
- **Workers plan:** a host polls this server every 2 seconds while its lobby has room. On the free plan, Workers stop answering past 100,000 requests a day, which costs nothing. If that runs high, raise "Host poll every" on the Relay tab.

## The panic switch and old games

- **Panic:** the Relay tab's **PANIC: turn everything off** button stops every online service at once. Every `/api/` call then gets one small
  answer: 503 `disabled`. In the game, the server shows as "online, but currently disabled", with RETURN, and OFFLINE MODE on the ghost battle screen.
  The admin page keeps working. If the database itself is what's costing money, set a Worker variable `PANIC` = `1` in Cloudflare
  (**Workers & Pages > your Worker > Settings > Variables and Secrets**). That needs no database read; remove the variable to turn panic off.
- **Oldest game let in** (`min_build`, 180 by default): a game whose versus protocol (`VS_BUILD` in `src/app.c`, sent as `X-S3DX-Build`) is older
  gets 426 `outdated`. The game then says it needs updating and points to the releases page. Direct connect still works for those games.
  Raise it whenever `VS_BUILD` goes up and the new release is out.

## Monitoring

The cron (every 5 minutes) also reads the Worker's requests and errors for the day (UTC) from the same analytics token. It warns at 70,000 and
90,000 requests by default (the free plan stops answering at 100,000; change the thresholds on the Relay tab), and when more than 5% of the day's
requests are errors. Each warning goes out once a day. On Workers Paid, which has no daily limit, set "Daily request limit" on the Relay tab to 0
and raise the thresholds (its $5 a month covers 10 million requests, about 330,000 a day).

Warnings go to the webhook, and also by email if you want: set **Warnings by email** on the Relay tab and add a free [Resend](https://resend.com) key:

    npx wrangler secret put RESEND_KEY

Without a domain verified at Resend, mail comes from Resend's test sender and only reaches the address the Resend account was made with. Use that
address, or verify a domain there and set `ALERT_FROM` (for example `Super3DX+ <alerts@yourdomain>`) as a Worker variable.

## Testing on one PC

`work/online/miniturn.py` (in the dev tree) is a small TURN and STUN server for tests. With `TURN_TEST="<ip>:3479|test|secret"` and `ALLOW_LAN="1"` in `server/.dev.vars` (never on a real server), `wrangler dev` hands out credentials for it. Start the game with `MT3DX_STUN=<ip>:3479`, and `MT3DX_RELAY_NOW=1` on the joiner to force the relay.

## Calls

| Call | What |
| --- | --- |
| `POST /api/punch/host {code, ip, port}` | The host registers its public address under its room code. It's refreshed every 30 s and dropped 2 minutes after the last poll. `409` if another card holds the code. |
| `POST /api/punch/poll {code}` | The host's joiners since the last poll (their addresses, then deleted). Answers `next`: how many seconds until the next poll. |
| `POST /api/punch/join {code[, ip, port]}` | A joiner gets the host's address and leaves its own (kept 60 s). Answers `relay: true` when a relay would be given. |
| `POST /api/punch/close {code}` | The host stops hosting. |
| `POST /api/relay {code}` | Relay credentials `{host, port, username, credential, ttl}`. `503` relay off or busy, `429` this card's daily limit, `404` no such game. |
