# two challengers of one crown: the first win in takes it, the other is told who has it now (taken)
import hashlib, json, os, sys, threading
sys.path.insert(0, os.path.dirname(__file__))
from crowntest import call, race
cid = lambda t: hashlib.sha256(t.encode()).hexdigest()
X, A, B, Y = (os.urandom(32).hex() for _ in range(4))
t = json.loads(call("GET", "/api/top", X)[1])["crowns"][0]
opp = {"opp": t["card"]} if t and "card" in t else {"starter": [1, 100]}
print("X takes the crown:", race(X, [1, 1, 1, -1, -1], opp, 1, 1)[1]["crown"])
out = {}
def go(k, tok): out[k] = race(tok, [2, 2, 2, -1, -1] if k == "A" else [4, 4, 4, -1, -1], {"opp": cid(X)}, 1, 1)[1]
th = [threading.Thread(target=go, args=(k, v)) for k, v in (("A", A), ("B", B))]
[x.start() for x in th]; [x.join() for x in th]
win = [k for k in out if out[k]["crown"]]
print("both beat X at once: crown to", win)
lose = "B" if win == ["A"] else "A"
tk = out[lose]["taken"]
want = cid(A if win == ["A"] else B)
print("the other told:", tk and tk["card"] == want, "defences", tk and tk["defences"])
holder = json.loads(call("GET", "/api/top", X)[1])["crowns"][0]["card"]
print("holder is the winner:", holder == want)
r = race(Y, [5, 5, 5, -1, -1], {"opp": cid(X)}, 1, 1)[1]
print("Y beats X later: crown", r["crown"], "taken by winner:", r["taken"] and r["taken"]["card"] == want)
r = race(Y, [5, 5, 5, -1, -1], {"opp": cid(X)}, 0, 1)[1]
print("Y loses to X later: taken", r["taken"], "| holder kept:", json.loads(call("GET", "/api/top", X)[1])["crowns"][0]["card"] == want)
