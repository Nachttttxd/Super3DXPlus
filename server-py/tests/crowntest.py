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
