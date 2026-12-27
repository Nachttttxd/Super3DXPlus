#!/usr/bin/env python3
"""Builds the player. One script for Windows, Linux (also the Raspberry Pi) and macOS: Python 3.9+ and a C compiler, no WSL.

    python build.py                              the guided setup: installs what it can, asks where your game is, builds, says where it is
    python build.py update                       check GitHub for a newer version and install it (the guided setup does this first, too)
    python build.py doctor                       what is installed, what is missing and how to get it
    python build.py data <arcade root>           gen + convert: the tables, the recompiled physics and the game's data (data/)
    python build.py exe [--target T] [--cc CC]   the player: build/<target>/super3dx[.exe]
    python build.py package [--target T]         build/<target>/ with the player, its libraries, data/ and play.bat/play.sh, to zip up
    python build.py all <arcade root>            data, exe and package in one go

Targets: `windows` (default on Windows), `linux` (default on Linux; the Raspberry Pi 5 is the same build, made on the Pi or
with --target pi from another machine with a sysroot, see docs/PI.md), `macos` (default on macOS: the same GLES2 sources over
a desktop OpenGL 2.1 context, platform/macos/gl_mac.c).

Compilers, in the order tried unless you pass --cc: for windows `zig cc` (one download from ziglang.org, no installer; `python
build.py setup-zig` fetches it into .super3dx/), then mingw-w64's x86_64-w64-mingw32-gcc (MSYS2, or Linux); for linux and macos
gcc or clang (macOS: the Xcode command line tools' clang).
The Windows build also needs the SDL2 development files for mingw (`python build.py setup-sdl2`, or SDL2_DIR=<...>/x86_64-w64-mingw32).
zlib and the OpenGL ES headers are in third_party/ and need nothing installed.
"""
import argparse
import concurrent.futures
import glob
import hashlib
import os
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(ROOT, ".super3dx")  # downloaded toolchain pieces (git-ignored)
sys.path.insert(0, os.path.join(ROOT, "tools"))
from setupkit import ask, yes, step, run_logged, explain_failure, find_game, game_from, browse_folder, ISSUES  # noqa: E402  (the guided setups' shared helpers)
import gemballa  # noqa: E402  (the Export version's Gemballa cars from a Japan dump, issue 79)
SDL_VER = "2.30.9"
ZIG_VER = "0.17.1"
ZIG = {  # (url, sha256) from ziglang.org/download/index.json
    "x86_64-windows": ("https://ziglang.org/download/%s/zig-x86_64-windows-%s.zip" % (ZIG_VER, ZIG_VER), "b03f477a1943673e02aca0f570e8030dffd536ce1f45cbc4d3326ec31159562e"),
    "x86_64-linux": ("https://ziglang.org/download/%s/zig-x86_64-linux-%s.tar.xz" % (ZIG_VER, ZIG_VER), "3581863e3cbcfd0fce0efc682ce7e9e93da96668a977791d356a26d2a7e9b17a"),
    "aarch64-linux": ("https://ziglang.org/download/%s/zig-aarch64-linux-%s.tar.xz" % (ZIG_VER, ZIG_VER), "a1546d5646eb184437918d6635ca6b762a0e889eac09cef720ee7a1ed3fe7795"),
    "x86_64-macos": ("https://ziglang.org/download/%s/zig-x86_64-macos-%s.tar.xz" % (ZIG_VER, ZIG_VER), "9af07b20319fbd0c92ee46ad23e81d6a782b1aaea2cfb8dcbff35f1d2c7ddbb7"),
    "aarch64-macos": ("https://ziglang.org/download/%s/zig-aarch64-macos-%s.tar.xz" % (ZIG_VER, ZIG_VER), "75f1bc7a1e9852f17ec9a0c1895f767c4ec56d46bc8a834920eece1d0359dd8d"),
}
SRCS = ("platform/sdl2/main_sdl.c platform/sdl2/wheel.c platform/sdl2/bgm.c platform/sdl2/movie.c src/app.c src/render.c src/hud.c src/car.c src/collide.c src/sound.c "
        "src/anm.c src/menu.c src/bind.c src/lights.c src/spark.c src/stagefx.c src/trail.c src/haptic.c src/ffb.c src/net.c src/vs_host.c src/nat.c src/http.c src/cardkey.c src/tarank.c src/lobby.c src/stun.c src/punch.c src/savedata.c src/title.c src/ghost.c src/phys/rc_runtime.c").split()
GENERATED = ["src/phys/phys_rc.c", "src/phys/rc_addr.h", "src/cardb.h"]


def say(*a):
    print(*a, flush=True)


def die(msg):
    sys.exit("build.py: " + msg)


def which(*names):
    for n in names:
        p = shutil.which(n)
        if p:
            return p
    return None


# --------------------------------------------------------------------------------------------- downloads (setup-*)
def _sha_ok(path, sha256):
    if not sha256:
        return True
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest() == sha256


def _fetch_with_system_tool(url, part):
    """Python's own HTTPS can fail on a PC whose certificates it cannot see (an antivirus that inspects HTTPS, a company proxy, a missing root
    certificate: "CERTIFICATE_VERIFY_FAILED", issue 10). Windows' own downloaders use the system's certificates: try them. True when it worked."""
    cmds = []
    if shutil.which("curl"):  # (curl.exe ships with Windows 10 and later, and is on most Linux and Mac systems; its own progress bar shows)
        cmds.append(["curl", "-L", "--fail", "--progress-bar", "--connect-timeout", "30", "--speed-limit", "1000", "--speed-time", "60", "-o", part, url])
    if os.name == "nt":
        ps = shutil.which("powershell")
        if ps:
            cmds.append([ps, "-NoProfile", "-Command",
                         "[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; "
                         "$ProgressPreference = 'SilentlyContinue'; Invoke-WebRequest -UseBasicParsing -Uri '%s' -OutFile '%s'" % (url, part)])
    for c in cmds:
        say("  trying %s..." % ("curl" if c[0] == "curl" else "PowerShell (no progress shown; it can take a few minutes)"))
        try:
            if subprocess.run(c, stdout=subprocess.DEVNULL, stderr=None if c[0] == "curl" else subprocess.DEVNULL, timeout=1800).returncode == 0 and os.path.getsize(part) > 0:
                return True
        except (OSError, subprocess.SubprocessError):
            pass
        try:
            os.remove(part)
        except OSError:
            pass
    return False


def copy_with_bar(r, f, name):
    """a download's bytes from the response r into f, with a progress bar: done and total size, speed, time left"""
    import time
    from setupkit import _fmt_size, _fmt_time
    try:
        size = int(r.headers.get("Content-Length") or 0)
    except (ValueError, AttributeError):
        size = 0
    bar = Bar(name)
    t0, got, shown = time.time(), 0, 0.0
    while True:
        b = r.read(1 << 16)
        if not b:
            break
        f.write(b)
        got += len(b)
        now = time.time()
        if now - shown >= 0.25:
            shown = now
            speed = got / max(0.001, now - t0)
            extra = "%s%s, %s/s" % (_fmt_size(got), (" of " + _fmt_size(size)) if size else "", _fmt_size(speed))
            if size and speed > 0:
                extra += ", %s left" % _fmt_time((size - got) / speed)
            bar.update(got / size if size else 0.0, extra=extra)
    if size and got < size:
        bar.clear()
        raise OSError("the download stopped at %s of %s" % (_fmt_size(got), _fmt_size(size)))
    bar.update(1.0, extra="%s in %s" % (_fmt_size(got), _fmt_time(time.time() - t0)))
    bar.done()


def download(url, dest, sha256=None):
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    if os.path.isfile(dest) and _sha_ok(dest, sha256):  # (saved there by hand, from a browser)
        say("using the file already there:", dest)
        return
    say("downloading", url)
    part = dest + ".part"
    try:
        with urllib.request.urlopen(url, timeout=60) as r, open(part, "wb") as f:
            copy_with_bar(r, f, os.path.basename(dest))
    except OSError as e:  # (URLError, timeouts, a full disk, a refused write are all OSErrors)
        say("Python could not download it (%s); trying the system's downloader" % e)
        if not _fetch_with_system_tool(url, part):
            die("could not download %s\n  (%s)\n  Check your internet connection (a firewall, VPN or proxy can block it) and run this again.\n"
                "  If it says CERTIFICATE_VERIFY_FAILED, an antivirus or proxy is intercepting HTTPS: switch it off for a moment, or use another network.\n"
                "  Or download that file yourself, in a browser, and save it as exactly this name:\n    %s" % (url, e, dest))
    if not _sha_ok(part, sha256):
        os.remove(part)
        die("the download's SHA-256 is not the expected one (%s): try again" % os.path.basename(dest))
    os.replace(part, dest)


def setup_zig():
    arch = {"amd64": "x86_64", "x86_64": "x86_64", "arm64": "aarch64", "aarch64": "aarch64"}.get(platform.machine().lower())
    os_ = {"Windows": "windows", "Linux": "linux", "Darwin": "macos"}.get(platform.system())
    if not arch or not os_ or "%s-%s" % (arch, os_) not in ZIG:
        die("no Zig download for this machine: install a C compiler instead (see docs/BUILDING.md)")
    url, sha = ZIG["%s-%s" % (arch, os_)]
    dest = os.path.join(TOOLS, os.path.basename(url))
    out = os.path.join(TOOLS, "zig")
    if not glob.glob(os.path.join(out, "zig*")):
        download(url, dest, sha)
        tmp = os.path.join(TOOLS, "zig.tmp")
        shutil.rmtree(tmp, ignore_errors=True)
        (zipfile.ZipFile(dest) if dest.endswith(".zip") else tarfile.open(dest)).extractall(tmp)
        inner = os.path.join(tmp, os.listdir(tmp)[0])
        shutil.rmtree(out, ignore_errors=True)
        shutil.move(inner, out)
        shutil.rmtree(tmp, ignore_errors=True)
        os.remove(dest)
    say("zig:", find_zig())


def find_zig():
    exe = "zig.exe" if os.name == "nt" else "zig"
    p = os.path.join(TOOLS, "zig", exe)
    return p if os.path.isfile(p) else which("zig")


def setup_sdl2():
    out = os.path.join(TOOLS, "SDL2-%s" % SDL_VER)
    if not os.path.isdir(out):
        url = "https://github.com/libsdl-org/SDL/releases/download/release-%s/SDL2-devel-%s-mingw.zip" % (SDL_VER, SDL_VER)
        dest = os.path.join(TOOLS, "sdl2-mingw.zip")
        # (a zip saved by hand under the name it has on the download page counts too)
        by_hand = sorted(glob.glob(os.path.join(TOOLS, "SDL2-devel-*mingw*.zip")))
        if by_hand and not os.path.isfile(dest):
            dest = by_hand[-1]
        download(url, dest)
        try:
            zipfile.ZipFile(dest).extractall(TOOLS)
        except zipfile.BadZipFile:
            os.remove(dest)
            die("%s is not a complete zip (the download was cut off): it was removed, run this again" % dest)
        os.remove(dest)
    say("SDL2 (mingw):", sdl2_mingw())


ANGLE_DLLS = ["libEGL.dll", "libGLESv2.dll", "vulkan-1.dll"]  # (vulkan-1.dll: ANGLE over Vulkan loads it only from the program's folder)


def sdl2_mingw():
    if os.environ.get("SDL2_DIR"):
        return os.environ["SDL2_DIR"]
    for pat in (os.path.join(TOOLS, "SDL2-*", "x86_64-w64-mingw32"), "/opt/mt3dx/win/SDL2-*/x86_64-w64-mingw32", "/usr/x86_64-w64-mingw32"):
        m = sorted(glob.glob(pat))
        if m and os.path.isdir(os.path.join(m[-1], "include")):
            return m[-1]
    return None


# ------------------------------------------------------------------------------------------------------- compile
class Toolchain:
    """a compiler command (a list), what it makes for, and the flags that depend on it"""

    def __init__(self, target, cc=None):
        self.target = target
        self.kind = None
        if target == "windows":
            if cc:
                self.cc = cc.split()
            elif find_zig():
                self.cc = [find_zig(), "cc", "-target", "x86_64-windows-gnu"]
            elif which("x86_64-w64-mingw32-gcc-posix", "x86_64-w64-mingw32-gcc"):
                self.cc = [which("x86_64-w64-mingw32-gcc-posix", "x86_64-w64-mingw32-gcc")]
            else:
                die("no compiler for Windows: `python build.py setup-zig` (or install mingw-w64, see docs/BUILDING.md)")
            self.kind = "zig" if "zig" in os.path.basename(self.cc[0]).lower() else "gcc"
        else:
            if cc:
                self.cc = cc.split()
            elif target == "macos":
                found = which("clang", "cc")
                if not found:
                    die("no C compiler: install the Xcode command line tools (xcode-select --install)")
                self.cc = [found]
            elif target == "pi" and os.environ.get("SYSROOT"):
                self.cc = [(os.environ.get("CROSS", "aarch64-linux-gnu") + "-gcc")]
            else:
                found = which("gcc", "cc", "clang")
                if not found:
                    die("no C compiler: install gcc or clang (see docs/BUILDING.md)")
                self.cc = [found]
            self.kind = "gcc"


def newer(src, dst):
    return not os.path.exists(dst) or os.path.getmtime(src) > os.path.getmtime(dst)


def run(cmd, **kw):
    try:
        r = subprocess.run(cmd, **kw)
    except OSError as e:
        die("could not start %s: %s" % (cmd[0], e))
    if r.returncode:
        die("a build command failed (exit code %d): %s ...\n  The compiler's or tool's own message is just above this line." % (r.returncode, " ".join(str(c) for c in cmd[:4])))


def gl_names():
    """the OpenGL ES functions the game calls: its sources' gl* words that the GLES2 headers declare"""
    declared = set()
    for h in glob.glob(os.path.join(ROOT, "third_party", "khronos", "GLES2", "*.h")):
        declared |= set(re.findall(r"\b(gl[A-Z]\w*)\s*\(", open(h, encoding="utf-8", errors="replace").read()))
    used = set()
    for s in SRCS:
        used |= set(re.findall(r"\b(gl[A-Z]\w*)\b", open(os.path.join(ROOT, s), encoding="utf-8", errors="replace").read()))
    return sorted(used & declared)


def build_exe(target, cc, opt, jobs):
    for f in GENERATED:
        if not os.path.isfile(os.path.join(ROOT, f)):
            die("missing %s: run `python build.py data <arcade root>` first (the tables and the recompiled physics are made from your copy of the game)" % f)
    tc = Toolchain(target, cc)
    win = target == "windows"
    mac = target == "macos"
    out = os.path.join(ROOT, "build", target)
    obj = os.path.join(out, "obj")
    os.makedirs(obj, exist_ok=True)
    inc = ["-Isrc", "-Isrc/phys", "-Iplatform/sdl2", "-Ithird_party/stb", "-Ithird_party/zlib", "-Ithird_party/khronos"]
    flags = [opt, "-std=gnu99", "-Wall", "-Wno-unused-function", "-ffp-contract=off", "-DRC_FPT=double", "-DWMMT_EGL"]
    if mac:
        flags += ["-DWMMT_MACOS"]
    link = []
    if win:
        sdl = sdl2_mingw()
        if not sdl:
            die("no SDL2 development files for mingw: `python build.py setup-sdl2` (or set SDL2_DIR)")
        flags += ["-D__USE_MINGW_ANSI_STDIO=1", "-DWMMT_WIN", "-DGL_APICALL=", "-D_POSIX_THREAD_SAFE_FUNCTIONS", "-D_FILE_OFFSET_BITS=64",
                  "-include", "platform/sdl2/winport.h", "-Iplatform/sdl2/winshim", "-I" + os.path.join(sdl, "include", "SDL2")]
        if os.environ.get("WMMT_NO_AUTO_ANGLE"):  # a build that keeps the driver's own OpenGL ES on AMD graphics (they start on ANGLE otherwise)
            flags.append("-DWMMT_NO_AUTO_ANGLE")
        link = ["-L" + os.path.join(sdl, "lib"), "-lmingw32", "-lSDL2main", "-lSDL2", "-lm", "-lws2_32", "-ladvapi32"]
        # what the static SDL2 itself needs from Windows (MinGW links most of these by default, Zig does not)
        link += ["-luser32", "-lgdi32", "-lwinmm", "-limm32", "-lversion", "-lsetupapi", "-lole32", "-loleaut32", "-lcfgmgr32", "-lshell32", "-luuid"]
        if tc.kind == "gcc":
            link += ["-static-libgcc", "-Wl,-Bstatic,--whole-archive", "-lwinpthread", "-Wl,--no-whole-archive,-Bdynamic"]
        exe = os.path.join(out, "super3dx.exe")
    else:
        flags += ["-fPIC"]
        if target == "pi":
            flags += ["-mcpu=cortex-a76"] if platform.machine().lower() not in ("aarch64", "arm64") or os.environ.get("SYSROOT") else []
        env = dict(os.environ)
        sysroot = os.environ.get("SYSROOT")
        if sysroot:
            flags += ["--sysroot=" + sysroot]
            env["PKG_CONFIG_SYSROOT_DIR"] = sysroot
            env["PKG_CONFIG_LIBDIR"] = "%s/usr/lib/aarch64-linux-gnu/pkgconfig:%s/usr/share/pkgconfig" % (sysroot, sysroot)
        pkg = which("pkg-config")
        sdlc = sdll = None
        if pkg:
            r = subprocess.run([pkg, "--cflags", "--libs", "sdl2"], capture_output=True, text=True, env=env)
            if r.returncode == 0:
                parts = r.stdout.split()
                sdlc = [p for p in parts if p.startswith(("-I", "-D"))]
                sdll = [p for p in parts if not p.startswith(("-I", "-D"))]
        if sdlc is None and which("sdl2-config"):
            sdlc = subprocess.run(["sdl2-config", "--cflags"], capture_output=True, text=True).stdout.split()
            sdll = subprocess.run(["sdl2-config", "--libs"], capture_output=True, text=True).stdout.split()
        if sdlc is None:
            die("SDL2 development files not found: install libsdl2-dev (and libegl1-mesa-dev, libgles2-mesa-dev), see docs/BUILDING.md")
        flags += sdlc
        if mac:
            link = sdll + ["-framework", "OpenGL", "-lm"]  # (no EGL/GLESv2: platform/macos/gl_mac.c)
        else:
            link = sdll + ["-lEGL", "-lGLESv2", "-lm", "-lpthread", "-ldl"]
        if sysroot:
            link = ["--sysroot=" + sysroot] + link  # (the link too: libm.so's script names /lib/... inside the sysroot)
        exe = os.path.join(out, "super3dx")
    cflags = flags + inc
    key = " ".join(tc.cc + cflags)
    kf = os.path.join(out, "cflags.txt")
    if not os.path.exists(kf) or open(kf).read() != key:
        for o in glob.glob(os.path.join(obj, "*.o")):
            os.remove(o)
        open(kf, "w").write(key)

    jobs_list = []  # (source, object, extra flags)
    phys = os.path.join(obj, "phys_rc.o")
    if newer(os.path.join(ROOT, "src/phys/phys_rc.c"), phys) or newer(os.path.join(ROOT, "src/phys/rc_runtime.h"), phys):
        say("compiling the arcade physics (a minute or two)...")
        jobs_list.append(("src/phys/phys_rc.c", phys, ["-w"]))
    objs = [phys]
    hdrs = glob.glob(os.path.join(ROOT, "src", "*.h")) + glob.glob(os.path.join(ROOT, "platform", "sdl2", "*.h")) + glob.glob(os.path.join(ROOT, "src", "phys", "*.h"))
    newest_hdr = max(os.path.getmtime(h) for h in hdrs)
    zl = sorted(glob.glob(os.path.join(ROOT, "third_party", "zlib", "*.c")))
    mac_srcs = ["platform/macos/gl_mac.c"] if mac else []  # (the GLES2-over-desktop-GL layer)
    for s in SRCS + mac_srcs + [os.path.relpath(z, ROOT).replace(os.sep, "/") for z in zl]:
        o = os.path.join(obj, s.replace("/", "_") + ".o")
        objs.append(o)
        stale = not os.path.exists(o) or newer(os.path.join(ROOT, s), o) or os.path.getmtime(o) < newest_hdr
        if stale:
            jobs_list.append((s, o, ["-w"] if s.startswith("third_party") else []))

    if win or mac:  # GL: every gl* function the game calls, as a jump through a pointer filled at start (gl_load, after the context)
        names = gl_names()
        tramp, load = os.path.join(out, "gl_tramp" + (".S" if win else ".s")), os.path.join(out, "gl_load.c")
        with open(tramp, "w", newline="\n") as f:
            f.write("/* generated by build.py: GL entry points as trampolines */\n.text\n.p2align 2\n")
            if mac:
                arm = platform.machine().lower() in ("arm64", "aarch64")
                for n in names:
                    f.write(".globl _%s\n_%s:\n" % (n, n))
                    if arm:  # (macOS' assembler wants the C symbol's leading underscore)
                        f.write("\tadrp x16, _p_%s@PAGE\n\tldr x16, [x16, _p_%s@PAGEOFF]\n\tbr x16\n" % (n, n))
                    else:
                        f.write("\tjmp *_p_%s(%%rip)\n" % n)
                f.write(".data\n")
                for n in names:
                    f.write(".globl _p_%s\n.p2align 3\n_p_%s: .quad 0\n" % (n, n))
            else:
                for n in names:
                    f.write(".globl %s\n%s:\n\tjmp *p_%s(%%rip)\n" % (n, n, n))
                f.write(".bss\n")
                for n in names:
                    f.write(".globl p_%s\np_%s: .quad 0\n" % (n, n))
        with open(load, "w", newline="\n") as f:
            f.write("/* generated by build.py */\n#include <SDL.h>\n")
            if mac:
                f.write("void *wmmt_mac_gl_lookup(const char *name);\n")
            for n in names:
                f.write("extern void *p_%s;\n" % n)
            f.write("int gl_load(void) {\n  int missing = 0;\n")
            for n in names:
                if mac:
                    f.write('  p_%s = wmmt_mac_gl_lookup("%s");\n' % (n, n))
                else:
                    f.write('  if (!(p_%s = SDL_GL_GetProcAddress("%s"))) { missing++; if (missing < 6) SDL_Log("GL: no %s"); }\n' % (n, n, n))
            f.write("  return missing;\n}\n")
        jobs_list.append((tramp, os.path.join(obj, "gl_tramp.o"), []))
        jobs_list.append((load, os.path.join(obj, "gl_load.o"), []))
        objs += [os.path.join(obj, "gl_tramp.o"), os.path.join(obj, "gl_load.o")]

    def compile_one(job):
        s, o, extra = job
        src = s if os.path.isabs(s) else os.path.join(ROOT, s)
        cmd = tc.cc + ["-c", src, "-o", o] if src.lower().endswith(".s") else tc.cc + cflags + extra + ["-c", src, "-o", o]  # (an assembly file takes none of the C flags)
        r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
        return s, r

    say("%s: %d files to compile with %s" % (target, len(jobs_list), " ".join(tc.cc)))
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
        failed = False
        for s, r in ex.map(compile_one, jobs_list):
            if r.returncode:
                failed = True
                sys.stderr.write("--- %s\n%s%s\n" % (s, r.stdout, r.stderr))
            elif r.stderr.strip() and "-Wall" in " ".join(cflags):
                pass
        if failed:
            die("compile errors above")
    cmd = tc.cc + [o for o in objs] + ["-o", exe] + link
    run(cmd, cwd=ROOT)
    if win:
        shutil.copyfile(os.path.join(sdl2_mingw(), "bin", "SDL2.dll"), os.path.join(out, "SDL2.dll"))
        for f in ANGLE_DLLS:  # the OpenGL ES fallback for PCs whose driver has none (third_party/angle)
            shutil.copyfile(os.path.join(ROOT, "third_party", "angle", f), os.path.join(out, f))
    say("built", exe)
    return exe


# -------------------------------------------------------------------------------------------------------- package
def make_mods(game_dir):
    """the game folder's mods/ (tools/modkit.py): its folders, READMEs and templates; the player's files in it stay"""
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    try:
        import modkit
        modkit.make_mods(game_dir, os.path.join(game_dir, "data"))
    except Exception as e:  # (no mods folder is no reason to fail a build)
        say("mods folder not made: %s" % e)


def package(target):
    out = os.path.join(ROOT, "build", target)
    exe = os.path.join(out, "super3dx.exe" if target == "windows" else "super3dx")
    if not os.path.isfile(exe):
        die("no player: python build.py exe --target %s" % target)
    data = os.path.join(ROOT, "data")
    if not os.path.isdir(data):
        die("no data/: python build.py data <arcade root>")
    pk = os.path.join(out, "package")
    kept = None  # (the package is made anew each time, but the saves in its save folder and its mods are the player's: set aside, and put back at the end)
    for d in ("save", "mods"):
        if os.path.isdir(os.path.join(pk, d)):
            import tempfile
            kept = kept or tempfile.mkdtemp(prefix="save-kept-", dir=out)
            shutil.move(os.path.join(pk, d), os.path.join(kept, d))
            say("the %s in" % ("saves" if d == "save" else "mods"), os.path.join(pk, d), "are kept")
    shutil.rmtree(pk, ignore_errors=True)
    os.makedirs(pk)
    shutil.copy(exe, pk)
    if target == "windows":
        shutil.copy(os.path.join(out, "SDL2.dll"), pk)
        for f in ANGLE_DLLS:
            shutil.copy(os.path.join(out, f), pk)
        open(os.path.join(pk, "play.bat"), "w", newline="\r\n").write(
            '@echo off\nrem Optional: super3dx.exe can be double-clicked as it is. This one adds options, e.g. play.bat --size 1600x1200 (the layout is 4:3); saves go to the save folder.\n'
            'cd /d "%~dp0"\nif not exist save mkdir save\nsuper3dx.exe "%~dp0data" --save "%~dp0save" %*\n')
    else:
        p = os.path.join(pk, "play.sh")
        open(p, "w", newline="\n").write('#!/bin/sh\ncd "$(dirname "$0")"\nmkdir -p save\nexec ./super3dx data --save save "$@"\n')
        os.chmod(p, 0o755)
        if target == "macos":  # (the .app holds the player and the data, so it can be moved anywhere, into Applications too; its saves are in ~/Library/Application Support/Super3DX+/save)
            os.remove(p)
            os.remove(os.path.join(pk, "super3dx"))
            app = os.path.join(pk, "Super3DX+.app", "Contents")
            os.makedirs(os.path.join(app, "MacOS"))
            os.makedirs(os.path.join(app, "Resources"))
            shutil.copy(exe, os.path.join(app, "MacOS", "super3dx"))
            os.chmod(os.path.join(app, "MacOS", "super3dx"), 0o755)
            open(os.path.join(app, "MacOS", "super3dx-launcher"), "w", newline="\n").write(
                '#!/bin/sh\n'
                '# the player and the data are inside this app: it can be put anywhere. The saves are in ~/Library/Application Support/Super3DX+/save\n'
                'D="$(cd "$(dirname "$0")" && pwd)"\n'
                'S="$HOME/Library/Application Support/Super3DX+/save"\n'
                'mkdir -p "$S"\n'
                'cd "$D/../Resources"\n'
                'exec "$D/super3dx" data --save "$S" "$@"\n')
            os.chmod(os.path.join(app, "MacOS", "super3dx-launcher"), 0o755)
            cmd = os.path.join(pk, "play.command")  # (a .command starts in the terminal, the same game and saves)
            open(cmd, "w", newline="\n").write('#!/bin/sh\nexec "$(dirname "$0")/Super3DX+.app/Contents/MacOS/super3dx-launcher" "$@"\n')
            os.chmod(cmd, 0o755)
            open(os.path.join(app, "Info.plist"), "w", newline="\n").write(
                '<?xml version="1.0" encoding="UTF-8"?>\n'
                '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">\n'
                '<plist version="1.0"><dict>\n'
                '  <key>CFBundleName</key><string>Super3DX+</string>\n'
                '  <key>CFBundleDisplayName</key><string>Super3DX+</string>\n'
                '  <key>CFBundleIdentifier</key><string>net.super3dx.port</string>\n'
                '  <key>CFBundleExecutable</key><string>super3dx-launcher</string>\n'
                '  <key>CFBundlePackageType</key><string>APPL</string>\n'
                '  <key>CFBundleVersion</key><string>1.0</string>\n'
                '  <key>CFBundleShortVersionString</key><string>1.0</string>\n'
                '  <key>NSHighResolutionCapable</key><true/>\n'
                '  <key>LSMinimumSystemVersion</key><string>10.13</string>\n'
                '</dict></plist>\n')
    say("copying data/ (it is large)...")
    shutil.copytree(data, os.path.join(pk, "Super3DX+.app", "Contents", "Resources", "data") if target == "macos" else os.path.join(pk, "data"))
    open(os.path.join(pk, "README.txt"), "w").write(
        "Super3DX+ (see the project's README): the player and the game's data, converted from your own copy of the arcade game.\n"
        "For personal use: the data is the arcade's, do not share it.\n" +
        ("macOS: double-click Super3DX+.app (or run play.command in a terminal). The app holds the player and the data, so it can be moved or put in Applications; "
         "your saves are in ~/Library/Application Support/Super3DX+/save (they stay when the app is replaced). The player links the SDL2 it was built with "
         "(Homebrew's or your own build), which this Mac has: the app is for this Mac.\n" if target == "macos" else ""))
    if kept:
        for d in ("save", "mods"):
            if os.path.isdir(os.path.join(kept, d)):
                shutil.move(os.path.join(kept, d), os.path.join(pk, d))
        os.rmdir(kept)
    make_mods(os.path.join(pk, "Super3DX+.app", "Contents", "Resources") if target == "macos" else pk)
    say("package:", pk, "(zip this folder to move it)")


# --------------------------------------------------------------------------------------------------------- doctor
def doctor():
    ok = True

    def line(name, found, hint):
        nonlocal ok
        say("  %-26s %s" % (name, found if found else "MISSING - " + hint))
        ok &= bool(found)

    say("python:", sys.version.split()[0], sys.executable)
    for m in ("capstone", "unicorn", "PIL", "numpy"):
        try:
            __import__(m)
            line("python module " + m, "ok", "")
        except ImportError:
            line("python module " + m, None, "pip install -r tools/requirements.txt")
    line("C++ demangler", which("c++filt", "llvm-cxxfilt") or ("built with Zig or a C++ compiler" if (find_zig() or which("g++", "clang++")) else None), "python build.py setup-zig (Windows) or apt install binutils")
    line("ffmpeg (for the sound/movies)", os.environ.get("FFMPEG") or which("ffmpeg"), "a full build with the Bink decoder: winget install Gyan.FFmpeg, apt install ffmpeg")
    say("compilers:")
    line("zig", find_zig(), "python build.py setup-zig")
    line("mingw-w64 gcc", which("x86_64-w64-mingw32-gcc-posix", "x86_64-w64-mingw32-gcc"), "MSYS2 (pacman -S mingw-w64-x86_64-gcc) or apt install gcc-mingw-w64-x86-64-posix")
    line("gcc / clang", which("gcc", "clang", "cc"), "apt install build-essential (macOS: xcode-select --install)")
    line("SDL2 for mingw", sdl2_mingw(), "python build.py setup-sdl2")
    line("SDL2 (Linux dev files)", which("sdl2-config") or (which("pkg-config") and subprocess.run([which("pkg-config"), "--exists", "sdl2"]).returncode == 0 and "pkg-config"), "apt install libsdl2-dev libegl1-mesa-dev libgles2-mesa-dev (macOS: brew install sdl2)")
    say("Windows needs one of (zig, mingw-w64) plus SDL2 for mingw; Linux needs gcc/clang plus the SDL2 dev files; macOS needs the Xcode "
        "command line tools plus SDL2 (`brew install sdl2`). The rest is for the data.")


def _has(mod):
    try:
        __import__(mod)
        return True
    except ImportError:
        return False


def pipeline(*args):
    run([sys.executable, os.path.join(ROOT, "tools", "pipeline.py")] + list(args), cwd=ROOT)


# -------------------------------------------------------------------------------------------------------- wizard
# The guided path for people who just want the game: `python build.py` (or double-click setup.bat / run ./setup.sh).
# It installs what it can by itself, asks where your copy of the game is, checks it, builds, and says where the result is.
from setupkit import KNOWN, identify, find_other, Bar, run_logged, progress, TERMUX, DATA_WEIGHTS  # noqa: E402,F811  (the versions' main, the chosen copy checked; the progress bar)
KNOWN_MD5 = {v: k for k, v in KNOWN.items()}
REQ_MODULES = ["capstone", "unicorn", "PIL", "numpy"]


def ensure_modules():
    """the Python packages the converters use; installs them, in a private virtual environment if the system Python refuses"""
    missing = [m for m in REQ_MODULES if not _has(m)]
    if not missing:
        say("Python packages: all there.")
        return
    req = os.path.join(ROOT, "tools", "requirements.txt")
    say("Installing the Python packages the converters need (%s)..." % ", ".join(missing))
    if subprocess.run([sys.executable, "-m", "pip", "install", "-r", req]).returncode == 0:
        import importlib
        importlib.invalidate_caches()
        return
    if sys.prefix != getattr(sys, "base_prefix", sys.prefix):
        die("could not install the Python packages (pip failed, see above)")
    say("The system Python would not take them; making a private environment in .super3dx/venv ...")
    venv = os.path.join(TOOLS, "venv")
    if subprocess.run([sys.executable, "-m", "venv", venv]).returncode:
        die("could not make a virtual environment. On Debian/Ubuntu run: sudo apt install python3-venv python3-pip")
    # (the python.org Python's venv has Scripts\python.exe; MSYS2's, on Windows too, has bin/python.exe or bin/python3: take whichever is there)
    cands = [os.path.join(venv, d, n) for d in ("Scripts", "bin") for n in ("python.exe", "python3.exe", "python", "python3")]
    py = next((c for c in cands if os.path.isfile(c)), None)
    if not py:
        die("the virtual environment was made but has no Python in it (looked in %s). Install Python from python.org and run setup again, "
            "or run: %s -m pip install --break-system-packages -r %s" % (venv, sys.executable, req))
    if subprocess.run([py, "-m", "pip", "install", "-r", req]).returncode:
        die("could not install the Python packages (pip failed, see above)")
    sys.exit(subprocess.run([py] + sys.argv).returncode)  # carry on inside it


def ffmpeg_problem(path):
    """None if this ffmpeg runs and has the Bink video decoder the arcade's movies need, else what is wrong with it"""
    try:
        r = subprocess.run([path, "-hide_banner", "-decoders"], capture_output=True, text=True, timeout=60)
    except FileNotFoundError:
        return "the file does not exist or cannot be started"
    except (OSError, subprocess.SubprocessError) as e:
        return "it did not run (%s)" % e
    if r.returncode:
        return "it ran but failed (exit code %d)" % r.returncode
    if "bink" not in r.stdout.lower():
        return "it has no Bink decoder (a 'full' build is needed, not an 'essentials' one)"
    # the movies are made with libx264 (tools/pipeline.py): a build without it (an LGPL one, some package managers' own) passed the check above and
    # stopped the conversion at the movies step an hour in, "Unrecognized option 'preset'" (issue 106)
    try:
        e = subprocess.run([path, "-hide_banner", "-encoders"], capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.SubprocessError) as ex:
        return "it did not run (%s)" % ex
    if "libx264" not in e.stdout:
        return "it has no libx264 encoder, which the movies need (a 'full' build has it)"
    return None


def find_ffmpeg():
    """the first ffmpeg that works: FFMPEG, the PATH, the setup's own copy, a winget install (not on this process's PATH yet if it was made in this session)"""
    cands = [os.environ.get("FFMPEG"), which("ffmpeg")]
    exe = "ffmpeg.exe" if os.name == "nt" else "ffmpeg"
    cands += glob.glob(os.path.join(TOOLS, "ffmpeg", "**", exe), recursive=True)
    if os.name == "nt":
        base = os.path.join(os.environ.get("LOCALAPPDATA", ""), "Microsoft", "WinGet")
        cands.append(os.path.join(base, "Links", "ffmpeg.exe"))
        cands += glob.glob(os.path.join(base, "Packages", "Gyan.FFmpeg*", "**", "bin", "ffmpeg.exe"), recursive=True)
    for c in cands:
        if not c:
            continue
        why = ffmpeg_problem(c)
        if not why:
            return c
        say("ffmpeg at %s will not do: %s" % (c, why))
    return None


# a pinned 'full' build (it has the Bink decoder), Gyan's own GitHub release: its SHA-256 as GitHub lists it for the asset
FFMPEG_ZIP = ("https://github.com/GyanD/codexffmpeg/releases/download/9.0.2/ffmpeg-9.0.2-full_build.zip",
              "759d0a9831c436a0eb331ad36f236c06cb04aaa0005da46571f0e9d3d9206f6b")


def setup_ffmpeg():
    """a portable ffmpeg (Windows), kept in .super3dx/ffmpeg: the pinned download, its SHA-256 checked. None if it could not be had"""
    if os.name != "nt":
        return None
    url, sha = FFMPEG_ZIP
    dest = os.path.join(TOOLS, os.path.basename(url))
    out = os.path.join(TOOLS, "ffmpeg")
    try:
        download(url, dest, sha)  # (stops the setup with its own message when it cannot)
    except SystemExit as e:
        say(str(e))
        return None
    try:
        shutil.rmtree(out, ignore_errors=True)
        zipfile.ZipFile(dest).extractall(out)
    except (zipfile.BadZipFile, OSError) as e:
        say("could not unpack it (%s)" % e)
        return None
    finally:
        try:
            os.remove(dest)
        except OSError:
            pass
    return find_ffmpeg()


def preflight():
    """problems that would only show up an hour into the build; returns a message, or None if all is well"""
    if sys.version_info < (3, 9):
        return "Python %d.%d is too old: Super3DX+ needs Python 3.9 or newer (https://www.python.org/downloads/)." % sys.version_info[:2]
    try:
        os.makedirs(TOOLS, exist_ok=True)
        probe = os.path.join(TOOLS, ".write-test")
        open(probe, "w").write("x")
        os.remove(probe)
    except OSError as e:
        return ("I cannot write to the project folder (%s).\n  Move the folder somewhere you can write, such as C:\\Super3DXPlus or your home folder, "
                "not Program Files or a read-only location, and run setup again.\n  (%s)" % (ROOT, e))
    if os.name == "nt" and len(ROOT) > 70:
        return ("WARN:This folder's path is long (%d characters) and Windows can fail on very long paths during the build.\n  Moving the project folder "
                "closer to the drive's root, such as C:\\Super3DXPlus, avoids that." % len(ROOT))
    try:
        ROOT.encode("ascii")
    except UnicodeEncodeError:
        return ("WARN:This folder's path has characters other than plain English letters and digits, which some of the build tools may not handle.\n"
                "  Moving the project folder to a simple path, such as C:\\Super3DXPlus, avoids that.")
    return None

SKIP_HASH = ("tools/dev/", "tools/test/", "tools/pi/", "tools/setupkit.py", "tools/setup_", "tools/headline/dev/", "tools/headline/README.md", "tools/demangle.cpp",
             "tools/vkprogs/", "tools/vkglsl.py",  # (the Android app's Vulkan shader table: build_apk.py's, none of the data's)
             "tools/vs_server.py",  # (the stand-alone versus server)
             "tools/cardimport.py",  # (the YACardEmu card import: writes saves, no data)
             "tools/lite_data.py",
             "tools/modkit.py",  # (the game folder's mods/ and its templates: none of the data)  # (the Android Lite app's smaller copy of the data, made from the data; none of the data's own)
             "tools/perf_summary.py",  # (reads players' perf logs)
             "tools/fonts/", "tools/par.py")  # (the fonts used only where the system has none, Termux's; the process pool, which changes no output)


def _generated_in_tools(rel):
    """files the generators write into tools/ (they are git-ignored): not part of what makes the data"""
    d, f = os.path.split(rel)
    if d == "tools":
        return (f.endswith(".json") and f != "jpids.json") or f.endswith("_texts.txt") or f == "uvtab.txt"
    return rel == "tools/stage/barricades.txt" or rel.startswith("tools/vsdisc/")


def tools_hash(skip=(), only=None):
    """a fingerprint of everything that decides what the converted data and the generated sources look like: the converters and generators
    (not the setup helpers, tests and Pi scripts). If it is unchanged since a build, that build's data is still valid. skip: files left out
    (core_hash); only: just these files (step_hash)."""
    h = hashlib.sha256()
    base = os.path.join(ROOT, "tools")
    for dp, dn, fn in os.walk(base):
        dn[:] = sorted(d for d in dn if d != "__pycache__")
        for f in sorted(fn):
            full = os.path.join(dp, f)
            rel = os.path.relpath(full, ROOT).replace(os.sep, "/")
            if f.endswith(".pyc") or rel.startswith(SKIP_HASH) or _generated_in_tools(rel) or rel in skip or (only is not None and rel not in only):
                continue
            h.update(rel.encode())
            h.update(open(full, "rb").read().replace(b"\r\n", b"\n"))
    return h.hexdigest()


# Conversion steps cheap enough to redo alone (tools/pipeline.py convert --only <step>, seconds): the tools files only that step reads, and the data
# files it writes. When nothing but these files changed since a build, the setup redoes those steps and copies their files into the build, instead of the
# hour-long conversion. (A file another step reads too belongs to the core: changing it still converts everything.)
STEP_ONLY = {"extras": (("tools/extrapack.py",), ("menu_extra.bin",)),
             "sound": (("tools/soundlist.py",), ("sound",)),  # (a folder: copied whole, the music in it kept)
             "hud": (("tools/hudpack.py",), ("hud.bin", "meters.bin")),  # (the race HUD and the cars' dials: the Japan build's R35 needles, issue 121)
             "menu-music": (("tools/menubgm.py",), ("sound",)),  # (Maxi 3's and 3DX's menu music, issue 94)
             "ghosts": (("tools/ghostpack.py",), ("ghosts.bin",)),  # (the starter ghosts of Ghost Versus Battle)
             "coin": (("tools/stage/pack_coin.py",), ("coin.wpk", "tgfloor.wpk")),  # (the Maxi Coin of its result screen, the floor grid of the ghost battle's cars coming in)
             "minicourse": (("tools/stage/pack_mini.py",), ("minicourse.wpk", "minicourse.names"))}
# the maps (seconds each): no files of their own (pack.py and pack_city.py are every pack's), so only an UPGRADES entry names them
STEP_ONLY.update({"tokyo-day": ((), ("tokyo.wpk", "sky.wpk")), "tokyo-night": ((), ("tokyo_night.wpk", "sky_night.wpk"))})
# (a map's step packs its sky too: sky[_<city>][_night].wpk, every one at 8 bits a channel since 1.1.2)
STEP_ONLY.update({"%s-%s" % (c, t): ((), tuple(f % (c, "" if t == "daytime" else "_night") for f in ("%s%s.wpk", "sky_%s%s.wpk")))
                  for c in ("oosaka", "hakone", "nagoya", "fukuoka") for t in ("daytime", "night")})
MAP_STEPS = tuple(s for s in STEP_ONLY if s.startswith(("tokyo-", "oosaka-", "hakone-", "nagoya-", "fukuoka-")))
# the car packs (a minute or two each): every step pack_cars.py makes, all redone when it changes. The cars and the aero sets share data/cars
# (copied once, with the first)
STEP_ONLY.update({"cars": (("tools/stage/pack_cars.py",), ("cars",)), "cars-aero-a": (("tools/stage/pack_cars.py",), ()),
                  "cars-aero-b": (("tools/stage/pack_cars.py",), ()), "cars-aero-c": (("tools/stage/pack_cars.py",), ()),
                  "wheels": (("tools/stage/pack_cars.py",), ("wheels",)), "characters": (("tools/stage/pack_cars.py",), ("chara",))})
CAR_STEPS = ("cars", "cars-aero-a", "cars-aero-b", "cars-aero-c", "wheels", "characters")
# the stickers (pack_vinyl.py: a few minutes, every car's)
STEP_ONLY["vinyl"] = (("tools/stage/pack_vinyl.py",), ("vinyl",))
# the attract intro (tools/introsrc.py: a Gemballa build's is the Japan dump's, with the Blackbird, issue 181)
STEP_ONLY["intro"] = (("tools/introsrc.py",), ("intro.mp4", "intro.wmv"))
# the Export version's Gemballa cars from a Japan dump (tools/gemballa.py, issue 79), put in or taken out of an existing build: the generation (every
# update's), their car packs, aero A (they have no B or C), the story's rival models, their stickers, menu_extra.bin (their pictures, names and the
# six-maker select) and the intro (the Blackbird's). menu.bin is the same with or without them: no hour-long conversion either way.
GEM_STEPS = ("cars", "cars-aero-a", "characters", "vinyl", "extras", "intro")
# steps whose files the sources' generation makes (pipeline.py gen, which every update runs first): only copied, no conversion step run
GEN_STEPS = ("minicourse",)
_STEP_FILES = tuple(f for files, _ in STEP_ONLY.values() for f in files)


def core_hash():
    """tools_hash without the files of STEP_ONLY's steps"""
    return tools_hash(skip=_STEP_FILES)


def step_hash(name):
    return tools_hash(only=STEP_ONLY[name][0])


# Builds made before build-info.json had "core" and "steps": their "tools" fingerprint, the core fingerprint the tools had then, and the steps that bring
# that build's data up to date. An entry counts only while the core is still that one (anything else changed since: the full conversion, as before).
CORE_NOW = "d3c25de8fb980d45971ab0a448ef1cdf996d9734ff990aa6614e876d956bf67a"  # (core_hash() of these tools: once any core file changes it no longer matches, and the upgrades below give way to the full conversion)
# The next release (after 1.2.4, Dec 2026): CORE_NOW is left as it was on purpose. core_hash() is another now (meterdb.py, extrapack.py and
# cardb.py changed: the turbo gauge, the ghost battle's pictures, the arcade's maker numbers), so neither CORE_SAME nor UPGRADES applies and every
# earlier build's data is converted whole: meters.bin and menu_extra.bin come out new, with no half-updated data to go wrong. After that release,
# set CORE_NOW to its core_hash() as usual.
# Cores from before whose data differs from today's only by STEP_ONLY's steps: a build-info.json with "steps" says which of them it lacks.
CORE_SAME = (
    "058ac4e106618bde6558cee82cc7821727069fcd2ca0f5ffe59a36170c5cd3d7",  # 1.2.0 to 1.2.3: since then the menu-music step (pipeline.py: the step alone, issue 94), hudpack.py the hud step's own and 12 ids more in jpids.json (the code's, issue 121)
    "9811df7521cce8937b48cea4c2275c1f2a582ebcbdd4bc7d82b0e3e0144f2711",  # between 1.2.3 and 1.2.4 (never released): with the menu-music step, before issue 121
    "9792fe985d6615f9cb77e71f53b0da8363e2003b347592f6725b019a81beba65",  # 1.2.4: since then Ghost Versus Battle (the ghosts step, extras' pictures and card pages) and the story rivals' cars (extras' names; cardb.py, rivaldb.py, ghostdb.py, gemballa.py, pack_backfire.py: generated sources, which every update makes anew)
    "48f6d1859c877756e36b1db2112d4c8b256bc2aac786022e752624c53eaf7338",  # before time attack's recorded runs: tools/addrs/export.json's three addresses more (the sampler's, for rc_addr.h, which every update makes anew); the data the same
)
# The same for a core newer than CORE_NOW (CORE_NOW's entries above stay as they are: changing it would bring back the old builds' upgrades):
# a build-info.json whose core is one of CORE_SAME_TODAY's keeps its data while the tools' core is CORE_TODAY.
CORE_TODAY = "ba98556ba4764b896b6d3277d7433f3527bf842c3e7f6826060869ba1450051e"  # (core_hash() of these tools; tools/test/check_core.py says when it is stale)
CORE_SAME_TODAY = (
    "5e3abfd014563455ba1b09495b9ca50eb8088e79429e9d63b1fac22b43ef3d30",  # 1.3.0: since then the faster conversion (steps side by side, the menu's pictures read once, its packing on every core; pipeline.py, menupack.py) and the fonts' fallback (sysdeps.py, infopage.py): every data file the same, compared byte for byte
    "87e5884c93bcf57392f0e05768cf45b942c350ff151174c01a0d070a2b7e4391",  # 1.3.1: since then the gem cars' gull wing doors (scene.py names the doors' transforms, which only their gullanm_body.igb have, read by nothing before, and reads Cg source car programs only when pack_cars.py asks, for its own steps; pack.py's door group; three ids more in jpids.json, the code's; weartexts.py's gull_texts.txt, which only extrapack.py reads): every data file the same; the cars and extras steps redone (pack_cars.py, extrapack.py)
    "b0b0886389ac3caabfa23944c3e003412e379274b2839c34292b0a749b721806",  # 1.3.2: since then the story rivals' cars' shown names with their trims (cardb.py, issue 168: cardb.h's, and a "trim" in cars.json's rivals, which extrapack.py does not read), a dump view refused as the game (pipeline.py, issue 177) and the intro a step of its own (issue 181: the movies step makes it no more, and every build lacks the new step, which makes it again): every other data file the same
)
# Step fingerprints whose output is the same as today's step's (compared byte for byte): a build made with them does not redo the step
STEP_SAME = {}  # (1.3.0's car packs differ from today's: today's have the black name plates)
STEP_SAME.update({"vinyl": ("822675e040a8d1c2900eb692f154a71159f3f9609c91e4bd928c6157aaebde34",)})  # 1.3.0's pack_vinyl.py (likewise)
UPGRADES = {
    # Every entry's core is today's: tools/stage/pack_cars.py became the car steps' own and the Android shader table (tools/vkprogs, vkglsl.py) left
    # the fingerprint after 1.1.2; nothing else in the core changed since 1.1.0. Since 1.1.2: the brake lamps' winkers by their meshes' names (issue
    # 89), so the car steps in every entry. Also since 1.1.2, the Export version's Gemballa cars (issue 79: cardb.py, menupack.py, pipeline.py, the new
    # gemballa.py): without them a build's data is the same as before (menu.bin the same file), only the generation every update runs changed. And
    # since 1.1.2 the night maps' flare models in a group of their own (pack.py --flare, pack_city.py, pipeline.py's Tokyo: the fake bloom, issue 70),
    # so the map steps in every entry. And since 1.1.2 menu_extra.bin's new pictures (TO BE CONTINUED, the Japan build's win streak, the
    # Gemballa additions, the three new course cards' names and pictures) and the course select's 3D maps of those three courses (issue 73:
    # pack_mini.py): extras and minicourse in every entry.
    # 1.1.0 (1ba50ff): since then extrapack.py's new top bar title (GAMEPLAY), and the sound step's own list (tools/soundlist.py: the hits and the brakes,
    # issue 70; pipeline.py's prepare_sound reads it, nothing else in the pipeline changed), pack_mini.py's story cards (the story select's map) and the
    # maps' buildings by the arcade's blocks (pack.py --blocks, given only by the map steps: every other pack is as it was)
    "130b88ea6bd87ed21dd9497ec3a697da35efbdfab66c80c38e3e9935f6979136": (CORE_NOW, ("extras", "ghosts", "coin", "hud", "sound", "menu-music", "minicourse") + MAP_STEPS + CAR_STEPS),
    # 1.1.1 (234418a): the sound step's list, the story's miniatures and the maps' blocks since; in both, every sky at 8 bits a channel
    # (pack.py --rgba8, given only by the skies: the map steps, which copy the sky packs too)
    "b96d2955f3aaf0c4c93bab30461d8285c174732884bd1077f0d94202d7e30124": (CORE_NOW, ("extras", "ghosts", "coin", "hud", "sound", "menu-music", "minicourse") + MAP_STEPS + CAR_STEPS),
    # 1.1.2 (de23fc2), and 1.1.2 as re-tagged (04a720b: the Android shader table's new programs, which made it a different fingerprint)
    "05dd1ac763c2f5935765a6c345c19abc1965470bd00831f96c1e395f15504bbf": (CORE_NOW, ("extras", "ghosts", "coin", "hud", "sound", "menu-music", "minicourse") + MAP_STEPS + CAR_STEPS),
    "c07c3430271184cc95cf295c9f0ad2c48c0df93f94924488c907919289f7d4eb": (CORE_NOW, ("extras", "ghosts", "coin", "hud", "sound", "menu-music", "minicourse") + MAP_STEPS + CAR_STEPS),
}


def steps_to_redo(info):
    """the STEP_ONLY steps that bring a build's data up to date ([] none: it is), or None when the whole conversion is needed"""
    if not info:
        return None
    if info.get("tools") == tools_hash():
        return []
    core = core_hash()
    if (info.get("core") == core or (core == CORE_NOW and info.get("core") in CORE_SAME) or
            (core == CORE_TODAY and info.get("core") in CORE_SAME_TODAY)) and isinstance(info.get("steps"), dict):
        return [s for s in STEP_ONLY if info["steps"].get(s) != step_hash(s) and info["steps"].get(s) not in STEP_SAME.get(s, ())]
    up = UPGRADES.get(info.get("tools"))
    if up and up[0] == core:
        return list(up[1])
    return None


def read_info(folder):
    try:
        import json
        return json.load(open(os.path.join(folder, "build-info.json"), encoding="utf-8"))
    except (OSError, ValueError):
        return None


def gemballa_of(info):
    """the Japan dump an earlier build's Gemballa cars came from (build-info.json), or None"""
    g = (info or {}).get("gemballa")
    return g.get("dir") if isinstance(g, dict) else None


def write_info(folder, md5, region, game=None):
    import json, time
    jp = os.environ.get("SUPER3DX_GEMBALLA")
    commit = None
    if which("git") and os.path.isdir(os.path.join(ROOT, ".git")):
        r = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True, text=True)
        commit = r.stdout.strip() or None
    json.dump({"tools": tools_hash(), "core": core_hash(), "steps": {s: step_hash(s) for s in STEP_ONLY}, "main_md5": md5, "region": region, "built": time.strftime("%Y-%m-%d %H:%M"), "source_commit": commit, "game_dir": game,
               "gemballa": {"dir": jp, "main_md5": gemballa.JAPAN_MD5} if jp else None},
              open(os.path.join(folder, "build-info.json"), "w", encoding="utf-8"), indent=1)


def _get_json(url):
    """the JSON at a URL (the GitHub API), or None; Python's own HTTPS first, then the system's downloader (see _fetch_with_system_tool)"""
    import json, tempfile
    req = urllib.request.Request(url, headers={"User-Agent": "Super3DXPlus-setup", "Accept": "application/vnd.github+json"})
    try:
        with urllib.request.urlopen(req, timeout=20) as r:
            return json.loads(r.read().decode("utf-8"))
    except (OSError, ValueError):
        pass
    part = os.path.join(tempfile.gettempdir(), "super3dx-api.json")
    try:
        if _fetch_with_system_tool(url, part):
            return json.load(open(part, encoding="utf-8"))
    except (OSError, ValueError):
        pass
    return None


def _soft_download(url, dest):
    """a download that reports failure instead of stopping the setup"""
    say("downloading", url)
    part = dest + ".part"
    try:
        with urllib.request.urlopen(url, timeout=120) as r, open(part, "wb") as f:
            copy_with_bar(r, f, os.path.basename(dest))
        os.replace(part, dest)
        return True
    except OSError:
        pass
    if _fetch_with_system_tool(url, part):
        os.replace(part, dest)
        return True
    return False


def self_update():
    """look for a newer version on GitHub and offer to install it (tools/updater.py); if the setup's own files changed, run the new ones"""
    import updater
    mine = ["build.py", "tools/setupkit.py", "tools/updater.py"]
    before = {m: open(os.path.join(ROOT, m), "rb").read() for m in mine}
    r = updater.check(ROOT, say, yes, which, _get_json, _soft_download)
    if r == "updated" and updater.self_changed(ROOT, before):
        say("\nThe setup itself was updated: starting the new one.\n")
        env = dict(os.environ, SUPER3DX_NO_UPDATE="1")  # (no second check)
        sys.exit(subprocess.call([sys.executable, os.path.abspath(__file__)] + sys.argv[1:], env=env))
    return r


def last_game():
    """the game folder an earlier build here was made from (build-info.json), if it is still there: the newest of them"""
    found = []
    for f in glob.glob(os.path.join(ROOT, "Super3DXPlus-*", "build-info.json")):
        info = read_info(os.path.dirname(f))
        g = info and info.get("game_dir")
        if g and os.path.isdir(g) and find_game(g):
            found.append((info.get("built", ""), g))
    return [g for _, g in sorted(found, reverse=True)]


def refresh(game, target, opt, jobs, steps=()):
    """the quick update: the generated sources and the player; no data conversion but the quick steps asked for (STEP_ONLY: steps)"""
    pipeline("gen", game, "--phys")
    for s in steps:
        if s not in STEP_ONLY:
            die("not a quick step: %s" % s)
        if s not in GEN_STEPS:  # (the generation above made those)
            pipeline("convert", game, "--only", s)
    build_exe(target, None, opt, jobs)


def _rmtree(path):
    """a folder off, read-only files too (Windows will not delete those, and a copy from a read-only dump or OneDrive leaves them); what still
    will not come off is left"""
    import stat

    def again(fn, p, _exc):
        try:
            os.chmod(p, stat.S_IWRITE)
            fn(p)
        except OSError:
            pass
    if os.path.isdir(path):
        if sys.version_info >= (3, 12):
            shutil.rmtree(path, onexc=again)
        else:
            shutil.rmtree(path, onerror=again)


def seed_work_data(data, redo):
    """before an update's quick steps: the work folder (data/, which the last full conversion left, maybe the other version's) given this build's own
    menu.bin, which extrapack.py checks its pictures against, and its own copies of what the steps write (a folder like sound/ is copied back whole).
    With the Export version's there, a Japan update left out the Japan pictures the Export menu.bin has (issue 155)."""
    work = os.path.join(ROOT, "data")
    os.makedirs(work, exist_ok=True)
    names = {"menu.bin"} | {f for s in redo for f in STEP_ONLY[s][1]}
    for f in sorted(names):
        src, dst = os.path.join(data, f), os.path.join(work, f)
        if os.path.isdir(src):
            _rmtree(dst)
            shutil.copytree(src, dst, dirs_exist_ok=True)  # (what would not come off, a file OneDrive holds say, is written over: issue 179)
        elif os.path.isfile(src):
            if os.path.isfile(dst):
                import stat
                os.chmod(dst, stat.S_IWRITE)  # (a read-only one is not written over on Windows)
            shutil.copy2(src, dst)


def drop_gemballa(data):
    """the Gemballa cars' packs out of an Export build's data folder (tools/pipeline.py drop_gemballa)"""
    import pipeline as pl
    return pl.drop_gemballa(data)


def _pick(prompt, skip=None):
    """a game folder the player chooses (browsed, pasted or dragged in): find_game's folder, "skip" (when skip names what s does), or None to quit"""
    empty = 0
    while True:
        say("\n" + prompt)
        say(("Type or paste the folder's path (for example /sdcard/Download/WMMT3DX) and press Enter." if TERMUX else
             "Press Enter to browse for it, or paste / drag the folder into this window and press Enter.") +
            ("\n" + skip if skip else "") + "  (q to quit)")
        a = ask("> ")
        if a.lower() == "q":
            return None
        if skip and a.lower() in ("s", "skip", "n", "no"):
            return "skip"
        f = a or browse_folder()
        if not f:
            empty += 1
            if skip and empty >= 2:  # (nothing chosen twice, or no one at the keyboard)
                return "skip"
            if empty >= 5:
                return None
            continue
        g = game_from(f)
        if g:
            return g
        say("\nNo `main` file and `data` folder found in: %s" % f)


def _check(game):
    """(md5, version) of a chosen game folder after saying what it is, or None after saying why it will not do"""
    md5, main_v, data_v, problem = identify(game)
    say("\nGame folder: " + game)
    if problem:
        say("This copy will not work: " + problem)
        return None
    if main_v:
        say("Recognised: the %s version of 3DX+%s." % (main_v, " (Japanese text, with the three Gemballa cars)" if main_v == "Japan" else
                                                       " (English text, without the three Gemballa cars)"))
        return md5, main_v
    say("Its `main` is not one of the versions this project was tested with (its MD5 is %s; the Japan version's is %s, the Export\n"
        "version's %s: docs/BUILDS.md). A different revision or a damaged copy. It may still work, but expect problems." %
        (md5, *sorted(KNOWN, key=lambda k: KNOWN[k] != "Japan")))
    if not yes("Carry on anyway?", False):
        return None
    return md5, "Custom"


def choose_game(folder=None, gem_arg=None, also=()):
    """Step 2 of the setup: the copy of the game to build from, and for the Export version the Japan copy its Gemballa cars come from.
    Either version may be chosen first: the setup says what it found and offers the other (found by itself beside it when it can).
    `also`: more folders to look for the other version in (the phone's setup: every game folder it found). Returns (game, md5, version,
    japan_dump or None), or None to stop."""
    if not folder:  # (one already chosen, from a list or the command line: no need to explain the choice)
        say("Choose your copy of the game: the folder with a file called `main` and a folder called `data` inside.")
        say("Either version works: Japan (Japanese text) or Export (English). If you have both, choose either one first and the setup")
        say("will offer to combine them into the English version with the Gemballa cars.")
    game = game_from(folder) if folder else None
    if folder and not game:
        say("\nNo `main` file and `data` folder found in: %s" % folder)
    if not game and not folder:
        for g in last_game()[:1]:
            say("\nYour last build here used this game folder:\n    " + g)
            if yes("Use it again?"):
                game = find_game(g)
    while True:
        if not game:
            game = _pick("Choose your game folder.")
            if not game:
                return None
        ok = _check(game)
        if ok:
            break
        game = None
    md5, region = ok
    if region == "Japan":
        if gem_arg and gem_arg.lower() != "none":
            die("--gemballa is for the Export version: choose the Export version's folder as the game")
        if gem_arg:
            return game, md5, region, None
        other = find_other(game, "Export", list(also) + last_game())
        say("\nWith the Export version too, the setup can make the English version with the Gemballa cars added from this one.")
        if other:
            say("I found your Export version here:\n    " + other)
            if yes("Build the English version with the Gemballa cars from the two? (n: the Japan version)"):
                return _export_with(other, game)
            return game, md5, region, None
        say("  1) build the Japan version (Japanese text)")
        say("  2) choose your Export version too, for the English version with the Gemballa cars")
        if ask("Which? [1] ", "1").strip() != "2":
            return game, md5, region, None
        while True:
            ex = _pick("Choose your Export version's folder.", "To build the Japan version instead, type s and press Enter.")
            if not ex:
                return None
            if ex == "skip":
                return game, md5, region, None
            r = _check(ex)
            if r and r[1] == "Export":
                return _export_with(ex, game)
            if r:
                say("That is the %s version, not the Export version." % r[1])
    if region != "Export":
        return game, md5, region, None
    # the Export version: the Gemballa cars from a Japan copy (issue 79)
    if gem_arg:
        if gem_arg.lower() == "none":
            return game, md5, region, None
        why = gemballa.problem(gem_arg)
        if why:
            die("--gemballa: " + why)
        return game, md5, region, gemballa.find_dump(gem_arg)
    say("\nThe Export version comes without the three Gemballa cars (and its story gives their drivers other cars). With your Japan")
    say("version too, the setup puts them back: the cars in the car select and the story's Gemballa rivals. Everything else stays English.")
    old = gemballa_of(read_info(os.path.join(ROOT, "Super3DXPlus-Export")))
    near = (gemballa.find_dump(old) if old and not gemballa.problem(old) else None) or find_other(game, "Japan", list(also) + last_game())
    if near:
        say("%s:\n    %s" % ("Your last build had them, from the Japan version in" if old and near == gemballa.find_dump(old) else
                              "I found your Japan version here", near))
        if yes("Add the Gemballa cars from it?"):
            return game, md5, region, near
        return game, md5, region, None
    while True:
        jp = _pick("To add the Gemballa cars, choose your Japan version's folder.",
                   "Without a Japan version (or to build without them), type s and press Enter.")
        if not jp:
            return None
        if jp == "skip":
            say("The Export version, without the Gemballa cars.")
            return game, md5, region, None
        why = gemballa.problem(jp)
        if not why:
            say("The Gemballa cars come from: " + gemballa.find_dump(jp))
            return game, md5, region, gemballa.find_dump(jp)
        say("\nThat folder will not do: " + why)


def _export_with(export, japan):
    """the English version with the Gemballa cars: the Export copy built, the Japan copy giving the cars"""
    md5 = KNOWN_MD5["Export"]
    why = gemballa.problem(japan)
    if why:
        say("\nThe Gemballa cars cannot come from the Japan copy: " + why + "\nBuilding the Export version without them.")
        return export, md5, "Export", None
    say("\nBuilding the Export version (English) from:\n    %s\nwith the Gemballa cars from the Japan version in:\n    %s" % (export, japan))
    return export, md5, "Export", gemballa.find_dump(japan)


def move_aside(dest):
    """rename a game folder out of the way of its new build: the path it went to, or None while something holds it (Windows will not move a folder a running game,
    an Explorer window or a command window has open, issue 97). A leftover .old that could not be deleted gets a new name beside it, not a failed move onto it."""
    for i in range(1, 100):
        old = dest + (".old" if i == 1 else ".old%d" % i)
        shutil.rmtree(old, ignore_errors=True)
        if os.path.exists(old):
            continue
        try:
            os.replace(dest, old)
            return old
        except OSError:
            return None
    return None


def folder_movable(dest):
    """whether a game folder can be moved now (renamed and put straight back)"""
    import time
    tmp = dest + ".check"
    if os.path.exists(tmp):
        return False
    try:
        os.replace(dest, tmp)
    except OSError:
        return False
    for _ in range(50):
        try:
            os.replace(tmp, dest)
            return True
        except OSError:
            time.sleep(0.1)
    sys.exit("The game folder was moved to %s for a moment and could not be put back: rename it back to %s by hand." % (tmp, dest))


def wizard(folder, opt, jobs, full=False, gem_arg=None):
    target = "windows" if os.name == "nt" else "macos" if platform.system() == "Darwin" else "linux"
    total = 4
    for stream in (sys.stdout, sys.stderr):  # a Windows console that cannot show a character must not stop the build
        try:
            stream.reconfigure(errors="replace")
        except Exception:
            pass
    self_update()
    problem = preflight()
    if problem and problem.startswith("WARN:"):
        say("\nNote: " + problem[5:])
        if not yes("Carry on anyway?", False):
            return 1
    elif problem:
        say("\nCannot start: " + problem)
        return 1
    say("")
    say("Super3DX+ setup")
    say("This builds the game from YOUR OWN copy of Wangan Midnight Maximum Tune 3DX+. It needs an internet connection for a few small")
    say("downloads and about 15 GB of free disk space. The build takes 5 to 20 minutes on most PCs; you can leave it alone while it works.")
    free = shutil.disk_usage(ROOT).free / 2**30
    if free < 15:
        say("\nWARNING: only %.0f GB free on this drive; the build needs about 15 GB." % free)
        if not yes("Carry on anyway?", False):
            return 1

    # 1 ------------------------------------------------------------------------------------------------------------
    step(1, total, "get the tools (automatic)")
    ensure_modules()
    if target == "windows":
        if not (find_zig() or which("x86_64-w64-mingw32-gcc-posix", "x86_64-w64-mingw32-gcc")):
            setup_zig()
        else:
            say("C compiler: found.")
        if not sdl2_mingw():
            setup_sdl2()
        else:
            say("SDL2: found.")
    else:
        missing = []
        if target == "macos" and which("xcode-select") and subprocess.run([which("xcode-select"), "-p"], capture_output=True).returncode != 0:
            missing.append("the Xcode command line tools")  # (/usr/bin/clang is a stub until they are installed)
        if not which("gcc", "clang", "cc"):
            missing.append("a C compiler")
        if not (which("sdl2-config") or (which("pkg-config") and subprocess.run([which("pkg-config"), "--exists", "sdl2"]).returncode == 0)):
            missing.append("the SDL2 development files")
        if missing:
            say("\nMissing: " + " and ".join(missing) + ". " + ("On macOS: the Xcode command line tools bring the compiler, Homebrew the rest:\n\n    xcode-select --install\n    brew install sdl2 ffmpeg\n"
                if target == "macos" else "On Ubuntu/Debian/Raspberry Pi OS, install them with:\n\n    sudo apt install build-essential libsdl2-dev libegl1-mesa-dev libgles2-mesa-dev ffmpeg\n"))
            say("then run this again.")
            return 1
    ff = find_ffmpeg()
    if not ff and os.name == "nt":
        say("\nffmpeg (it converts the game's sound and movies) is not installed, or the one on this PC will not do.")
        if which("winget") and yes("Install it now with winget? (a normal Windows installer; it may ask for permission)"):
            subprocess.run(["winget", "install", "--id", "Gyan.FFmpeg", "-e", "--accept-package-agreements", "--accept-source-agreements"])
            ff = find_ffmpeg()
        if not ff and yes("Download a portable copy for the setup to use instead? (about 200 MB, kept in the setup's own folder, nothing is installed)"):
            ff = setup_ffmpeg()
    if not ff:
        say("\nffmpeg is missing. Install it (Windows: winget install Gyan.FFmpeg, or https://www.gyan.dev/ffmpeg/builds/ - the 'full' build;")
        say("Linux: sudo apt install ffmpeg), then run this again.")
        return 1
    os.environ["FFMPEG"] = ff
    say("ffmpeg: " + ff)

    # 2 ------------------------------------------------------------------------------------------------------------
    step(2, total, "choose your game")
    picked = choose_game(folder, gem_arg)
    if not picked:
        return 1
    game, md5, region, jp = picked

    # 3 ------------------------------------------------------------------------------------------------------------
    import time
    dest = os.path.join(ROOT, "Super3DXPlus-" + region)
    info = read_info(dest)
    exe_name = "super3dx.exe" if target == "windows" else "super3dx"
    if jp:
        os.environ["SUPER3DX_GEMBALLA"] = jp
    else:
        os.environ.pop("SUPER3DX_GEMBALLA", None)
    redo = steps_to_redo(info) if not full and info and info.get("main_md5") == md5 else None  # (the quick conversion steps the data needs: [] none, None all)
    gem_change = redo is not None and bool(jp) != bool(gemballa_of(info))
    if gem_change:  # (the Gemballa cars in or out of an existing build: its quick steps, whatever else it needs)
        redo = [s for s in STEP_ONLY if s in redo or s in GEM_STEPS]
    can_update = redo is not None and os.path.isfile(os.path.join(dest, exe_name)) and os.path.isdir(os.path.join(dest, "data"))
    if can_update:
        say("\nFound your earlier build: " + dest)
        built_when = (info.get("built", "earlier"), (" from commit " + info["source_commit"]) if info.get("source_commit") else "")
        if gem_change:
            say("Built %s%s. The Gemballa cars are %s it with a few of its files (%s), made again with the player:" %
                (built_when + ("put into" if jp else "taken out of", ", ".join(f for s in redo for f in STEP_ONLY[s][1]))))
            say("a few minutes, not the full conversion, and your saves are not touched (a Gemballa car in them stays there, unseen, "
                "until a build with them reads it again).")
        elif redo:
            say("Built %s%s. Most of its converted data is still valid; only a few small files (%s) are made again, with the player:" %
                (built_when + (", ".join(f for s in redo for f in STEP_ONLY[s][1]),)))
            say("a few minutes, not the full conversion, and your saves are not touched.")
        else:
            say("Built %s%s. The converted data is still valid (nothing that makes it has changed), so only the player needs rebuilding:" % built_when)
            say("a few minutes, and your saves and data are not touched.")
        if not yes("Update it now?"):
            return 1
    else:
        if os.path.isdir(dest):
            say("\nFound an earlier build in " + dest)
            say("It cannot be updated in place (%s), so the data must be converted again (5 to 20 minutes)." %
                ("you asked for a full rebuild" if full else "the data tools changed since, or it was built by an older setup"))
            say("Your saves in its `save` folder are kept: they are copied into the new build.")
        # the other version's saves, for a first build of this one (Japan to English, the common case): copied in at the end, that build keeping its own
        other_name = "Super3DXPlus-" + ("Japan" if region == "Export" else "Export")
        other_save = os.path.join(ROOT, other_name, "save")
        bring_saves = None
        if not os.path.isdir(os.path.join(dest, "save")) and os.path.isdir(other_save) and os.listdir(other_save):
            say("\nYou have a %s build with saves (%s)." % ("Japan" if region == "Export" else "Export", os.path.join(other_name, "save")))
            if yes("Copy its saves into this %s build? (The %s build keeps its own; your cars, records and settings carry over.)" %
                   (region, "Japan" if region == "Export" else "Export")):
                bring_saves = other_save
        if not yes("\nReady. Start the build now? (5 to 20 minutes; nothing to click once it starts)"):
            return 1
        while os.path.isdir(dest) and not folder_movable(dest):  # (found now, not after the hour: the new build replaces this folder at the end; issue 97)
            say("\nThe earlier build in\n\n    %s\n\nis in use, so the new one could not replace it at the end. "
                "Close the game, any File Explorer window showing that folder, and any command window opened in it." % dest)
            if not yes("Check again?"):
                return 1
    step(3, total, "build the player" if can_update else "convert the data and build the game (nothing to click)")
    t0 = time.time()
    log = os.path.join(ROOT, "build", "logs", "setup-%s.txt" % time.strftime("%Y%m%d-%H%M%S"))
    say("(everything below is also saved in %s)\n" % os.path.relpath(log, ROOT))
    cmd = [sys.executable, os.path.abspath(__file__), "refresh" if can_update else "all", game, "--target", target, "-O" + opt, "-j", str(jobs)]
    if can_update and redo:
        cmd += ["--steps", ",".join(redo)]
        seed_work_data(os.path.join(dest, "data"), redo)
    try:
        rc = run_logged(cmd, log, None if can_update else DATA_WEIGHTS, "building")
    except KeyboardInterrupt:
        say("\nStopped. Nothing is broken: run setup again whenever you like.")
        return 1
    if rc:
        explain_failure(log, rc)
        return 1

    # 4 ------------------------------------------------------------------------------------------------------------
    step(4, total, "done")
    built = os.path.join(ROOT, "build", target)
    if can_update:
        try:
            for f in ([exe_name, "SDL2.dll"] + ANGLE_DLLS if target == "windows" else [exe_name]):
                shutil.copy2(os.path.join(built, f), os.path.join(dest, f))
            for s in redo:  # (the data files the quick steps made again, into the build's data folder)
                for f in STEP_ONLY[s][1]:
                    src = os.path.join(ROOT, "data", f)
                    if os.path.isdir(src):
                        shutil.copytree(src, os.path.join(dest, "data", f), dirs_exist_ok=True)
                    else:
                        shutil.copy2(src, os.path.join(dest, "data", f))
            if region == "Export" and not jp:  # (a build that had the Gemballa cars: their packs out of it)
                drop_gemballa(os.path.join(dest, "data"))
            make_mods(os.path.join(dest, "Super3DX+.app", "Contents", "Resources") if target == "macos" else dest)
        except PermissionError:
            say("\nThe game could not be updated because a file is in use: close the game (and any window showing that folder) and run setup again.")
            return 1
        write_info(dest, md5, region, game)
        say("Updated in %d minutes." % ((time.time() - t0) // 60))
    else:
        pk = os.path.join(built, "package")
        old = None
        if os.path.isdir(dest):  # replace the earlier build, keeping its saves
            while True:
                if os.path.isdir(os.path.join(dest, "save")):  # (again on each try: the game may have saved since)
                    shutil.copytree(os.path.join(dest, "save"), os.path.join(pk, "save"), dirs_exist_ok=True)
                if os.path.isdir(os.path.join(dest, "mods")):  # (the player's mods too)
                    shutil.copytree(os.path.join(dest, "mods"), os.path.join(pk, "mods"), dirs_exist_ok=True)
                old = move_aside(dest)
                if old:
                    break
                say("\nThe new build is finished, but the earlier one in\n\n    %s\n\ncannot be moved out of the way: something is using it. "
                    "Close the game, any File Explorer window showing that folder, and any command window opened in it, then try again." % dest)
                if not yes("Try again now?"):
                    say("\nYour earlier build and its saves are untouched. The new build is in\n\n    %s\n\n"
                        "To finish by hand: rename the old folder, then move that `package` folder to\n\n    %s\n\n"
                        "and copy the `save` folder from the old build into it." % (pk, dest))
                    return 1
        if bring_saves and not os.path.isdir(os.path.join(pk, "save")):
            shutil.copytree(bring_saves, os.path.join(pk, "save"), ignore=shutil.ignore_patterns("log*.txt", "perf.log"))
            say("Your saves from the other version were copied in.")
        os.replace(pk, dest)
        write_info(dest, md5, region, game)
        if old:
            shutil.rmtree(old, ignore_errors=True)
        say("Built in %d minutes." % ((time.time() - t0) // 60))
    exe = os.path.join(dest, "super3dx.exe" if target == "windows" else "play.command" if target == "macos" else "play.sh")
    say("\nYour game is in this folder:\n\n    " + dest + "\n")
    say("To play: open that folder and %s. Your saves are kept in its `save` folder." %
        ("double-click super3dx.exe" if target == "windows" else "double-click Super3DX+.app (or run play.command)" if target == "macos" else "run play.sh"))
    say("To move the game to another PC, copy or zip that whole folder. Do not share it: it contains the game's data.")
    if region == "Japan":
        say("This is the Japan version, in Japanese. For English you need an Export copy of the game: run this again and choose it (or this folder,\n"
            "if the Export copy sits beside it). It is built as a separate Super3DXPlus-Export folder, keeps the Gemballa cars from this one, "
            "and offers to copy your saves over.")
    else:
        say("To build the other version (Japan / Export), run this again and choose that game folder.")
    say("After a new version of Super3DX+ comes out, run this again: it only redoes what changed.")
    if yes("\nStart the game now?"):
        if target == "windows":
            os.startfile(exe)
        else:
            subprocess.Popen([exe])
    return 0


def _guided(which_one, jobs):
    """the Raspberry Pi / Android setups (tools/setup_pi.py, tools/setup_android.py): run after the main setup"""
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(errors="replace")
        except Exception:
            pass
    try:
        ensure_modules()
        mod = __import__("setup_pi" if which_one == "pi" else "setup_android")
        sys.exit(mod.run(os.path.abspath(__file__), jobs))
    except KeyboardInterrupt:
        sys.exit("\nStopped. Run it again whenever you like.")
    except SystemExit as e:
        if isinstance(e.code, str):
            say("\n" + "!" * 78 + "\n" + e.code.replace("build.py: ", "", 1) + "\n" + "!" * 78)
            sys.exit(1)
        raise
    except Exception:
        import traceback
        err = os.path.join(ROOT, "build", "logs", "setup-error.txt")
        os.makedirs(os.path.dirname(err), exist_ok=True)
        open(err, "w", encoding="utf-8").write(traceback.format_exc())
        say("\n" + "!" * 78 + "\nThe setup hit an unexpected problem (it is a bug in the setup, not your fault).\n"
            "Please open an issue at %s and attach this file:\n\n    %s\n" % (ISSUES, err) + "!" * 78)
        sys.exit(1)


def main():
    os.environ["PYTHONUTF8"] = "1"  # every Python tool this starts reads and writes UTF-8 (the Windows default, cp1252, cannot hold the Japanese text)
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", nargs="?", default="wizard", choices=["wizard", "update", "pi", "android", "gensrc", "refresh", "doctor", "setup-zig", "setup-sdl2", "data", "exe", "package", "all"])
    ap.add_argument("arcade", nargs="?", help="the arcade dump: a folder with main and data/ (for data, all and wizard)")
    ap.add_argument("--target", choices=["windows", "linux", "pi", "macos"], default=("windows" if os.name == "nt" else "macos" if platform.system() == "Darwin" else "linux"))
    ap.add_argument("--cc", help="the C compiler command to use (e.g. 'zig cc -target x86_64-windows-gnu')")
    ap.add_argument("-O", dest="opt", default="-O2", help="the optimisation flag (-O1 compiles quicker)")
    ap.add_argument("-j", dest="jobs", type=int, default=os.cpu_count() or 2, help="compiler processes at once")
    ap.add_argument("--no-media", action="store_true", help="data: skip the sounds, music and movies")
    ap.add_argument("--steps", default="", help="refresh: these quick conversion steps too (comma separated, build.py STEP_ONLY)")
    ap.add_argument("--full", action="store_true", help="wizard: rebuild everything even if the earlier build is up to date")
    ap.add_argument("--gemballa", metavar="JAPAN_DUMP", help="the Export version with the Gemballa cars from this Japan dump (data, all, gensrc, refresh; "
                    "wizard: answers its question, 'none' for none). tools/gemballa.py")
    a = ap.parse_args()
    if a.gemballa and a.cmd != "wizard":
        why = gemballa.problem(a.gemballa)
        if why:
            die("--gemballa: " + why)
        os.environ["SUPER3DX_GEMBALLA"] = gemballa.find_dump(a.gemballa)
    if a.cmd == "wizard":
        try:
            sys.exit(wizard(a.arcade, a.opt, a.jobs, a.full, a.gemballa))
        except KeyboardInterrupt:
            sys.exit("\nStopped. Run setup again whenever you like.")
        except SystemExit as e:  # a plain-language message from a helper (a failed download, a missing tool...)
            if isinstance(e.code, str):
                say("\n" + "!" * 78 + "\n" + e.code.replace("build.py: ", "", 1) + "\n" + "!" * 78)
                sys.exit(1)
            raise
        except Exception:
            import traceback
            err = os.path.join(ROOT, "build", "logs", "setup-error.txt")
            os.makedirs(os.path.dirname(err), exist_ok=True)
            open(err, "w", encoding="utf-8").write(traceback.format_exc())
            say("\n" + "!" * 78 + "\nThe setup hit an unexpected problem (it is a bug in the setup, not your fault).\n"
                "Please open an issue at %s and attach this file:\n\n    %s\n" % (ISSUES, err) + "!" * 78)
            sys.exit(1)
    if a.cmd == "update":
        sys.exit(0 if self_update() != "failed" else 1)
    if a.cmd == "gensrc":
        if not a.arcade:
            die("gensrc needs the arcade dump folder")
        pipeline("gen", a.arcade, "--phys")
        return
    if a.cmd in ("pi", "android"):
        _guided(a.cmd, a.jobs)
        return
    if a.cmd == "refresh":
        if not a.arcade:
            die("refresh needs the arcade dump folder")
        refresh(a.arcade, a.target, a.opt, a.jobs, [s for s in a.steps.split(",") if s])
        return
    if a.cmd == "doctor":
        doctor()
    elif a.cmd == "setup-zig":
        setup_zig()
    elif a.cmd == "setup-sdl2":
        setup_sdl2()
    elif a.cmd in ("data", "all"):
        if not a.arcade:
            die("%s needs the arcade dump folder" % a.cmd)
        why = identify(a.arcade)[3] if os.path.isfile(os.path.join(a.arcade, "main")) else None
        if why:  # (a Japan main in an Export folder: broken menus after an hour's conversion)
            die("this copy of the game will not work: " + why)
        progress("gen", "start")
        pipeline("gen", a.arcade, "--phys")
        progress("gen")
        if a.cmd == "all":  # (the player needs only what gen made: it compiles while the data converts)
            import threading
            built = {}

            def compile_player():
                try:
                    progress("compile", "start")
                    built["exe"] = build_exe(a.target, a.cc, a.opt, max(1, a.jobs // 2))
                    progress("compile")
                except SystemExit as e:
                    built["error"] = e
            th = threading.Thread(target=compile_player)
            th.start()
        try:
            pipeline("convert", a.arcade, *(["--no-media"] if a.no_media else []))
        finally:
            if a.cmd == "all":
                th.join()
        if a.cmd == "all" and "error" in built:
            raise built["error"]
    if a.cmd == "exe":
        build_exe(a.target, a.cc, a.opt, a.jobs)
    if a.cmd in ("package", "all"):
        package(a.target)


if __name__ == "__main__":
    main()
