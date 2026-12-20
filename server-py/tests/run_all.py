"""Every test against a fresh server: a new data folder and config in a temporary folder, a free port, the server started and stopped.

    python tests/run_all.py

The same scripts test the Cloudflare Worker (set S3DX_URL and pass its .dev.vars to the admin tests). Exit code 0: all passed."""
import json, os, secrets, socket, subprocess, sys, tempfile, time, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.join(os.path.dirname(HERE), "s3dx_server.py")


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def main():
    tmp = tempfile.mkdtemp(prefix="s3dx-test-")
    port = free_port()
    key = secrets.token_hex(20)
    cfg = {"name": "Test Server", "listen": "127.0.0.1", "port": port, "data": os.path.join(tmp, "data"), "admin_key": key, "allow_lan": True,
           "turn": {"host": "127.0.0.1", "port": 3479, "secret": secrets.token_hex(16)}, "admin_per_min": 1000}
    with open(os.path.join(tmp, "cfg.json"), "w") as f:
        json.dump(cfg, f)
    with open(os.path.join(tmp, "key.txt"), "w") as f:
        f.write("ADMIN_KEY=" + key)
    log = open(os.path.join(tmp, "server.log"), "w")
    srv = subprocess.Popen([sys.executable, SERVER, "--config", os.path.join(tmp, "cfg.json")], stdout=log, stderr=subprocess.STDOUT)
    url = "http://127.0.0.1:%d" % port
    env = dict(os.environ, S3DX_URL=url, PYTHONIOENCODING="utf-8", S3DX_ADMIN_KEY=key)
    try:
        for _ in range(50):
            try:
                urllib.request.urlopen(url + "/api/info", timeout=1).read()
                break
            except OSError:
                time.sleep(0.2)
        else:
            print("the server did not start; its log:", os.path.join(tmp, "server.log"))
            return 1

        def relay_on():  # (the relay starts off; the punch test asks for it)
            r = urllib.request.Request(url + "/admin/api/relay", data=b'{"relay_on":true}', method="POST")
            r.add_header("Authorization", "Admin " + key)
            urllib.request.urlopen(r, timeout=10).read()

        steps = [("api", ["apitest.py"]), ("lobby", ["lobbytest.py"]), ("crown", ["crowntest.py"]), ("race", ["racetest.py"]),
                 ("relay on", None), ("punch", ["punchtest.py"]), ("time attack", ["tatest.py", os.path.join(tmp, "key.txt")]),
                 ("crown again", ["crowntest.py"]), ("admin", ["admintest.py", os.path.join(tmp, "key.txt")])]
        failed = []
        for name, args in steps:
            if args is None:
                relay_on()
                continue
            p = subprocess.run([sys.executable, os.path.join(HERE, args[0])] + args[1:], cwd=HERE, env=env, capture_output=True, text=True, encoding="utf-8", timeout=300)
            out = (p.stdout + p.stderr).strip().splitlines()
            bad = p.returncode != 0 or any(l.startswith("BAD") for l in out) or (out and ("FAILED" in out[-1]))
            print(("FAIL " if bad else "ok   ") + name)
            if bad:
                failed.append(name)
                print("\n".join("     " + l for l in out[-15:]))
        print("ALL OK" if not failed else "FAILED: " + ", ".join(failed))
        return 1 if failed else 0
    finally:
        srv.terminate()
        srv.wait(10)
        log.close()


if __name__ == "__main__":
    sys.exit(main())
