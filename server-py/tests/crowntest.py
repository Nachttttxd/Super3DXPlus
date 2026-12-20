import hashlib, hmac, json, os, struct, urllib.request, urllib.error, zlib
BASE = os.environ.get("S3DX_URL", "http://127.0.0.1:8791")
def call(method, path, tok, body=None):
    r = urllib.request.Request(BASE + path, data=body, method=method); r.add_header("Authorization", "Card " + tok); r.add_header("X-S3DX-Build", "180")
    try:
        with urllib.request.urlopen(r, timeout=20) as a: return a.status, a.read()
    except urllib.error.HTTPError as e: return e.code, e.read()
def run(samples):
    import runmk
    return runmk.run(samples)
def race(tok, name, opp, won, crown, car=(2, 5)):
    r = run(280)
    g = {"area": 0, "won": won, "metres": 20, "ms": 14000, "rematch": 0, "crown": crown, "run_len": len(r), "run_sum": zlib.crc32(r), "name": name, "maker": car[0], "car": car[1], "power": 17, "handling": 16, "cls": 20}
    g.update(opp)
    st, b = call("POST", "/api/race", tok, json.dumps(g).encode() + b"\0" + zlib.compress(r)); return st, json.loads(b)
C, D = os.urandom(32).hex(), os.urandom(32).hex()
cid = hashlib.sha256(C.encode()).hexdigest()
print("C beats the starter holder:", race(C, [2, 0, 7, 4, -1], {"starter": [1, 100]}, 1, 1))
print("D loses to C:", race(D, [3, 3, 3, -1, -1], {"opp": cid}, 0, 1))
st, b = call("GET", "/api/top", D); t = json.loads(b)["crowns"]
print("top area 0:", t[0]["card"][:8] if t[0] else None, "defences", t[0]["defences"] if t[0] else None, "| C is", cid[:8])
print("D beats C:", race(D, [3, 3, 3, -1, -1], {"opp": cid}, 1, 1))
st, b = call("GET", "/api/top", C); t = json.loads(b)["crowns"]; print("top area 0 now:", t[0]["card"][:8], "| D is", hashlib.sha256(D.encode()).hexdigest()[:8])
print("C's mailbox:", [(g["card"][:8], g["metres"]) for g in json.loads(call("GET", "/api/rematch", C)[1])["ghosts"]])
# decay: the hours sent with a crown (crown_decay_days, the owner's added hours)
t = json.loads(call("GET", "/api/top", C)[1])["crowns"]
h0 = t[0].get("hours")
print("decay hours of a fresh crown:", h0)
if h0 != 0: print("BAD: a fresh crown should count 0 hours")
akey = os.environ.get("S3DX_ADMIN_KEY")
if akey:
    def adm(path, body):
        r = urllib.request.Request(BASE + "/admin/api/" + path, data=json.dumps(body).encode(), method="POST"); r.add_header("Authorization", "Admin " + akey); r.add_header("content-type", "application/json")
        try:
            with urllib.request.urlopen(r, timeout=20) as a: return a.status
        except urllib.error.HTTPError as e: return e.code
    hrs = lambda: json.loads(call("GET", "/api/top", C)[1])["crowns"][0].get("hours")
    a = adm("crown-decay", {"area": 0, "add": 100}); h = hrs(); print("add 100 h:", a, "->", h)
    if (a, h) != (200, 100): print("BAD: added hours")
    a = adm("crown-decay", {"area": 0, "add": -500}); h = hrs(); print("take 500 h:", a, "->", h)
    if (a, h) != (200, 0): print("BAD: taken hours")
    a = adm("crown-decay", {"area": 5, "add": 10}); print("no crown in area 5:", a)
    if a != 404: print("BAD: no crown")
    a, b = adm("crown-decay-days", {"days": 0}), adm("crown-decay-days", {"days": -3}); print("days 0:", a, "bad days:", b)
    if (a, b) != (200, 400): print("BAD: days")
    adm("crown-decay-days", {"days": 15})
