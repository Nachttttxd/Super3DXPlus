# the server's calls, as the game will make them: two cards, a ghost each, the checks that refuse bad runs
import hashlib, hmac, struct, json, os, sys, urllib.request, urllib.error, zlib
BASE = os.environ.get("S3DX_URL", "http://127.0.0.1:8791")
def call(method, path, tok=None, body=None):
    r = urllib.request.Request(BASE + path, data=body, method=method); r.add_header("X-S3DX-Build", "180")
    if tok: r.add_header("Authorization", "Card " + tok)
    try:
        with urllib.request.urlopen(r, timeout=20) as a: return a.status, a.read()
    except urllib.error.HTTPError as e: return e.code, e.read()
def token(key): return hmac.new(key, BASE.encode(), hashlib.sha256).hexdigest()
A, B = token(os.urandom(32)), token(os.urandom(32))
ok = True
def check(what, got, want):
    global ok
    good = got == want
    ok &= good
    print(("ok  " if good else "BAD ") + what, got)
st, b = call("GET", "/api/info"); check("info", (st, json.loads(b)["game"]), (200, "super3dx"))
check("no card", call("POST", "/api/hello", None, b"{}")[0], 401)
hello = lambda t, n: call("POST", "/api/hello", t, json.dumps({"name": n, "maker": 2, "car": 5}).encode())[0]
check("hello A", hello(A, [10, 11, 12, -1, -1]), 200)
check("hello B", hello(B, [20, 21, -1, -1, -1]), 200)
check("bad name", hello(A, [1, 2]), 400)
def ghost(tok, ms, samples, area=0, level=4, damage=False):
    import runmk; run = runmk.run(samples)
    g = {"area": area, "level": level, "ms": ms, "run_len": len(run), "run_sum": zlib.crc32(run), "name": [10, 11, 12, -1, -1], "maker": 2, "car": 5, "cls": 10}
    z = zlib.compress(run)
    if damage: z = zlib.compress(run[:-52] + bytes(52))
    return call("POST", "/api/ghost", tok, json.dumps(g).encode() + b"\0" + z)
check("ghost A", ghost(A, 120000, 2400)[0], 200)
check("ghost A again (replaces)", ghost(A, 118000, 2360)[0], 200)
check("too few samples", ghost(A, 120000, 1000)[0], 400)
check("damaged run", ghost(A, 120000, 2400, damage=True)[0], 400)
check("bad area", ghost(A, 120000, 2400, area=9)[0], 400)
st, b = call("GET", "/api/ghosts?area=0&level=4", B); L = json.loads(b)["ghosts"]
check("B sees A's ghost", (st, len(L), L[0]["ms"] if L else None), (200, 1, 118000))
st, b = call("GET", "/api/ghosts?area=0&level=4", A); check("A does not see its own", len(json.loads(b)["ghosts"]), 0)
cid = L[0]["card"] if L else "0" * 64
st, z = call("GET", "/api/run?card=%s&area=0" % cid, B)
run = zlib.decompress(z) if st == 200 else b""
check("run fetched whole", (st, len(run), zlib.crc32(run)), (200, L[0]["run_len"], L[0]["run_sum"]) if L else None)
check("no run there", call("GET", "/api/run?card=%s&area=3" % cid, B)[0], 404)
print("ALL OK" if ok else "SOME FAILED")
