"""The phone's own setup (setup-termux.sh runs it, in Termux): the game folder found and checked, the data converted (or brought up to date),
the app built from the ready-made parts with the data inside, signed with a key kept beside it in the phone's storage, and handed to Android's
installer. Four steps, few questions: the script does the thinking (docs/ANDROID_ON_DEVICE.md)."""
import json
import os
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from setupkit import ROOT, say, ask, yes, step, run_logged, explain_failure, scan_games, DATA_WEIGHTS  # noqa: E402

sys.path.insert(0, ROOT)
import build  # noqa: E402  (build.py: the game picker, the data's fingerprints)

SHARED = "/sdcard"
OUT_DIR = os.path.join(SHARED, "Download")
KEEP = os.path.join(SHARED, "Super3DXPlus")  # (the signing key and the apps: in the phone's storage, kept if Termux is removed)
DATA = os.path.join(ROOT, "data")
APPS = {"Export": ("com.wmmt.port.export", "Super3DX+ (Export)"), "Japan": ("com.wmmt.port", "Super3DX+ (Japan)")}


def pick_found(found):
    """the game folder to start from among those found: asked only when there is a choice"""
    usable = [(g, v) for g, v in found if v]
    if len(usable) == 1:
        return usable[0][0]
    if not usable:
        return None
    say("\nI found these copies of the game:")
    for i, (g, v) in enumerate(usable, 1):
        say("  %d) %s  (%s version)" % (i, g, v))
    say("  %d) another folder" % (len(usable) + 1))
    while True:
        a = ask("Which one? [1] ", "1").strip()
        if a.isdigit() and 1 <= int(a) <= len(usable):
            return usable[int(a) - 1][0]
        if a.isdigit() and int(a) == len(usable) + 1:
            return None


def keystore():
    """the signing key: the one kept in the phone's storage (so a reinstalled Termux signs the same way), else the one here, else a new one"""
    here = os.path.join(ROOT, ".super3dx", "android", "debug.keystore")
    kept = os.path.join(KEEP, "signing-key.keystore")
    os.makedirs(os.path.dirname(here), exist_ok=True)
    if os.path.isfile(kept) and not os.path.isfile(here):
        shutil.copyfile(kept, here)
    return here, kept


def data_plan(md5, jp):
    """what the data needs: ("none" | "steps" | "all", [the quick steps])"""
    info = build.read_info(DATA)
    if not info or info.get("main_md5") != md5 or bool(info.get("gemballa")) != bool(jp) or not os.path.isfile(os.path.join(DATA, "menu.bin")):
        return "all", []
    redo = build.steps_to_redo(info)
    if redo is None:
        return "all", []
    return ("steps", redo) if redo else ("none", [])


def run(argv):
    total = 4
    step(1, total, "the tools")
    build.ensure_modules()
    say("Python, the compiler and ffmpeg: ready.")
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(errors="replace")
        except Exception:
            pass
    free = shutil.disk_usage(ROOT).free / 2 ** 30
    if free < 8:
        say("\nOnly %.0f GB free here: the data and the app need about 8 GB while they are made (and the installed app 3 GB)." % free)
        if not yes("Carry on anyway?", False):
            return 1

    step(2, total, "your game")
    folder = argv[0] if argv else None
    if not folder:
        say("Looking for your game in the phone's storage...")
        found = scan_games([SHARED])
        folder = pick_found(found)
        also = [g for g, _ in found]
    else:
        also = []
    picked = build.choose_game(folder, None, also)
    if not picked:
        return 1
    game, md5, region, jp = picked
    if jp:
        os.environ["SUPER3DX_GEMBALLA"] = jp
    else:
        os.environ.pop("SUPER3DX_GEMBALLA", None)
    pkg, label = APPS.get(region, APPS["Export"])

    step(3, total, "the game's data")
    how, steps = data_plan(md5, jp)
    log = os.path.join(ROOT, "build", "logs", "termux-%s.txt" % time.strftime("%Y%m%d-%H%M%S"))
    t0 = time.time()
    if how == "none":
        say("The data from your last build is still up to date: nothing to convert.")
    else:
        if how == "all":
            say("Converting the game's data: about 10 minutes on a handheld, nothing to do meanwhile. Keep the device plugged in and Termux open.")
            cmd = [sys.executable, os.path.join(ROOT, "build.py"), "data", game]
            weights = DATA_WEIGHTS
        else:
            say("Most of the data from your last build is still good: only %s made again (a few minutes)." % ", ".join(steps))
            cmd = [sys.executable, os.path.join(ROOT, "tools", "pipeline.py"), "gen", game, "--phys"]
            weights = None
        say("(everything is also written to %s)\n" % os.path.relpath(log, ROOT))
        rc = run_logged(cmd, log, weights, "converting")
        for s in (steps if how == "steps" and rc == 0 else []):
            if s not in build.GEN_STEPS:
                rc = run_logged([sys.executable, os.path.join(ROOT, "tools", "pipeline.py"), "convert", game, "--only", s], log + "." + s + ".txt")
                if rc:
                    break
        if rc:
            explain_failure(log, rc)
            return 1
        if region == "Export" and not jp:
            build.drop_gemballa(DATA)
        build.write_info(DATA, md5, region, game)
    say("Data ready (%d minutes)." % ((time.time() - t0) // 60))

    step(4, total, "the app")
    ks, kept = keystore()
    out = os.path.join(OUT_DIR, "Super3DXPlus-%s.apk" % region)
    rc = subprocess.run([sys.executable, os.path.join(ROOT, "platform", "android", "build_apk.py"), "--out", out, "--pkg", pkg, "--label", label,
                         "--embed", DATA, "--keystore", ks], cwd=ROOT).returncode
    if rc:
        say("\nThe app could not be built (the message is above). Run this again after fixing it; the data is kept.")
        return 1
    os.makedirs(KEEP, exist_ok=True)
    if not os.path.isfile(kept):
        shutil.copyfile(ks, kept)
        say("\nThe app's signing key is kept in %s: an update installs over the app (keeping your saves) only when it is signed with it, so "
            "keep that file." % kept)
    say("\nThe app is ready: %s" % out)
    say("To install it: Android asks which app opens it; choose Package installer (not Termux), allow installing from this source if asked,")
    say("then Install. It keeps your saves when it updates an earlier one built here. The first start copies the data: a minute or two.")
    if shutil.which("termux-open") and yes("\nOpen the installer now?"):
        subprocess.run(["termux-open", "--content-type", "application/vnd.android.package-archive", out])
    say("\nAfter a new version of Super3DX+, run the same command again: it updates the code and redoes only what changed.")
    say("The data folder (%s, about 3 GB) is kept for that; delete it if you need the space." % DATA)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(run(sys.argv[1:]))
    except KeyboardInterrupt:
        sys.exit("\nStopped. Run the same command again whenever you like: finished work is kept.")
