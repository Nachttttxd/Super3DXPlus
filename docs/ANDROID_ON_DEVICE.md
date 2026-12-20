# Building the game on an Android device (Termux)

This builds the game from your own game files **entirely on the phone or handheld**, with no PC, using [Termux](https://termux.dev). One command
does everything: it installs what it needs, finds your game folder, converts the data, builds the app and opens Android's installer.

If you have a PC, `setup.bat` / `./setup.sh` and then `setup-android` (see the README) are quicker.

## What you need

- An Android 9+ device with a 64-bit ARM processor and Vulkan (nearly everything made since 2018).
- About **15 GB free** (the converted data 3 GB, the app 1 GB, the installed app 3 GB, plus your game folder).
- Your own copy of the arcade game: the folder with `main` and `data/` in it, copied anywhere on the device (for example
  `Download/WMMT3DX`). If you have both versions, copy both: the setup can make the English version with the Gemballa cars from the two.
- A charger. The first build takes **about half an hour** on a handheld (10 minutes of it the data); updates take minutes.

## 1. Install Termux

From **F-Droid** or the **GitHub releases page** (https://github.com/termux/termux-app/releases, the `arm64-v8a` file). Not the Google Play
version: it is not the maintained one.

In Android's settings, set Termux's battery use to **Unrestricted** (or "Don't optimize"), so Android does not stop it halfway.

## 2. Run the setup

Open Termux and paste this line:

```sh
curl -fsSL https://raw.githubusercontent.com/smolderyguest/Super3DXPlus/main/setup-termux.sh | bash
```

Tap **Allow** when Termux asks to see your files. Then it:

1. installs Python, the compiler and ffmpeg (no Java and no Android SDK: those parts of the app come ready-made with the code),
2. looks for your game folders and says what it found. With both versions it offers the English version with the Gemballa cars; with one,
   it builds that one (or asks you to point at the other, if you want them combined),
3. converts the data (a progress bar shows how far it is and about how long is left),
4. builds the app, puts it in `Download/Super3DXPlus-Export.apk` (or `-Japan`), and offers to open the installer.

To install: choose **Package installer** if Android asks which app should open it (**not Termux**), allow installing from this source if asked,
then **Install** and **Open**. The first start copies the data: a minute or two.

## Updating

Run the same line again. It updates the code, converts only what changed (usually nothing), and builds the new app, which installs over the
old one and keeps your saves.

## The signing key

The app is signed with a key made on the first build and kept at `Super3DXPlus/signing-key.keystore` in your device's storage. Android only
installs an update over an app signed with the same key, so **keep that file** (the setup uses it again, even after Termux is reinstalled).
An app built on a PC has another key: uninstall it first (back up your saves) before installing one built here, or the other way round.

## Problems

- **The build stops, or Termux closes:** Android stopped it to save battery. See step 1, then run the same line again: finished work is kept.
- **"No game folder found":** the folder must have `main` and a `data` folder inside, on the device's own storage. Type its path when asked
  (Termux sees the storage as `/sdcard`, for example `/sdcard/Download/WMMT3DX`).
- **"its `main` is the Japan version but its `data` folder is the Export version":** the folder mixes two copies. Use one whole copy.
- **"App not installed":** the device has the app signed with another key (for example one built on a PC). See *The signing key*.
- **A package fails to install:** run `pkg update`, then the same line again. If a mirror is down, `termux-change-repo` picks another.
- Anything else: open an issue with the log the setup names (`build/logs/termux-....txt` in `~/Super3DXPlus`).

## By hand

The setup runs these, which also work on their own:

```sh
cd ~/Super3DXPlus
python build.py data "/sdcard/Download/WMMT3DX"          # the data (SUPER3DX_GEMBALLA=<Japan folder> for the Gemballa cars on Export)
python platform/android/build_apk.py --out /sdcard/Download/Super3DXPlus-Export.apk --pkg com.wmmt.port.export \
  --embed data --keystore .super3dx/android/debug.keystore
```

`build_apk.py` uses the ready-made parts in `platform/android/prebuilt` (the Java side, the resources, the Vulkan programs) for the two usual apps
(`--pkg com.wmmt.port.export` and `com.wmmt.port`). Another `--pkg` or `--label` needs the Android tools:
`pkg install aapt2 apksigner d8 openjdk-17 shaderc`. On a PC, `python platform/android/build_apk.py --make-prebuilt` remakes those parts
after a change to the Java code, the manifest, the Vulkan programs or the version.
