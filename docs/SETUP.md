# Setting up Super3DX+

Everything a player needs to build and update the game. The manual steps and every build command are in [BUILDING.md](BUILDING.md).

## What you need

- **Your own copy of 3DX+**, the Japan or the Export (English) version: a folder with a file called `main` and a folder called `data`
  inside. [BUILDS.md](BUILDS.md) lists the versions known to work. Nothing from the game is included in this project or downloaded by it.
- About **15 GB** of free disk space and an internet connection for the first run (the setup downloads its compiler and libraries).
- **5 to 20 minutes** on a PC for a first build. Updates usually take a few minutes.

**Both versions?** Choose either one first. The setup recognises it and offers the other:

- Japan first: give it your Export copy too and it builds the **English version with the Gemballa cars**.
- Export first: give it your Japan copy too to **add the three Gemballa cars** (and the story's Gemballa rivals) to the English version.

If the other copy sits next to the first one, the setup finds it by itself and only asks yes or no.

## Windows

1. Click the green **Code** button on the GitHub page, then **Download ZIP**, and unzip it somewhere with a short path, such as `C:\Super3DXPlus`
   (not inside Program Files).
2. Double-click **`setup.bat`**.
3. Answer its questions. It offers to install Python and ffmpeg if you don't have them, asks for your game folder, then builds with a progress bar.
4. When it is done it tells you where the game is: open that folder and double-click **`super3dx.exe`**.

## Linux and macOS

Open a terminal in the project folder and run `./setup.sh`. It installs its Python packages by itself. If a compiler or SDL2 is missing it prints
the one command to run (`sudo apt install ...`; on macOS `brew install sdl2 ffmpeg`).

## Android

- **With a PC:** after the setup above, run **`setup-android.bat`** (or `./setup-android.sh`). It builds one app with the game inside and installs it
  on a phone connected by USB.
- **Without a PC:** one command in Termux builds it on the device itself: [ANDROID_ON_DEVICE.md](ANDROID_ON_DEVICE.md).

The app's icon is a plain placeholder. For your own, put a picture named `android-icon.png` (or `.jpg` / `.webp`) next to `setup-android.bat` before
running it. A square picture works best; anything else is cropped from its middle.

## Raspberry Pi

After the setup above, run **`setup-pi.bat`** (or `./setup-pi.sh`). It builds the game for the Pi and installs it over your network.
Composite video, audio and the card are explained in [PI.md](PI.md).

## Updating

1. Run **`setup.bat`** (or `./setup.sh`) again. It checks GitHub first and offers the new version. Your game folders (`Super3DXPlus-Export`,
   `Super3DXPlus-JP`), your saves and the downloaded tools (`.super3dx`) are never touched.
2. It remembers your last game folder and says what it will do:
   - **Most updates** rebuild only the game program, in a few minutes. Your converted data and saves stay as they are.
   - **When the data converters changed** (the changelog says so) it converts the data again and copies your saves into the new build.
3. For the Pi or Android, run `setup-pi` / `setup-android` again afterwards. Installing the new Android app over the old one keeps your saves, as long
   as you keep the signing key in `.super3dx/android/debug.keystore`.

`python build.py wizard --full` forces a complete rebuild.

## If something goes wrong

The setup stops with a plain explanation of what probably happened and what to do, and keeps a full log in `build/logs/setup-<date>.txt`.
If you are stuck, [open an issue](https://github.com/smolderyguest/Super3DXPlus/issues) and attach that file.

Common problems and their fixes are in [BUILDING.md](BUILDING.md#if-something-goes-wrong).

## The game's own log

The game writes `log.txt` in its save folder every time it runs, and keeps the previous one as `log-prev.txt` (send that one after a crash and a
restart). On a PC, OPEN LOG FOLDER in the network options opens that folder. On Android it is
`Android/data/com.wmmt.port.export/files/wmmt/log.txt` in the device's storage (`com.wmmt.port` for the Japan app).
