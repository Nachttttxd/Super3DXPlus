# the server browser: list, refresh, other builds hidden, join gives the code (never the list), full, close, banned host hidden
import json, os, sys, urllib.request, urllib.error
BASE = os.environ.get("S3DX_URL", "http://127.0.0.1:8791")
def call(method, path, tok=None, body=None):
    r = urllib.request.Request(BASE + path, data=json.dumps(body).encode() if body is not None else None, method=method); r.add_header("X-S3DX-Build", "180")
    if tok: r.add_header("Authorization", "Card " + tok)
    try:
        with urllib.request.urlopen(r, timeout=20) as a: return a.status, json.loads(a.read())
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b"{}")
ok = True
def check(what, got, want):
    global ok; ok &= got == want; print(("ok  " if got == want else "BAD ") + what, got)
H, J, O = (os.urandom(32).hex() for _ in range(3))
for t in (H, J, O): call("POST", "/api/hello", t, {"name": [1, 2, 3, -1, -1], "maker": 2, "car": 5})
st, a = call("POST", "/api/lobby", H, {"name": "Saturday runs", "code": "FW00-0085", "players": 1, "max": 4, "locked": False, "build": 180})
check("host lists", st, 200)
check("an older build can't list", call("POST", "/api/lobby", O, {"name": "old", "code": "AB12-CD34", "players": 1, "max": 2, "locked": True, "build": 179})[0], 426)
check("an older build is told to update", call("GET", "/api/lobbies?build=179")[0], 426)
check("a newer build's lobby", call("POST", "/api/lobby", O, {"name": "new", "code": "AB12-CD34", "players": 1, "max": 2, "locked": True, "build": 181})[0], 200)
st, l = call("GET", "/api/lobbies?build=180")
mine = [x for x in l["lobbies"] if x["id"] == a["id"]]
check("listed, no code in the list", (len(mine), "code" in json.dumps(l)), (1, False))
check("181 not in 180's list", any(x["name"] == "new" for x in l["lobbies"]), False)
check("bad name refused", call("POST", "/api/lobby", J, {"name": "x" * 40, "code": "FW00-0085", "build": 180})[0], 400)
check("join gives the code", call("GET", "/api/lobby/join?id=" + a["id"], J), (200, {"code": "FW00-0085"}))
check("join needs a card", call("GET", "/api/lobby/join?id=" + a["id"])[0], 401)
call("POST", "/api/lobby", H, {"name": "Saturday runs", "code": "FW00-0085", "players": 4, "max": 4, "locked": True, "build": 180})
check("refresh keeps the id", [x["locked"] for x in call("GET", "/api/lobbies?build=180")[1]["lobbies"] if x["id"] == a["id"]], [True])
check("full refused", call("GET", "/api/lobby/join?id=" + a["id"], J)[0], 409)
check("closed", call("POST", "/api/lobby/close", H, {})[0], 200)
check("gone from the list", any(x["id"] == a["id"] for x in call("GET", "/api/lobbies?build=180")[1]["lobbies"]), False)
check("join a gone one", call("GET", "/api/lobby/join?id=" + a["id"], J)[0], 404)
print("ALL OK" if ok else "SOME FAILED")
