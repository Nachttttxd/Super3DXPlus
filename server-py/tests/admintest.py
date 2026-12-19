# the admin calls: roles, what a moderator may not do, the log; with cards made by crowntest.py and a rude name
import hashlib, json, os, struct, sys, urllib.request, urllib.error, zlib
BASE = os.environ.get("S3DX_URL", "http://127.0.0.1:8791")
OWNER = open(sys.argv[1]).read().split("=", 1)[1].strip()
def call(path, key, body=None, raw=False):
    r = urllib.request.Request(BASE + "/admin/api/" + path, data=json.dumps(body).encode() if body is not None else None, method="POST" if body is not None else "GET"); r.add_header("X-S3DX-Build", "180")
    r.add_header("Authorization", "Admin " + key)
    if body is not None: r.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(r, timeout=20) as a: return a.status, (a.read() if raw else json.loads(a.read()))
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b"{}")
ok = True
def check(what, got, want):
    global ok
    ok &= got == want
    print(("ok  " if got == want else "BAD ") + what, got)
# a card with a rude name (namedb numbers for f,u,c,k: found from the table)
def card_call(path, tok, body):
    r = urllib.request.Request(BASE + path, data=body, method="POST"); r.add_header("Authorization", "Card " + tok); r.add_header("X-S3DX-Build", "180")
    with urllib.request.urlopen(r, timeout=20) as a: return a.status
check("wrong key", call("me", "x" * 40)[0], 401)
check("owner", call("me", OWNER)[1].get("role"), "owner")
st, m = call("mod-add", OWNER, {"name": "Tester"}); MOD = m["key"]; check("mod made", st, 200)
check("mod signs in", call("me", MOD)[1].get("role"), "mod")
st, c = call("crowns", MOD); check("mod sees crowns", (st, len(c["crowns"])), (200, 1))
holder = c["crowns"][0]["card"]["id"]
st, b = call("run?card=%s&area=0" % holder, MOD, raw=True)
head, z = b.split(b"\0", 1); run = zlib.decompress(z)
check("mod downloads the crown's run", (st, json.loads(head)["run_len"] == len(run)), (200, True))
check("mod cannot remove a crown", call("crown-remove", MOD, {"area": 0})[0], 403)
check("mod cannot ban", call("ban", MOD, {"card": holder, "ban": True})[0], 403)
check("mod cannot delete runs", call("delete-runs", MOD, {"card": holder})[0], 403)
check("mod cannot read the log", call("log", MOD)[0], 403)
check("mod cannot make mods", call("mod-add", MOD, {"name": "x"})[0], 403)
check("mod reports", call("report", MOD, {"card": holder, "why": "too fast"})[0], 200)
st, f = call("cards?flagged=1", MOD); check("reported card is listed", [x["flagged"] for x in f["cards"] if x["id"] == holder], [2])
check("owner removes the crown", call("crown-remove", OWNER, {"area": 0})[0], 200)
check("crowns now", len(call("crowns", OWNER)[1]["crowns"]), 0)
check("owner bans", call("ban", OWNER, {"card": holder, "ban": True})[0], 200)
check("owner deletes runs", call("delete-runs", OWNER, {"card": holder})[1].get("runs"), 1)
st, l = call("log", OWNER); print("log:"); [print("   ", x["who"], "|", x["what"]) for x in l["log"]]
mods = call("mods", OWNER)[1]["mods"]
check("owner removes the mod", call("mod-remove", OWNER, {"id": mods[-1]["id"]})[0], 200)
check("removed mod's key stops", call("me", MOD)[0], 401)
print("ALL OK" if ok else "SOME FAILED")
