import json, os, sys, urllib.request, urllib.error
U = os.environ.get("S3DX_URL", "http://127.0.0.1:8791")
def call(path, tok, body=None):
    r = urllib.request.Request(U + path, data=json.dumps(body).encode() if body is not None else None, method="POST" if body is not None else "GET"); r.add_header("X-S3DX-Build", "180")
    if tok: r.add_header("Authorization", "Card " + tok)
    try:
        return 200, json.loads(urllib.request.urlopen(r, timeout=20).read())
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b"{}")
ok = True
def want(what, got, exp):
    global ok
    good = got == exp
    ok &= good
    print(("OK  " if good else "BAD ") + what, got if not good else "")
host, join = os.urandom(32).hex(), os.urandom(32).hex()
for t in (host, join): call("/api/hello", t, {"name": [1, 2, 3, -1, -1], "maker": 2, "car": 5})
code = "QW12ER34"
want("join before host", call("/api/punch/join", join, {"code": code})[0], 404)
st, r = call("/api/punch/host", host, {"code": code, "ip": "203.0.113.5", "port": 40001}); want("host", (st, r.get("ok")), (200, True))
want("other card same code", call("/api/punch/host", join, {"code": code, "ip": "203.0.113.6", "port": 1})[0], 409)
want("bad ip", call("/api/punch/host", host, {"code": code, "ip": "300.1.1.1", "port": 1})[0], 400)
st, r = call("/api/punch/join", join, {"code": code, "ip": "198.51.100.7", "port": 5555}); want("join", (st, r.get("ip"), r.get("port"), r.get("relay")), (200, "203.0.113.5", 40001, True))
st, r = call("/api/punch/poll", host, {"code": code}); want("poll", (st, r.get("joins")), (200, [{"ip": "198.51.100.7", "port": 5555}]))
st, r = call("/api/punch/poll", host, {"code": code}); want("poll empty", (st, r.get("joins")), (200, []))
want("poll other card", call("/api/punch/poll", join, {"code": code})[0], 404)
# the host's LAN address: to a joiner asking from the same address as the host (the tests: both from here), private ranges only
call("/api/punch/host", host, {"code": code, "ip": "203.0.113.5", "port": 40001, "lan": "192.168.1.20", "lan_port": 40001})
st, r = call("/api/punch/join", join, {"code": code}); want("lan to the same house", (st, r.get("lan"), r.get("lan_port")), (200, "192.168.1.20", 40001))
call("/api/punch/host", host, {"code": code, "ip": "203.0.113.5", "port": 40001, "lan": "8.8.8.8", "lan_port": 40001})
st, r = call("/api/punch/join", join, {"code": code}); want("no public lan", (st, r.get("lan")), (200, None))
call("/api/punch/host", host, {"code": code, "ip": "203.0.113.5", "port": 40001})
st, r = call("/api/relay", join, {"code": code}); want("relay", (st, bool(r.get("username")) and bool(r.get("credential")), r.get("port")), (200, True, 3479))  # (a fixed test user, or "<expiry>:<who>" from a shared secret)
want("relay unknown game", call("/api/relay", join, {"code": "ZZZZ9999"})[0], 404)
n = 1
while True:
    st, r = call("/api/relay", join, {"code": code}); n += 1
    if st != 200: break
want("relay per-card limit after 8", (st, n), (429, 9))
want("close", call("/api/punch/close", host, {"code": code})[0], 200)
want("join after close", call("/api/punch/join", join, {"code": code})[0], 404)
print("ALL OK" if ok else "FAILED")
