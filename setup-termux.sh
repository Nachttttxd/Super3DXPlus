#!/data/data/com.termux/files/usr/bin/bash
# Super3DX+ built on the phone itself, in Termux: from your game files to the app, with no PC (docs/ANDROID_ON_DEVICE.md).
# Paste this one line into Termux:
#
#     curl -fsSL https://raw.githubusercontent.com/smolderyguest/Super3DXPlus/main/setup-termux.sh | bash
#
# (or, in a copy of the code: bash setup-termux.sh). Run it again after an update: it redoes only what changed.
set -e
REPO=https://github.com/smolderyguest/Super3DXPlus
DIR="$HOME/Super3DXPlus"

case "$PREFIX" in
  */com.termux/*) ;;
  *) echo "This is for Termux on an Android phone or handheld. On a PC run setup.bat (Windows) or ./setup.sh."; exit 1 ;;
esac

echo
echo "== Super3DX+ for Android, built on this device =="
echo "Keep the device plugged in. The first time takes about half an hour on a handheld, most of it with nothing to do."
echo

termux-wake-lock 2>/dev/null || true   # (Android leaves the processor running while Termux works)

if [ ! -d "$HOME/storage/shared" ] && ! ls /sdcard/ >/dev/null 2>&1; then
  echo "Termux needs to see your files (the game folder, and where the app is put). Tap ALLOW on the question that comes up."
  termux-setup-storage || true
  for i in 1 2 3 4 5 6 7 8 9 10; do ls /sdcard/ >/dev/null 2>&1 && break; sleep 2; done
fi

# the packages (each on its own: one that fails does not stop the others). No Java, Android SDK or shader compiler: the parts of the app
# that need them come ready-made with the code.
need=""
for p in python python-numpy python-pillow python-cryptography ffmpeg clang git vulkan-headers; do  # (vulkan-headers: the app's Vulkan renderer is compiled here)
  dpkg -s "$p" >/dev/null 2>&1 || need="$need $p"
done
works() { python -c "import numpy, PIL.Image, cryptography.hazmat.primitives.hashes" 2>/dev/null; }
if [ -n "$need" ] || ! works; then
  [ -n "$need" ] && echo "Installing:$need"
  # Termux first brought fully up to date: a package installed into an older Termux can need a newer library than the one there (the
  # signing library's "libssl.so.4 not found"). (--force-confnew: an update never stops to ask about a changed config file)
  echo "Bringing Termux's packages up to date first (a few minutes the first time)"
  pkg update -y -o Dpkg::Options::=--force-confnew || apt update
  for try in 1 2 3; do  # (a download cut off part way leaves a half-updated Termux: tried again)
    pkg upgrade -y -o Dpkg::Options::=--force-confnew && break
    echo "!! the update did not finish (the connection?): trying again"; sleep 5
  done
  works || need="$need openssl python-cryptography python-numpy python-pillow"  # (installed again over a broken one)
  for p in $need; do
    pkg install -y -o Dpkg::Options::=--force-confnew "$p" || echo "!! could not install $p (see above)"
  done
  works || echo "!! Python's numpy, Pillow or cryptography does not load (above). Check the connection, then run this again."
fi
# Termux's Python names its platform "android", and Unicorn then loads libunicorn.so, where the one it compiles here is libunicorn.so.2: linked
unicorn_link() {
  python -c 'import importlib.util as u, os
s = u.find_spec("unicorn")
d = os.path.join(list(s.submodule_search_locations)[0], "lib") if s and s.submodule_search_locations else ""
if d and os.path.isfile(os.path.join(d, "libunicorn.so.2")) and not os.path.exists(os.path.join(d, "libunicorn.so")):
    os.symlink("libunicorn.so.2", os.path.join(d, "libunicorn.so"))' 2>/dev/null || true
}
unicorn_link
if ! python -c "import capstone, unicorn" 2>/dev/null; then
  echo "Installing capstone and unicorn (they are compiled here: about 10 minutes, once)"
  for p in cmake make binutils; do dpkg -s "$p" >/dev/null 2>&1 || pkg install -y "$p" || true; done
  pip install capstone unicorn
  unicorn_link
  python -c "import capstone, unicorn" || echo "!! capstone or unicorn does not load (above). Check the connection, then run this again."
fi

# the code: this copy when run from one, else ~/Super3DXPlus (downloaded, or brought up to date)
here="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" 2>/dev/null && pwd || true)"
if [ -n "$here" ] && [ -f "$here/build.py" ] && [ -f "$here/tools/setup_termux.py" ]; then
  DIR="$here"
elif [ -d "$DIR/.git" ]; then
  echo "Updating the code in $DIR"
  git -C "$DIR" pull --ff-only || echo "!! could not update the code (carrying on with the copy there)"
else
  echo "Downloading the code to $DIR"
  git clone --depth 1 "$REPO" "$DIR"
fi
cd "$DIR"
# (a pipe gave this script its input: the questions below are read from the keyboard)
exec python tools/setup_termux.py "$@" </dev/tty
