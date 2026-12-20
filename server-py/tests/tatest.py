# time attack: submit, keep-best, flag a much faster time, the public board hides it, the admin page sees it; mod vs owner
import json, os, struct, sys, urllib.request, urllib.error, zlib
BASE = os.environ.get("S3DX_URL", "http://127.0.0.1:8791")
OWNER = open(sys.argv[1]).read().split("=", 1)[1].strip()
def call(method, path, auth, body=None):
    r = urllib.request.Request(BASE + path, data=body, method=method); r.add_header("Authorization", auth); r.add_header("X-S3DX-Build", "180")
    if body is not None and path.startswith("/admin"): r.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(r, timeout=20) as a: return a.status, a.read()
    except urllib.error.HTTPError as e: return e.code, e.read()
def adm(path, key=OWNER, body=None):
    st, b = call("POST" if body is not None else "GET", "/admin/api/" + path, "Admin " + key, json.dumps(body).encode() if body is not None else None)
    try: return st, json.loads(b)
    except Exception: return st, b
def run(n):
    import runmk
    return runmk.run(n)
def ta(tok, course, ms, car=(2, 5), name=[1,2,3,-1,-1]):
    r = run(int(ms / 50))
    g = {"course": course, "ms": ms, "run_len": len(r), "run_sum": zlib.crc32(r), "name": name, "maker": car[0], "car": car[1], "power": 17, "handling": 16, "cls": 20}
    st, b = call("POST", "/api/ta", "Card " + tok, json.dumps(g).encode() + b"\0" + zlib.compress(r)); return st, json.loads(b)
ok = True
def check(what, got, want):
    global ok; ok &= got == want; print(("ok  " if got == want else "BAD ") + what, got)
import hashlib
A, B, C = (os.urandom(32).hex() for _ in range(3))
cid = lambda t: hashlib.sha256(t.encode()).hexdigest()
for t, n in ((A, "1,1,1,-1,-1"), (B, "2,2,2,-1,-1"), (C, "3,3,3,-1,-1")): call("POST", "/api/hello", "Card " + t, json.dumps({"name": [int(x) for x in n.split(",")], "maker": 2, "car": 5}).encode())
def ids(): return [r["ms"] for r in json.loads(call("GET", "/api/ta/top?course=4", "Card " + A)[1])["top"]]
check("A 200 s", ta(A, 4, 200000)[1].get("kept"), True)
check("A slower, not kept", ta(A, 4, 210000)[1].get("kept"), False)
check("A 198 s kept", ta(A, 4, 198000)[1].get("kept"), True)
check("A in another car", ta(A, 4, 199000, car=(1, 0))[1].get("kept"), True)
b = ta(B, 4, 199500)[1]
check("B 199 s", b.get("kept"), True)
check("B's place: 2 of 2, 2 of 2 in its car", [b.get(k) for k in ("rank", "of", "car_rank", "car_of")], [2, 2, 2, 2])
a = ta(A, 4, 205000)[1]
check("A slower: its place still told", [a.get(k) for k in ("kept", "rank", "of", "car_rank", "car_of")], [False, 1, 2, 1, 2])
a = ta(A, 4, 200000, car=(1, 3))[1]
check("A in a third car: alone in it", [a.get(k) for k in ("rank", "of", "car_rank", "car_of")], [1, 2, 1, 1])
check("board: each card's best", ids(), [198000, 199500])
check("filter by car 1/0", [r["ms"] for r in json.loads(call("GET", "/api/ta/top?course=4&maker=1&car=0", "Card " + A)[1])["top"]], [199000])
check("C 150 s (BS) kept", ta(C, 4, 150000)[1].get("kept"), True)
check("players don't see the flagged one", ids(), [198000, 199500])
st, f = adm("ta-flagged"); check("admin sees it flagged", [(r["ms"], r["flagged"]) for r in f["rows"]], [(150000, 1)])
check("admin board has it first", [r["ms"] for r in adm("ta?course=4")[1]["rows"]], [150000, 198000, 199500])
st, m = adm("mod-add", body={"name": "Tester"}); MOD = m["key"]
k = {"card": cid(C), "course": 4, "maker": 2, "car": 5}
st, b = adm("ta-run?card=%s&course=4&maker=2&car=5" % cid(C), MOD); print(st, b) if isinstance(b, dict) else None; head, z = b.split(b"\0", 1)
check("mod downloads it", (st, json.loads(head)["ms"], len(zlib.decompress(z))), (200, 150000, json.loads(head)["run_len"]))
check("mod cannot remove", adm("ta-remove", MOD, k)[0], 403)
check("mod reports", adm("ta-report", MOD, dict(k, why="impossible"))[0], 200)
check("owner removes", adm("ta-remove", body=k)[0], 200)
check("gone from admin board", [r["ms"] for r in adm("ta?course=4")[1]["rows"]], [198000, 199500])
check("its run is gone", adm("ta-run?card=%s&course=4&maker=2&car=5" % cid(C))[0], 404)
# pass: a fast-but-legit one
check("B 190 s (flagged)", ta(B, 4, 190000)[1].get("kept"), True)
check("mod passes it", adm("ta-ok", MOD, {"card": cid(B), "course": 4, "maker": 2, "car": 5})[0], 200)
check("now shown to players", ids(), [190000, 198000])
check("ban hides a card's times", (adm("ban", body={"card": cid(B), "ban": True})[0], ids()), (200, [198000]))
check("delete runs clears TA too", adm("delete-runs", body={"card": cid(A)})[1].get("ta"), 3)
# a player deletes its own: only the token's card (C's own call leaves B's time; B's own call takes it)
check("B back", adm("ban", body={"card": cid(B), "ban": False})[0], 200)
check("C deletes its own", json.loads(call("POST", "/api/mine/delete", "Card " + C, b"{}")[1]).get("ok"), True)
check("B's time still there", ids(), [190000])
check("B deletes its own", json.loads(call("POST", "/api/mine/delete", "Card " + B, b"{}")[1]).get("ta"), 1)
check("board empty", ids(), [])
check("no card: refused", call("POST", "/api/mine/delete", "Card " + "0" * 64, b"{}")[0] in (200, 401, 403), True)
print("log:"); [print("   ", x["who"], "|", x["what"]) for x in adm("log")[1]["log"][:8]]
print("ALL OK" if ok else "SOME FAILED")
