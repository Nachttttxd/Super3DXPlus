"""Helpers shared by the guided setups (build.py wizard, and the Pi and Android setups): prompts, a logged child process, and plain-language
explanations of failures."""
import os
import re
import subprocess
import sys

ISSUES = "https://github.com/smolderyguest/Super3DXPlus/issues"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def say(*a):
    print(*a, flush=True)


def which(*names):
    import shutil
    for n in names:
        p = shutil.which(n)
        if p:
            return p
    return None


def ask(question, default=""):
    try:
        a = input(question).strip().strip('"').strip("'")
    except EOFError:
        return default
    return a or default


def yes(question, default=True):
    a = ask(question + (" [Y/n] " if default else " [y/N] "), "y" if default else "n").lower()
    return a.startswith("y")


def step(n, total, title):
    say("")
    say("=" * 78)
    say("Step %d of %d: %s" % (n, total, title))
    say("=" * 78)



def _fmt_time(s):
    s = int(max(0, s))
    return "%d:%02d" % (s // 60, s % 60) if s < 3600 else "%d:%02d:%02d" % (s // 3600, s // 60 % 60, s % 60)


def _fmt_size(n):
    return "%.1f GB" % (n / 2**30) if n >= 2**30 else "%.1f MB" % (n / 2**20) if n >= 2**20 else "%d KB" % (n // 1024)


class Bar:
    """a one-line progress bar at the bottom of the console, redrawn in place ("\\r"); the lines printed with line() go above it.
    Where the output is not a console (a log, a pipe) it prints a plain line now and then instead."""

    def __init__(self, label="", width=30):
        self.label, self.width, self.frac, self.extra, self.shown = label, width, 0.0, "", ""
        self.tty = sys.stdout.isatty()
        self.last_plain = -1
        import threading
        self.lock = threading.RLock()  # (the clock's thread redraws too)

    def _text(self):
        n = int(self.frac * self.width + 0.5)
        return "[%s%s] %3d%%  %s%s" % ("#" * n, "-" * (self.width - n), int(self.frac * 100), self.label, ("  " + self.extra) if self.extra else "")

    def _cols(self):
        try:
            import shutil
            return max(40, shutil.get_terminal_size((100, 24)).columns - 1)
        except Exception:
            return 99

    def update(self, frac=None, label=None, extra=None):
        with self.lock:
            self._update(frac, label, extra)

    def _update(self, frac, label, extra):
        if frac is not None:
            self.frac = min(1.0, max(0.0, frac))
        if label is not None:
            self.label = label
        if extra is not None:
            self.extra = extra
        if self.tty:
            t = self._text()[:self._cols()]
            sys.stdout.write("\r" + t + " " * max(0, len(self.shown) - len(t)))
            sys.stdout.flush()
            self.shown = t
        elif int(self.frac * 10) != self.last_plain:  # (every 10 %)
            self.last_plain = int(self.frac * 10)
            say(self._text())

    def clear(self):
        with self.lock:
            self._clear()

    def _clear(self):
        if self.tty and self.shown:
            sys.stdout.write("\r" + " " * len(self.shown) + "\r")
            sys.stdout.flush()
            self.shown = ""

    def line(self, text):
        with self.lock:
            self._clear()
            say(text)
            if self.tty:
                self._update(None, None, None)

    def done(self, text=None):
        self.update(1.0)
        if self.tty:
            sys.stdout.write("\n")
            self.shown = ""
        if text:
            say(text)


# The build's progress: build.py and tools/pipeline.py print "@@progress <name> <done|start>" lines (PROGRESS below), each part weighted by
# about how long it takes on a typical PC (its share of the whole). run_logged keeps those lines out of the console and draws the bar instead.
PROGRESS = "@@progress"


def progress(name, what="done"):
    if os.environ.get("SUPER3DX_PROGRESS"):  # (run_logged's child: plain runs of build.py print none)
        print("%s %s %s" % (PROGRESS, name, what), flush=True)


# the lines a progress bar leaves on the screen: what finished, what failed or warns, where things went (all of them are in the log)
SHOWN = re.compile(r" ok \(\d+ s\)|FAILED|FAIL\b|CONVERSION|Traceback|\b[Ee]rror|ERROR|\b[Ww]arning|WARNING|!!|cannot|could not|not found|missing|"
                   r"^\[?\s*Gemballa:|^built |^package:|^\s*\S+Error\b|^--- last lines")


def run_logged(cmd, logpath, weights=None, title="building"):
    """run a command, showing its output as it comes and keeping a copy in logpath; returns its exit code. With weights ({part: seconds}), the
    command's @@progress lines move an overall progress bar with the time left."""
    import time
    os.makedirs(os.path.dirname(logpath), exist_ok=True)
    env = dict(os.environ, PYTHONUNBUFFERED="1", PYTHONUTF8="1")
    if weights:
        env["SUPER3DX_PROGRESS"] = "1"
    bar = Bar(title) if weights else None
    total = float(sum(weights.values())) if weights else 1.0
    done, running, t0 = set(), {}, time.time()

    def redraw():
        if not bar:
            return
        part = sum(weights.get(n, 0) for n in done)
        now = time.time()
        # (a part under way counts for the time it has run, up to 90 % of its weight)
        part += sum(min(weights.get(n, 0) * 0.9, (now - s) * rate[0]) for n, s in running.items())
        frac = part / total
        el = now - t0
        left = ""
        if frac > 0.03 and el > 20:
            left = "about %s left" % _fmt_time(el / frac * (1 - frac))
        bar.update(frac, extra="%s elapsed%s" % (_fmt_time(el), (", " + left) if left else ""))

    rate = [1.0]  # (weights are seconds on a typical PC; this PC's speed is learned from the parts done)
    with open(logpath, "w", encoding="utf-8", errors="replace") as lf:
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, cwd=ROOT,
                             text=True, encoding="utf-8", errors="replace", bufsize=1)
        try:
            import threading
            stop = threading.Event()

            def tick():  # (the clock moves even while a long part prints nothing)
                while not stop.wait(1.0):
                    redraw()
            if bar and bar.tty:
                threading.Thread(target=tick, daemon=True).start()
            for line in p.stdout:
                lf.write(line)
                lf.flush()
                if line.startswith(PROGRESS):
                    if bar:
                        w = line.split()
                        if len(w) >= 3 and w[2] == "start":
                            running[w[1]] = time.time()
                        elif len(w) >= 3:
                            running.pop(w[1], None)
                            done.add(w[1])
                            spent = sum(weights.get(n, 0) for n in done)
                            if spent > 0:
                                rate[0] = max(0.2, min(5.0, spent / max(1.0, time.time() - t0)))
                        redraw()
                    continue
                if bar:
                    if SHOWN.search(line):  # (with a progress bar: the steps and anything that went wrong; the rest only in the log)
                        bar.line(line.rstrip("\r\n"))
                else:
                    say(line.rstrip("\r\n"))
            rc = p.wait()
            stop.set()
            if bar:
                if rc == 0:
                    bar.done()
                else:
                    bar.clear()
            return rc
        except BaseException:
            p.terminate()
            if bar:
                bar.clear()
            raise


# what a failure's log says, and what to do about it (first match wins; the plain advice comes before the technical lines)
DIAGNOSES = [
    (r"no ffmpeg", "ffmpeg is not installed (it converts the game's sound and movies).\n"
                   "  Windows: open a terminal and run   winget install Gyan.FFmpeg   (or get the 'full' build from https://www.gyan.dev/ffmpeg/builds/)\n"
                   "  Linux: sudo apt install ffmpeg\n  Then run setup again."),
    (r"no compiler for Windows|no SDL2 development files|no C compiler", "A build tool is missing or was not downloaded properly.\n"
                   "  Run   python build.py doctor   to see what is missing, then run setup again."),
    (r"WinError 206|filename or extension is too long|File name too long|Filename too long|WinError 3\]|No such file or directory: '[A-Za-z]:\\\\.{200,}",
     "A file path got too long for Windows. Move the whole project folder somewhere short, such as C:\\Super3DXPlus, and run setup again."),
    (r"No space left|WinError 112|Errno 28|not enough space|disk is full",
     "The drive ran out of space. The build needs about 15 GB free. Free some space (or move the project folder to a bigger drive) and run setup again."),
    (r"MemoryError|Cannot allocate memory|out of memory",
     "The computer ran out of memory. Close other programs (browsers especially) and run setup again."),
    (r"PermissionError|Access is denied|WinError 5\]|WinError 32|being used by another process|Permission denied",
     "Windows (or an antivirus program) would not let the build write or delete a file.\n"
     "  Close anything that may be using this folder (File Explorer windows inside it, a running copy of the game), pause your antivirus for the\n"
     "  build or add this folder to its exclusions, make sure the folder is somewhere you can write to (not Program Files), and run setup again."),
    (r"URLError|getaddrinfo|Temporary failure in name resolution|timed out|could not download",
     "A download failed. Check your internet connection (a firewall, VPN or proxy can block it) and run setup again."),
    (r"UnicodeEncodeError|UnicodeDecodeError",
     "A text-encoding problem. This is a bug in the setup, not something you did wrong: please report it (details below)."),
    (r"has no main and data|has no main|has no data",
     "The game folder you chose is not what the setup expects: it must contain a file called `main` and a folder called `data`."),
    (r"phys_rc\.c",
     "The physics source was not generated. Run setup again from the start (it makes it in the first minutes)."),
    (r"Failed to load the Unicorn dynamic library|No module named '(unicorn|capstone)",
     "Unicorn or capstone (the tools that read your game's `main`) did not load. This is the setup's tools, not your game.\n"
     "  On a phone, run the setup command again: it repairs them. On a PC, run   python -m pip install --force-reinstall unicorn capstone   then setup again."),
    (r"GENERATION STOPPED",
     "The tools could not read your game's `main` file. The usual causes are a version of the game this project does not support\n"
     "  (docs/BUILDS.md lists the ones that work) or an incomplete or damaged copy of the game. Check that you copied all of it, and that `main` is the\n"
     "  game's real executable (tens of MB), not a shortcut or an empty file."),
    (r"CONVERSION STOPPED",
     "One of the data conversion steps failed. The line above this one says which; the lines before it show the converter's own message.\n"
     "  Run   python tools/pipeline.py convert <your game folder> --only <that step>   after fixing the cause to retry just that step."),
    (r"No module named",
     "A Python package is missing. Run   python -m pip install -r tools/requirements.txt   and then setup again."),
]


def explain_failure(log, rc):
    """print what went wrong in plain words, from the log of a failed build"""
    text = open(log, encoding="utf-8", errors="replace").read()
    lines = [l for l in text.splitlines() if l.strip()]
    hint = next((h for pat, h in DIAGNOSES if re.search(pat, text)), None)
    step = None
    for l in reversed(lines):
        m = re.match(r"^(\S+)\s+FAILED", l) or re.search(r"CONVERSION STOPPED at step '([^']+)'", l)
        if m:
            step = m.group(1)
            break
    say("\n" + "!" * 78)
    say("The build stopped before it finished.%s" % ((" It failed at: " + step) if step else ""))
    say("")
    if hint:
        say("What probably happened, and what to do:\n  " + hint)
    else:
        say("I do not recognise this error. The last lines of the log were:\n")
        for l in lines[-12:]:
            say("    " + l[:160])
    say("")
    say("Nothing was damaged. Once the cause is fixed, run setup again (it redoes the data step from the beginning).")
    say("The full log is in:  " + log)
    say("If you are still stuck, open an issue at %s and attach that log file (or paste its last 50 lines)." % ISSUES)
    say("!" * 78)


def is_view(path):
    """one of the setup's own views of a dump (tools/pipeline.py arcade_view: build/arcade-view, build/arcade-view-gen, or the same names in
    the temporary folder), which holds a `main` and links into the real dump's `data/` but is torn down and remade by every run: never the game
    folder (a build made from one breaks its own source, issue 177)"""
    n = os.path.basename(os.path.normpath(path)).lower()
    return n.endswith("arcade-view") or n.endswith("arcade-view-gen")


def find_game(path):
    """the folder holding `main` and `data/`: the path itself, or one level inside it (never one of the setup's own views)"""
    path = os.path.abspath(os.path.expanduser(path))
    if not os.path.isdir(path):
        return None
    try:
        inside = sorted(os.path.join(path, d) for d in os.listdir(path))
    except OSError:  # (a folder Windows keeps closed, C:\Config.Msi say: not the game)
        inside = []
    for cand in [path] + inside:
        if not is_view(cand) and os.path.isfile(os.path.join(cand, "main")) and os.path.isdir(os.path.join(cand, "data")):
            return cand
    return None


ARCHIVES = (".zip", ".7z", ".rar", ".tar", ".gz", ".tgz", ".xz")


def _archive_in(path):
    """the archive file the path is, or is inside of (Windows' File Explorer opens a ZIP like a folder: C:\\Downloads\\game.zip\\game), or None"""
    p = os.path.abspath(os.path.expanduser(path))
    while True:
        if os.path.isfile(p) and p.lower().endswith(ARCHIVES):
            return p
        up = os.path.dirname(p)
        if up == p:
            return None
        p = up


def unzip_game(archive):
    """a ZIP of the game extracted beside itself (its folder named after it), after asking; the folder, or None. Other archives: what to do."""
    import shutil
    import zipfile
    say("\nThat is a compressed archive (%s), not a folder:\n    %s" % (os.path.splitext(archive)[1], archive))
    if not archive.lower().endswith(".zip"):
        say("The setup cannot open this kind of archive itself. Extract it first (7-Zip, WinRAR, or your system's own tool),")
        say("then choose the extracted folder, the one with `main` and `data` inside.")
        return None
    try:
        z = zipfile.ZipFile(archive)
        members = z.infolist()
        size = sum(m.file_size for m in members)
    except (zipfile.BadZipFile, OSError) as e:
        say("It could not be read as a ZIP (%s). Extract it with another tool, then choose the extracted folder." % e)
        return None
    dest = os.path.splitext(archive)[0]
    if os.path.isdir(dest) and find_game(dest):
        say("It is already extracted here, so I will use that:\n    " + dest)
        return find_game(dest)
    free = shutil.disk_usage(os.path.dirname(archive)).free
    say("The setup needs it extracted. Extracting it takes %.1f GB next to the ZIP, in:\n    %s" % (size / 1e9, dest))
    if free < size + 2e9:
        say("There is not enough free space there (%.1f GB free). Free some space, or extract it somewhere else yourself." % (free / 1e9))
        return None
    if not yes("Extract it now?"):
        say("Then extract it yourself (right-click it, Extract All...), and choose the extracted folder.")
        return None
    root = os.path.realpath(dest)
    done = 0
    for m in members:  # (each name kept inside the folder: a ZIP's ../ or absolute names are refused)
        target = os.path.realpath(os.path.join(dest, m.filename))
        if os.path.commonpath([root, target]) != root:
            say("The ZIP holds a file outside its own folder (%s): it was not extracted. Extract it with another tool." % m.filename)
            return None
    for i, m in enumerate(members):
        z.extract(m, dest)
        done += m.file_size
        if i % 200 == 0 or i == len(members) - 1:
            print("\r  extracting... %3d%%" % (100 * done // max(size, 1)), end="", flush=True)
    say("")
    game = find_game(dest)
    if not game:
        say("Extracted, but there is no `main` file and `data` folder in it. Is it the right ZIP?")
    return game


def game_from(path):
    """find_game for what the player gave: a folder, or a ZIP of the game (extracted after asking, issue 62)"""
    game = find_game(path) if path else None
    if game:
        return game
    if path and is_view(path):
        say("\nThat is the setup's own working folder (it links to the game, and every run remakes it), not the game itself. Choose the folder "
            "you copied the game into: the one with `main` and `data` that is not inside this Super3DX+ folder's `build`.")
        return None
    arc = _archive_in(path) if path else None
    if arc:
        return unzip_game(arc)
    if path and os.path.isdir(path):  # (a folder holding the ZIP)
        try:
            zips = [f for f in os.listdir(path) if f.lower().endswith(ARCHIVES)]
        except OSError:
            zips = []
        if len(zips) == 1:
            return unzip_game(os.path.join(path, zips[0]))
        if zips:
            say("\nThat folder holds compressed archives (%s). Extract the game's, then choose the extracted folder." % ", ".join(zips[:4]))
    return None


KNOWN = {"22b9bbcc5a0cefd42a4e83b2dd892c98": "Japan", "aac96862372ee774a14096792fc40c13": "Export"}  # (the `main` of each version: docs/BUILDS.md)


def _md5(path):
    import hashlib
    h = hashlib.md5()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def _has_file(path):
    try:
        for e in os.scandir(path):
            if e.is_file() or (e.is_dir() and _has_file(e.path)):
                return True
    except OSError:
        pass
    return False


def data_region(game):
    """which version the game's `data` folder is: "Japan" (its pictures in sprite/), "Export" (in sprite-us/, sprite/ empty), or None"""
    d = os.path.join(game, "data")
    if _has_file(os.path.join(d, "sprite")):
        return "Japan"
    if _has_file(os.path.join(d, "sprite-us")):
        return "Export"
    return None


def identify(game):
    """(md5 of main, the version main is or None, the version data is or None, a problem in plain words or None)"""
    md5 = _md5(os.path.join(game, "main"))
    main_v, data_v = KNOWN.get(md5), data_region(game)
    problem = None
    if main_v and data_v and main_v != data_v:
        problem = ("its `main` is the %s version but its `data` folder is the %s version. They must come from the same copy of the game:\n"
                   "  put back the `main` that came with this `data` folder, or choose a complete copy of one version." % (main_v, data_v))
    elif not data_v:
        problem = "its `data` folder has no pictures in it (data/sprite or data/sprite-us): it looks incomplete. Copy the whole game again."
    return md5, main_v, data_v, problem


def find_other(game, want, also=()):
    """a folder near this game (beside it, or beside its parent) or among `also` holding the `want` version ("Japan"/"Export"), or None"""
    seen = set()
    cands = [a for a in also if a]
    game = os.path.abspath(game)
    for up in (os.path.dirname(game), os.path.dirname(os.path.dirname(game))):
        if os.path.dirname(up) == up:  # (a drive's root, C:\ say: not every folder on the drive)
            continue
        try:
            cands += [os.path.join(up, d) for d in sorted(os.listdir(up))]
        except OSError:
            pass
    for c in cands:
        g = find_game(c) if os.path.isdir(c) else None
        if not g or os.path.normcase(os.path.abspath(g)) in seen or os.path.normcase(os.path.abspath(g)) == os.path.normcase(game):
            continue
        seen.add(os.path.normcase(os.path.abspath(g)))
        try:
            if os.path.getsize(os.path.join(g, "main")) > 200 << 20:
                continue
            if KNOWN.get(_md5(os.path.join(g, "main"))) == want and data_region(g) == want:
                return g
        except OSError:
            continue
    return None


# the conversion's parts and their seconds on a typical PC (build.py all / data: pipeline.py's steps, its "gen", build.py's "compile"), for the
# overall progress bar: only their sizes against each other matter, the bar learns the machine's own speed as parts finish
# (each part's own time in a full build on a 16-thread PC, with the parts side by side)
DATA_WEIGHTS = {"gen": 25, "tokyo-day": 54, "tokyo-night": 44, "cars": 34, "cars-aero-a": 38, "cars-aero-b": 36, "cars-aero-c": 36, "wheels": 37,
                "characters": 18, "vinyl": 132, "hud": 2, "menu": 36, "extras": 29, "bgm": 76, "movies": 42, "compile": 40, "sound": 1,
                "menu-music": 2, "ghosts": 39, "coin": 11, "traffic": 41, "starter-car": 8, "neon": 13, "minimap": 13}
for _c in ("oosaka", "hakone", "nagoya", "fukuoka"):
    DATA_WEIGHTS.update({_c + "-daytime": 38, _c + "-night": 38, "minimap-" + _c: 10, "lights-" + _c: 8})

TERMUX = os.environ.get("PREFIX", "").startswith("/data/data/com.termux")  # (the phone itself: tools/setup_termux.py)


def scan_games(roots, depth=4):
    """the game folders (a `main` and a `data` folder) under roots, a few folders deep: [(folder, version or None)], Japan and Export first"""
    found, seen = [], set()

    def walk(d, left):
        try:
            names = sorted(os.listdir(d))
        except OSError:
            return
        if "main" in names and "data" in names and os.path.isfile(os.path.join(d, "main")):
            real = os.path.realpath(d)
            if real not in seen:
                seen.add(real)
                try:
                    v = KNOWN.get(_md5(os.path.join(d, "main"))) if os.path.getsize(os.path.join(d, "main")) < 200 << 20 else None
                except OSError:
                    v = None
                found.append((d, v))
            return
        if left:
            for n in names:
                if not n.startswith(".") and n not in ("Android", "DCIM", "Pictures", "Music", "Movies", "Alarms", "Notifications", "Ringtones"):
                    p = os.path.join(d, n)
                    if os.path.isdir(p):
                        walk(p, left - 1)
    for r in roots:
        walk(r, depth)
    return sorted(found, key=lambda t: (t[1] is None, t[1] or "", t[0]))


def browse_folder():
    if TERMUX:  # (no windows on the phone: the path is typed or pasted)
        return ""
    try:
        import tkinter
        from tkinter import filedialog
        root = tkinter.Tk()
        root.withdraw()
        root.attributes("-topmost", True)
        p = filedialog.askdirectory(title="Choose the folder with your copy of the game (it has main and data inside)")
        root.destroy()
        return p
    except Exception:
        return ""


def choose_build(what):
    """the finished build (a Super3DXPlus-<version> folder made by the main setup) that `what` should use, and the game folder it came from;
    returns (folder, info, game) or None after saying what to do"""
    import json
    builds = []
    for name in sorted(os.listdir(ROOT)):
        d = os.path.join(ROOT, name)
        if name.startswith("Super3DXPlus-") and os.path.isfile(os.path.join(d, "build-info.json")) and os.path.isdir(os.path.join(d, "data")):
            try:
                builds.append((d, json.load(open(os.path.join(d, "build-info.json"), encoding="utf-8"))))
            except ValueError:
                pass
    if not builds:
        say("\nI cannot find a finished build. Run the main setup first (setup.bat / ./setup.sh), then run this again.")
        return None
    if len(builds) == 1:
        folder, info = builds[0]
    else:
        say("\nMore than one build was found:")
        for i, (d, inf) in enumerate(builds, 1):
            say("  %d) %s  (%s version, built %s)" % (i, os.path.basename(d), inf.get("region", "?"), inf.get("built", "?")))
        pick = ask("Which one goes on the %s? [1] " % what, "1")
        folder, info = builds[int(pick) - 1] if pick.isdigit() and 1 <= int(pick) <= len(builds) else builds[0]
    say("Using: %s (%s version)" % (folder, info.get("region", "?")))
    game = info.get("game_dir")
    if not game or is_view(game) or not os.path.isfile(os.path.join(game, "main")):
        say("\nI need your game folder again (to regenerate the sources for this version).")
        game = None
        while not game:
            a = ask("Paste the game folder here, or press Enter to browse (q to quit): ")
            if a.lower() == "q":
                return None
            game = game_from(a or browse_folder() or "")
    # an Export build with the Gemballa cars (tools/gemballa.py): its sources are generated with them too, from the same Japan dump
    import gemballa
    os.environ.pop("SUPER3DX_GEMBALLA", None)
    g = info.get("gemballa")
    jp = g.get("dir") if isinstance(g, dict) else None
    if jp:
        while gemballa.problem(jp):
            say("\nThis build has the Gemballa cars, from the Japan version in %s, which is not there any more. I need that folder again." % jp)
            a = ask("Paste the Japan version's folder here, or press Enter to browse (q to quit): ")
            if a.lower() == "q":
                return None
            jp = game_from(a or browse_folder() or "") or a
        jp = gemballa.find_dump(jp)
        os.environ["SUPER3DX_GEMBALLA"] = jp
        say("With the Gemballa cars, from: " + jp)
    return folder, info, game
