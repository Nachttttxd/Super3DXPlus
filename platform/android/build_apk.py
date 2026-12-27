#!/usr/bin/env python3
"""Builds the Android app (the same as build.sh, in Python, so it also runs on Windows and macOS): an arm64-v8a APK for Android 9+, Vulkan through
src's GLES calls translated by platform/android/vkgl.c, AAudio sound. No Gradle: the SDK's build-tools and the NDK.

    python platform/android/build_apk.py --sdk <Android SDK> --jdk <JDK 17> --out <file.apk> [--pkg com.wmmt.port.export --label "Name"] [--embed <data folder>] [--icon <picture>]

  --sdk    the Android SDK (build-tools 35 or newer, a platform, an NDK in ndk/)
  --jdk    a JDK 17 or newer (javac, keytool)
  --embed  put the converted data folder inside the APK (one self-contained file of about 1 GB; the app copies it to its own storage on first start)
  --pkg / --label   another application id and name, so two builds (Japan, Export) install side by side
  --novk   OpenGL ES 3 instead of Vulkan
  --lite   Super3DX+ Lite, for old and slow phones: Android 5+, 32-bit (armeabi-v7a) and 64-bit ARM, OpenGL ES 2 or 3 (no Vulkan), OpenSL ES sound,
           the phone's own cuts (shorter map ranges, half map textures, no reflections or HQ pass), its own app id (<pkg>.lite) beside the full app.
           Pair it with tools/lite_data.py's smaller data for --embed.
  --icon   a picture for the app's icon (PNG, JPG or WebP, square is best: cropped to a square from its middle); without it a plain placeholder
  --keystore  the signing key (made if it does not exist). An update only installs over an app signed with the SAME key, so keep it.

Needs the generated sources (build.py gensrc <game folder>) and tools/vkprogs. It installs nothing."""
import argparse
import glob
import io
import os
import re
import shutil
import time
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
API = 28
LITE_API = 21  # (Lite: Android 5.0, the NDK's lowest)
ABI_TARGET = {"arm64-v8a": "aarch64-linux-android", "armeabi-v7a": "armv7a-linux-androideabi"}
WIN = os.name == "nt"
TERMUX = os.environ.get("PREFIX", "").startswith("/data/data/com.termux")  # building on the phone itself, in Termux (docs/ANDROID_ON_DEVICE.md)
NATIVE_SRCS = ("platform/android/main_android.c platform/sdl2/bgm.c src/app.c src/render.c src/hud.c src/car.c src/collide.c src/sound.c src/anm.c "
               "src/menu.c src/bind.c src/lights.c src/spark.c src/stagefx.c src/trail.c src/haptic.c src/ffb.c src/net.c src/vs_host.c src/nat.c src/http.c src/cardkey.c src/tarank.c src/lobby.c src/stun.c src/punch.c src/savedata.c src/title.c src/ghost.c src/phys/rc_runtime.c").split()
STORE_PASS = "super3dxdebug"


def say(*a):
    print(*a, flush=True)


def vkey(name):
    return [int(x) if x.isdigit() else 0 for x in re.split(r"[.\-]", name)]


def latest(folder):
    names = [n for n in os.listdir(folder) if not n.startswith(".")]
    if not names:
        raise SystemExit("%s is empty" % folder)
    return sorted(names, key=vkey)[-1]


def tool(directory, name, kinds=(".exe", ".bat", ".cmd", "")):
    """an executable in directory: name.exe / name.bat on Windows, name elsewhere (in Termux: the one on the PATH, `pkg install` put it there)"""
    if directory is None:
        p = shutil.which(name)
        if not p:
            raise SystemExit("%s was not found: in Termux run `pkg install aapt2 apksigner d8 openjdk-17 clang vulkan-headers vulkan-loader-android shaderc`" % name)
        return p
    for k in kinds:
        p = os.path.join(directory, name + k)
        if os.path.isfile(p):
            return p
    raise SystemExit("%s was not found in %s: is the Android SDK complete? (build-tools 35+, a platform and an NDK are needed)" % (name, directory))


def run(cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], cwd=kw.pop("cwd", ROOT), **kw)
    if r.returncode:
        raise SystemExit("a build command failed (exit code %d): %s ...\n  Its own message is just above." % (r.returncode, " ".join(str(c) for c in cmd[:3])))


def newer(a, b):
    return not os.path.exists(b) or os.path.getmtime(a) > os.path.getmtime(b)


VERSION_CODE, VERSION_NAME = "13", "1.3.3"

# The parts of the app that are the port's own and the same on every build, made once on a PC (--make-prebuilt) and kept in the code: the Java side
# (classes.dex), the resources and manifest for the two usual apps, and the Vulkan programs as SPIR-V. With them a build on the phone needs only
# clang and Python (no Java, d8, aapt2, apksigner, shader compiler or Android platform download). They are used while their inputs are unchanged
# (prebuilt/stamp.json): a change to the Java, the manifest, the programs or the version without a new --make-prebuilt falls back to the tools.
PREBUILT = os.path.join(ROOT, "platform", "android", "prebuilt")
PREBUILT_APPS = {"com.wmmt.port.export": "Super3DX+ (Export)", "com.wmmt.port": "Super3DX+ (Japan)"}


def prebuilt_inputs():
    import hashlib
    h = hashlib.sha256((VERSION_CODE + VERSION_NAME + repr(sorted(PREBUILT_APPS.items()))).encode())
    files = ["platform/android/AndroidManifest.xml", "platform/android/java/com/wmmt/port/MainActivity.java", "tools/vkglsl.py"]
    files += sorted(os.path.relpath(f, ROOT).replace(os.sep, "/") for f in glob.glob(os.path.join(ROOT, "tools", "vkprogs", "*")))
    for f in files:
        h.update(f.encode() + b"\0" + open(os.path.join(ROOT, f), "rb").read().replace(b"\r\n", b"\n"))
    return h.hexdigest()


def prebuilt_ok(pkg, label, vulkan):
    """whether the prebuilt parts fit this build: made from today's inputs, for this app id and name (no --label: the prebuilt one's)"""
    import json
    if not vulkan or pkg not in PREBUILT_APPS or label not in (None, PREBUILT_APPS[pkg]):
        return False
    try:
        stamp = json.load(open(os.path.join(PREBUILT, "stamp.json")))
    except (OSError, ValueError):
        return False
    need = ("classes.dex", "vkgl_spv.c.gz", "res-%s.ap_" % pkg)
    return stamp.get("inputs") == prebuilt_inputs() and all(os.path.isfile(os.path.join(PREBUILT, f)) for f in need)


def make_prebuilt(sdk, jdk):
    """platform/android/prebuilt from the SDK's tools (a PC with the Android SDK and a JDK)"""
    import gzip
    import json
    work = os.path.join(ROOT, "build", "android-prebuilt")
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(os.path.join(work, "classes"))
    os.makedirs(PREBUILT, exist_ok=True)
    bt = os.path.join(sdk, "build-tools", latest(os.path.join(sdk, "build-tools")))
    plat = os.path.join(sdk, "platforms", latest(os.path.join(sdk, "platforms")))
    ndk = os.path.join(sdk, "ndk", latest(os.path.join(sdk, "ndk")))
    host = latest(os.path.join(ndk, "toolchains", "llvm", "prebuilt"))
    android_jar = os.path.join(plat, "android.jar")
    env = dict(os.environ, JAVA_HOME=jdk, PATH=os.path.join(jdk, "bin") + os.pathsep + os.environ.get("PATH", ""))
    if not shutil.which("glslangValidator"):
        env["VKGLSL_CC"] = os.path.join(ndk, "shader-tools", host, "glslc" + (".exe" if WIN else ""))
    spv = os.path.join(work, "vkgl_spv.c")
    run([sys.executable, os.path.join(ROOT, "tools", "vkglsl.py"), "table", os.path.join(ROOT, "tools", "vkprogs"), spv], env=env)
    with open(spv, "rb") as f, gzip.GzipFile(os.path.join(PREBUILT, "vkgl_spv.c.gz"), "wb", 9, mtime=0) as g:
        g.write(f.read().replace(b"\r\n", b"\n"))
    classes = os.path.join(work, "classes")
    run([tool(os.path.join(jdk, "bin"), "javac"), "-source", "8", "-target", "8", "-nowarn", "-classpath", android_jar, "-d", classes,
         "platform/android/java/com/wmmt/port/MainActivity.java"], env=env)
    class_files = sorted(os.path.join(dp, f) for dp, _, fn in os.walk(classes) for f in fn if f.endswith(".class"))
    run([tool(bt, "d8"), "--release", "--min-api", str(API), "--lib", android_jar, "--output", work] + class_files, env=env)
    shutil.copyfile(os.path.join(work, "classes.dex"), os.path.join(PREBUILT, "classes.dex"))
    icon = os.path.join(work, "icon.png")
    run([sys.executable, os.path.join(ROOT, "tools", "dev", "placeholder_icon.py"), icon], env=env)
    icon_mipmaps(icon, os.path.join(work, "res"))
    res_zip = os.path.join(work, "res.zip")
    run([tool(bt, "aapt2"), "compile", "--dir", os.path.join(work, "res"), "-o", res_zip], env=env)
    for pkg, label in PREBUILT_APPS.items():
        manifest = app_manifest(pkg, label, work)
        run([tool(bt, "aapt2"), "link", "-o", os.path.join(PREBUILT, "res-%s.ap_" % pkg), "-I", android_jar, "--manifest", manifest,
             "--min-sdk-version", str(API), "--target-sdk-version", "33", "--version-code", VERSION_CODE, "--version-name", VERSION_NAME, res_zip], env=env)
    json.dump({"inputs": prebuilt_inputs(), "apps": PREBUILT_APPS, "version": VERSION_NAME}, open(os.path.join(PREBUILT, "stamp.json"), "w"), indent=1)
    say("made %s" % PREBUILT)


def app_manifest(pkg, label, work, lite=False):
    """the manifest for another application id and name (a second build, Export, installs beside the first with a data folder of its own)"""
    manifest = os.path.join(ROOT, "platform", "android", "AndroidManifest.xml")
    if not pkg and not lite:
        return manifest
    pkg = pkg or "com.wmmt.port"
    text = open(manifest, encoding="utf-8").read()
    if lite:
        text = text.replace('android:glEsVersion="0x00030000"', 'android:glEsVersion="0x00020000"')
    text = text.replace('package="com.wmmt.port"', 'package="%s"' % pkg).replace('android:name=".MainActivity"', 'android:name="com.wmmt.port.MainActivity"')
    text = re.sub(r'android:label="[^"]*"', 'android:label="%s"' % (label or "Super3DX+"), text)
    out = os.path.join(work, "AndroidManifest.xml")
    open(out, "w", encoding="utf-8").write(text)
    return out


PLATFORM_URL = "https://dl.google.com/android/repository/platform-34-ext7_r03.zip"  # the SDK's "platforms;android-34" (the same file for every host)
PLATFORM_SHA1 = "1f2e9478d6a7601425ceaa553311dc43191f103d"


def fetch_android_jar(dest):
    """Termux has no SDK: android.jar (the Android API for javac, d8 and aapt2) comes from Google's platform package, checked against its published checksum"""
    import hashlib
    import urllib.request
    say("downloading the Android platform 34 (63 MB; Google's Android SDK licence terms apply: https://developer.android.com/studio/terms) ...")
    try:
        data = urllib.request.urlopen(urllib.request.Request(PLATFORM_URL, headers={"User-Agent": "Super3DXPlus-build"}), timeout=120).read()
    except OSError as e:
        raise SystemExit("could not download the Android platform (%s): check the internet connection and run this again" % e)
    if hashlib.sha1(data).hexdigest() != PLATFORM_SHA1:
        raise SystemExit("the Android platform download is damaged (its checksum does not match): run this again")
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        name = [n for n in z.namelist() if n.endswith("/android.jar")][0]
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "wb") as f:
            f.write(z.read(name))


# the launcher icon at each screen density (Android picks the one for the screen: a single small one is blurred on a phone's)
ICON_DENSITIES = (("mdpi", 48), ("hdpi", 72), ("xhdpi", 96), ("xxhdpi", 144), ("xxxhdpi", 192))


def icon_picture(path):
    """the picture for --icon, opened and cropped to a square from its middle (any PNG, JPG, WebP or BMP Pillow reads)"""
    from PIL import Image
    if not os.path.isfile(path):
        raise SystemExit("the icon picture %s does not exist" % path)
    try:
        im = Image.open(path)
        im.load()
    except Exception as e:
        raise SystemExit("the icon picture %s could not be read (%s): use a PNG, JPG or WebP" % (path, e))
    im = im.convert("RGBA")
    side = min(im.size)
    left, top = (im.width - side) // 2, (im.height - side) // 2
    return im.crop((left, top, left + side, top + side))


def icon_mipmaps(path, res):
    """res/mipmap-<density>/icon.png from the picture"""
    from PIL import Image
    im = icon_picture(path)
    for density, n in ICON_DENSITIES:
        d = os.path.join(res, "mipmap-" + density)
        os.makedirs(d, exist_ok=True)
        im.resize((n, n), Image.LANCZOS).save(os.path.join(d, "icon.png"), optimize=True)


def compile_native(clang, termux, work, gfx, gfx_libs, env, abi="arm64-v8a", lite=False):
    """libwmmt.so: the arcade physics (kept while src/phys/phys_rc.c is unchanged) and the game, each compiled while the other is"""
    obj = "obj" if abi == "arm64-v8a" and not lite else "obj-" + abi
    phys_o = os.path.join(work, obj, "phys_rc.o")
    so = os.path.join(work, "apk", "lib", abi, "libwmmt.so")
    os.makedirs(os.path.dirname(so), exist_ok=True)
    os.makedirs(os.path.dirname(phys_o), exist_ok=True)
    phys = None
    if newer(os.path.join(ROOT, "src/phys/phys_rc.c"), phys_o):
        say("compiling the arcade physics and the game (a few minutes)...")
        phys = subprocess.Popen([str(c) for c in clang + ["-O2", "-fPIC", "-ffp-contract=off", "-DRC_FPT=double", "-w", "-Isrc/phys", "-c",
                                                          "src/phys/phys_rc.c", "-o", phys_o + ".part"]], cwd=ROOT, env=env)
    else:
        say("compiling the game...")
    objs = []
    srcs = NATIVE_SRCS + [s for s in gfx if s.endswith(".c")]
    warn = ["-Wall", "-Wno-unused-function"] if os.environ.get("SUPER3DX_WARNINGS") else ["-w"]  # (a player building the app has no use for them; SUPER3DX_WARNINGS=1 shows them)
    flags = ["-O2", "-fPIC", "-std=gnu99"] + warn + ["-DRC_FPT=double", "-DWMMT_EGL"] + [s for s in gfx if not s.endswith(".c")] + \
            (["-mcpu=cortex-a73"] if abi == "arm64-v8a" else []) + (["-DWMMT_LITE"] if lite else []) + ["-Isrc", "-Iplatform/android", "-Iplatform/sdl2", "-Ithird_party/stb"]
    # each file on its own, several at once (a phone has 8 cores): the game's part of the compile in a fraction of the time
    import concurrent.futures
    def one(src):
        o = os.path.join(work, obj, re.sub(r"[\\/:.]", "_", src) + ".o")
        r = subprocess.run([str(c) for c in clang + flags + ["-c", src, "-o", o]], cwd=ROOT, env=env)
        return o, r.returncode
    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - (1 if phys else 0))) as ex:
        results = list(ex.map(one, srcs))
    if phys is not None and phys.wait() != 0:
        raise SystemExit("compiling the arcade physics failed (its message is above)")
    if phys is not None:
        os.replace(phys_o + ".part", phys_o)
    bad = [s for s, (o, rc) in zip(srcs, results) if rc]
    if bad:
        raise SystemExit("compiling %s failed (the message is above)" % ", ".join(bad))
    run(clang + ["-shared", "-o", so] + [o for o, _ in results] + [phys_o, "-landroid"] + gfx_libs +
        ["-lOpenSLES" if lite else "-laaudio", "-llog", "/system/lib64/libz.so" if termux else "-lz", "-lm", "-Wl,-z,max-page-size=16384"], env=env)
    return so


def build_prebuilt(sdk, out_apk, pkg, embed, keystore, work, icon):
    """the app from the ready-made parts (PREBUILT): clang for the game, Python for the rest"""
    import gzip
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import apkpack
    for f in ("src/phys/phys_rc.c", "src/phys/rc_addr.h", "src/cardb.h"):
        if not os.path.isfile(os.path.join(ROOT, f)):
            raise SystemExit("missing %s: run `python build.py gensrc <your game folder>` first (the generated sources)" % f)
    try:
        import cryptography  # noqa: F401
    except ImportError:
        raise SystemExit("the app is signed with Python's cryptography package: " +
                         ("pkg install python-cryptography" if TERMUX else "pip install cryptography"))
    env = dict(os.environ)
    if sdk:  # (a PC: the NDK's clang)
        ndk = os.path.join(sdk, "ndk", latest(os.path.join(sdk, "ndk")))
        host = latest(os.path.join(ndk, "toolchains", "llvm", "prebuilt"))
        clang = [tool(os.path.join(ndk, "toolchains", "llvm", "prebuilt", host, "bin"), "clang"), "--target=aarch64-linux-android%d" % API]
        termux = False
    else:
        clang = [tool(None, "clang"), "--target=aarch64-linux-android%d" % API, "-idirafter", "third_party/khronos"]
        termux = True
    os.makedirs(work, exist_ok=True)
    spv = os.path.join(work, "vkgl_spv.c")
    text = gzip.open(os.path.join(PREBUILT, "vkgl_spv.c.gz")).read()
    if not os.path.isfile(spv) or open(spv, "rb").read() != text:
        open(spv, "wb").write(text)
    gfx = ["-DWMMT_VK", "platform/android/vkgl.c", os.path.relpath(spv, ROOT)]
    so = compile_native(clang, termux, work, gfx, ["/system/lib64/libvulkan.so" if termux else "-lvulkan"], env)

    say("packing...")
    if not icon:
        icon = os.path.join(ROOT, "data", "icon", "Icon-76@2x.png")
        icon = icon if os.path.isfile(icon) else None  # (the prebuilt resources already hold the plain placeholder)
    mips = {}
    if icon:
        from PIL import Image
        im = icon_picture(icon)
        for density, n in ICON_DENSITIES:
            b = io.BytesIO()
            im.resize((n, n), Image.LANCZOS).save(b, "PNG", optimize=True)
            mips[density] = b.getvalue()
    base = os.path.join(work, "base.apk")
    with zipfile.ZipFile(os.path.join(PREBUILT, "res-%s.ap_" % pkg)) as zr, zipfile.ZipFile(base, "w") as z:
        for info in zr.infolist():
            m = re.match(r"res/mipmap-(\w+?)(-v\d+)?/icon\.png$", info.filename)
            data = mips.get(m.group(1)) if m else None
            tmp = os.path.join(work, "entry.tmp")
            open(tmp, "wb").write(data if data is not None else zr.read(info.filename))
            apkpack.add_aligned(z, tmp, info.filename, stored=info.compress_type == zipfile.ZIP_STORED)
            os.remove(tmp)
        apkpack.add_aligned(z, os.path.join(PREBUILT, "classes.dex"), "classes.dex", stored=False)
        apkpack.add_aligned(z, so, "lib/arm64-v8a/libwmmt.so", stored=True, align=apkpack.PAGE)
        if embed:
            say("putting the game's data inside (%s)..." % embed)
            n = 0
            for f, arc in embed_files(embed):
                apkpack.add_aligned(z, f, arc, stored=False, level=1)
                n += 1
                if n % 500 == 0:
                    say("  %d files..." % n)
    size = os.path.getsize(base)
    if size >= 4 * 1024 ** 3 - 1:
        raise SystemExit("the APK would be %.1f GB; Android's signature format allows under 4 GB" % (size / 1024 ** 3))
    keystore = keystore or os.path.join(work, "debug.keystore")
    os.makedirs(os.path.dirname(os.path.abspath(out_apk)), exist_ok=True)
    say("signing...")
    apkpack.sign(base, out_apk, keystore, say=say, aligned=True)
    os.remove(base)
    say("built %s (%.0f MB)" % (out_apk, os.path.getsize(out_apk) / 1e6))
    return out_apk


# the arcade game's own data (the Japan and Export versions' data folders) that the port's converted data never has, by its path in the data folder:
# copied into a build's data folder by hand it doubled the APK past Android's 4 GB ("the APK would be 4.0 GB"), and the game does not read it.
# (The port's music is flat in sound/bgm, its sound effects at the top of sound/; the arcade's are in the folders below.)
ARCADE_ONLY = {"anime", "anime-cn", "anime-us", "audio.lua", "car", "car_height.lua", "car_light.lua", "car_list.lua", "car_list2.lua", "car_sample.lua",
               "changewheel", "characar", "clipplane", "config.lua", "config.lua.original", "coursearrow", "effect", "effect_config.lua", "fukuoka",
               "game_config.lua", "graphic", "hakone", "lua_common", "map_list.lua", "menu", "menu3d", "minimap", "movie", "movie-cn", "movie-us", "nagoya",
               "oosaka", "orvis.lua", "other_stage", "othercar", "otherlight", "shader", "sprite", "sprite-cn", "sprite-us", "stage_common",
               "stage_load_pre.lua", "system", "target", "test", "tokyo", "wheel", "wheel_list.lua",
               "sound/race_se", "sound/system_se", "sound/bgm/attract", "sound/bgm/maxi1", "sound/bgm/maxi2", "sound/bgm/maxi3", "sound/bgm/maxi3dx",
               "sound/bgm/maxi3plus", "sound/bgm/r", "sound/bgm/test", "carconfig/yt_DummyArgs.txt"}


def embed_files(embed):
    """(path, name in the APK) of the data folder's files that go inside the app: not the saves, the PC's movies and logs, or the arcade's own
    files copied into it (ARCADE_ONLY)"""
    skip_dirs = {"save", "save-run"}
    arcade = 0
    for dp, dn, fn in os.walk(embed):
        rel = os.path.relpath(dp, embed).replace(os.sep, "/")
        at = lambda name: name if rel == "." else rel + "/" + name
        for d in [d for d in dn if at(d) in ARCADE_ONLY]:
            arcade += sum(len(f) for _, _, f in os.walk(os.path.join(dp, d)))
        dn[:] = sorted(d for d in dn if d not in skip_dirs and at(d) not in ARCADE_ONLY)
        for f in sorted(fn):
            if at(f) in ARCADE_ONLY:
                arcade += 1
                continue
            if f.endswith((".wmv", ".log", ".part")):
                continue
            full = os.path.join(dp, f)
            yield full, "assets/wmmt/" + at(f)
    if arcade:
        say("  left out %d files of the arcade game's own that are in %s (the game does not use them: they can be deleted)" % (arcade, embed))


def build(sdk, jdk, out_apk, pkg=None, label=None, embed=None, vulkan=True, keystore=None, work=None, jobs=None, android_jar=None, icon=None,
          prebuilt=None, lite=False):
    work = work or os.path.join(ROOT, "build", "android-lite" if lite else "android")
    api = LITE_API if lite else API
    abis = ["arm64-v8a", "armeabi-v7a"] if lite else ["arm64-v8a"]
    if lite:  # (its own app id and name, so it installs beside the full app; no Vulkan; the ready-made parts are the full app's)
        vulkan, prebuilt = False, False
        pkg = (pkg or "com.wmmt.port") + ".lite"
        label = label or "Super3DX+ Lite"
    if icon:
        icon_picture(icon)  # (a picture that will not do: said now, not after the compile)
        say("app icon: " + icon)
    if prebuilt is None:  # (on the phone, whenever they fit; on a PC when asked for)
        prebuilt = TERMUX and not sdk
    if prebuilt and not prebuilt_ok(pkg, label, vulkan):
        if TERMUX and not sdk and not (shutil.which("aapt2") and shutil.which("d8")):
            raise SystemExit("this app (%s, %s) needs the Android tools: the ready-made parts are for %s only.\n"
                             "  Use one of those, or run: pkg install aapt2 apksigner d8 openjdk-17 shaderc" %
                             (pkg, label, " / ".join("--pkg %s" % k for k in PREBUILT_APPS)))
        say("(the ready-made Android parts do not fit this build: made with the Android tools)")
        prebuilt = False
    if prebuilt:
        return build_prebuilt(sdk, out_apk, pkg, embed, keystore, work, icon)
    if TERMUX and not sdk:  # (the tools came with `pkg install`: no SDK folder, no NDK; the platform's android.jar is a download)
        bt = plat = ndk = host = llvm = None
        android_jar = android_jar or os.environ.get("ANDROID_JAR") or os.path.join(ROOT, ".super3dx", "android", "android.jar")
        if not os.path.isfile(android_jar):
            fetch_android_jar(android_jar)
    else:
        bt = os.path.join(sdk, "build-tools", latest(os.path.join(sdk, "build-tools")))
        plat = os.path.join(sdk, "platforms", latest(os.path.join(sdk, "platforms")))
        ndk = os.path.join(sdk, "ndk", latest(os.path.join(sdk, "ndk")))
        host = latest(os.path.join(ndk, "toolchains", "llvm", "prebuilt"))
        llvm = os.path.join(ndk, "toolchains", "llvm", "prebuilt", host, "bin")
        if vkey(os.path.basename(bt)) < [35]:
            raise SystemExit("build-tools %s is too old: zipalign -P needs 35 or newer" % os.path.basename(bt))
        android_jar = os.path.join(plat, "android.jar")
    for f in ("src/phys/phys_rc.c", "src/phys/rc_addr.h", "src/cardb.h"):
        if not os.path.isfile(os.path.join(ROOT, f)):
            raise SystemExit("missing %s: run `python build.py gensrc <your game folder>` first (the generated sources)" % f)
    env = dict(os.environ, JAVA_HOME=jdk, PATH=os.path.join(jdk, "bin") + os.pathsep + os.environ.get("PATH", ""))
    def clang_for(abi):
        c = [tool(llvm, "clang"), "--target=%s%d" % (ABI_TARGET[abi], api)]
        if ndk is None:  # (Termux's sysroot has no GLES2 or EGL headers: the Khronos ones in third_party are looked at last)
            c += ["-idirafter", "third_party/khronos"]
        return c

    shutil.rmtree(os.path.join(work, "apk"), ignore_errors=True)
    shutil.rmtree(os.path.join(work, "classes"), ignore_errors=True)
    for d in ["apk/lib/" + a for a in abis] + ["classes", "obj", "res"]:
        os.makedirs(os.path.join(work, d), exist_ok=True)

    gfx, gfx_libs = [], ["-lEGL", "-lGLESv2"]
    if vulkan:  # the programs' SPIR-V (tools/vkglsl.py) from their sources, by glslangValidator or the NDK's glslc
        spv = os.path.join(work, "vkgl_spv.c")
        glslc = shutil.which("glslc") if ndk is None else os.path.join(ndk, "shader-tools", host, "glslc" + (".exe" if WIN else ""))
        if not shutil.which("glslangValidator") and glslc and os.path.isfile(glslc):
            env["VKGLSL_CC"] = glslc
        newest = max([os.path.getmtime(f) for f in glob.glob(os.path.join(ROOT, "tools", "vkprogs", "*"))] + [os.path.getmtime(os.path.join(ROOT, "tools", "vkglsl.py"))])
        if not os.path.exists(spv) or os.path.getmtime(spv) < newest:
            say("the programs to SPIR-V...")
            run([sys.executable, os.path.join(ROOT, "tools", "vkglsl.py"), "table", os.path.join(ROOT, "tools", "vkprogs"), spv], env=env)
        gfx = ["-DWMMT_VK", "platform/android/vkgl.c", os.path.relpath(spv, ROOT)]
        gfx_libs = ["/system/lib64/libvulkan.so" if ndk is None else "-lvulkan"]  # (Termux's own libvulkan is another loader, with another soname)
    sos = {}
    for abi in abis:
        if len(abis) > 1:
            say("%s:" % abi)
        sos[abi] = compile_native(clang_for(abi), ndk is None, work, gfx, gfx_libs, env, abi, lite)

    say("the Java side...")
    classes = os.path.join(work, "classes")
    run([tool(os.path.join(jdk, "bin"), "javac"), "-source", "8", "-target", "8", "-nowarn", "-classpath", android_jar, "-d", classes,
         "platform/android/java/com/wmmt/port/MainActivity.java"], env=env)
    class_files = [os.path.join(dp, f) for dp, _, fn in os.walk(classes) for f in fn if f.endswith(".class")]
    run([tool(bt, "d8"), "--min-api", str(api), "--lib", android_jar, "--output", os.path.join(work, "apk")] + class_files, env=env)

    # the app's icon: --icon's picture, else data/icon/Icon-76@2x.png, else a plain placeholder (no artwork of anyone's)
    if not icon:
        icon = os.path.join(ROOT, "data", "icon", "Icon-76@2x.png")
        if not os.path.isfile(icon):
            os.makedirs(os.path.dirname(icon), exist_ok=True)
            run([sys.executable, os.path.join(ROOT, "tools", "dev", "placeholder_icon.py"), icon], env=env)
    shutil.rmtree(os.path.join(work, "res"), ignore_errors=True)  # (an earlier build's icons)
    icon_mipmaps(icon, os.path.join(work, "res"))
    res_zip = os.path.join(work, "res.zip")
    run([tool(bt, "aapt2"), "compile", "--dir", os.path.join(work, "res"), "-o", res_zip], env=env)
    manifest = app_manifest(pkg, label, work, lite)
    base = os.path.join(work, "base.apk")
    run([tool(bt, "aapt2"), "link", "-o", base, "-I", android_jar, "--manifest", manifest, "--min-sdk-version", str(api), "--target-sdk-version", "33",
         "--version-code", VERSION_CODE, "--version-name", VERSION_NAME, res_zip], env=env)

    say("packing...")
    with zipfile.ZipFile(base, "a") as z:  # (the library stored, not deflated: it is mapped from the apk as it is, page-aligned by zipalign)
        z.write(os.path.join(work, "apk", "classes.dex"), "classes.dex", zipfile.ZIP_DEFLATED)
        for abi, so in sos.items():
            z.write(so, "lib/%s/libwmmt.so" % abi, zipfile.ZIP_STORED)
        if embed:
            say("putting the game's data inside (%s)..." % embed)
            n = 0
            for full, arc in embed_files(embed):
                z.write(full, arc, zipfile.ZIP_DEFLATED, compresslevel=9 if lite else 1)
                n += 1
                if n % 500 == 0:
                    say("  %d files..." % n)
    size = os.path.getsize(base)
    if size >= 4 * 1024 ** 3 - 1:
        raise SystemExit("the APK would be %.1f GB; Android's signature format allows under 4 GB" % (size / 1024 ** 3))
    aligned = os.path.join(work, "aligned.apk")
    if os.path.exists(aligned):
        os.remove(aligned)
    if bt is None:  # (no zipalign in Termux: apksigner 35 and later page-aligns the libraries itself when it signs)
        shutil.copyfile(base, aligned)
    else:
        # (a scanner or a slow drive can hold the file for a moment: "Unable to open base.apk as zip archive: No error", issue 44; tried again, and then the way Termux does it)
        for attempt in range(3):
            if subprocess.run([tool(bt, "zipalign"), "-f", "-P", "16", "4", base, aligned], cwd=ROOT, env=env).returncode == 0:
                break
            if attempt < 2:
                say("zipalign could not open the file, trying again in a few seconds...")
                time.sleep(4 * (attempt + 1))
        else:
            say("zipalign did not work: apksigner page-aligns the libraries itself when it signs (build-tools 35)")
            shutil.copyfile(base, aligned)
    keystore = keystore or os.path.join(work, "debug.keystore")
    if not os.path.isfile(keystore):
        os.makedirs(os.path.dirname(keystore), exist_ok=True)
        run([tool(os.path.join(jdk, "bin"), "keytool"), "-genkeypair", "-keystore", keystore, "-storepass", STORE_PASS, "-keypass", STORE_PASS, "-alias", "super3dx",
             "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000", "-dname", "CN=Super3DX debug"], env=env)
    os.makedirs(os.path.dirname(os.path.abspath(out_apk)), exist_ok=True)
    run([tool(bt, "apksigner"), "sign", "--v4-signing-enabled", "false", "--ks", keystore, "--ks-pass", "pass:" + STORE_PASS, "--key-pass", "pass:" + STORE_PASS, "--out", out_apk, aligned], env=env)
    say("built %s (%.0f MB)" % (out_apk, os.path.getsize(out_apk) / 1e6))
    return out_apk


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--sdk", default=os.environ.get("ANDROID_HOME"))
    ap.add_argument("--jdk", default=os.environ.get("JAVA_HOME"))
    ap.add_argument("--out", required=True)
    ap.add_argument("--pkg")
    ap.add_argument("--label")
    ap.add_argument("--embed")
    ap.add_argument("--novk", action="store_true")
    ap.add_argument("--lite", action="store_true", help="Super3DX+ Lite: old and slow phones (Android 5+, 32 and 64-bit ARM, OpenGL ES, OpenSL ES)")
    ap.add_argument("--keystore")
    ap.add_argument("--icon", help="a picture for the app's icon (PNG, JPG or WebP; cropped to a square from its middle). Without it: a plain placeholder")
    ap.add_argument("--android-jar", help="Termux only: the Android platform's android.jar (downloaded to .super3dx/android/ when not given)")
    ap.add_argument("--prebuilt", action="store_true", help="use the ready-made parts (platform/android/prebuilt) on a PC too: only the NDK is needed")
    ap.add_argument("--make-prebuilt", action="store_true", help="remake platform/android/prebuilt (a PC with the SDK and a JDK)")
    if "--make-prebuilt" in sys.argv:
        sys.argv.append("--out=-")
    a = ap.parse_args()
    if a.make_prebuilt:
        return make_prebuilt(a.sdk, a.jdk)
    if a.prebuilt:
        return build(a.sdk, a.jdk, a.out, a.pkg, a.label, a.embed, not a.novk, a.keystore, icon=a.icon, prebuilt=True)
    if TERMUX and not a.jdk:
        a.jdk = os.environ.get("JAVA_HOME") or os.path.join(os.environ["PREFIX"], "lib", "jvm", "java-17-openjdk")
    if not a.jdk or (not a.sdk and not TERMUX):
        raise SystemExit("give --sdk (or set ANDROID_HOME) and --jdk (or set JAVA_HOME)")
    build(a.sdk, a.jdk, a.out, a.pkg, a.label, a.embed, not a.novk, a.keystore, android_jar=a.android_jar, icon=a.icon, lite=a.lite)


if __name__ == "__main__":
    main()
