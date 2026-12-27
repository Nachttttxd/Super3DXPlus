# Android setup (no PC needed)

This builds the game on your phone or handheld, from your own copy of the game. Have a PC? The PC setup is quicker: see the README.

## Before you start

- An Android 9 or newer device, about **15 GB free**, and a **charger**.
- The game's files (it should be a folder with `main` and `data` inside) copied onto the device, for example into `Download`.
  Have both the Japan and Export versions? Copy both.

## Step 1: Get Termux

Download Termux from [F-Droid](https://f-droid.org/packages/com.termux/) or [GitHub](https://github.com/termux/termux-app/releases)
(the `arm64-v8a` file). **Not from Google Play.**

Then, in Android's settings, set Termux's battery use to **Unrestricted**, so it doesn't stop halfway.

## Step 2: Run the setup

Open Termux, paste this line, and press Enter:

```sh
curl -fsSL https://raw.githubusercontent.com/smolderyguest/Super3DXPlus/main/setup-termux.sh | bash
```

- Tap **Allow** when it asks to see your files.
- Answer its questions. It finds your game folder by itself.
- Leave it plugged in. The first time takes about half an hour.

## Step 3: Install the app

When it's done, it opens the installer. If Android asks which app to use, pick **Package installer** (not Termux). Then tap **Install**, then **Open**.

The first start takes a minute or two.

## Updating

Run the same line again. Your saves are kept.

- **Keep your game folder on the device.** Every update starts from it (it is checked, and some data is made again from it).
  Deleted it? Copy it back before you update.
- **"could not update the code":** the setup carries on with the old code, so nothing gets updated. Check your connection and run
  the line again. If it still happens, delete the `Super3DXPlus` folder in Termux (`rm -rf ~/Super3DXPlus`) and run the line again.
  This is the copy inside Termux, not the one on your device's storage.

## Japan version to English

You need an Export copy of the game too. Copy it onto the device, run the setup again, and install the new app.
The English app is separate from the Japan one, so move your save across: in the Japan app, **GAMEPLAY > SAVE DATA > export**;
in the English app, **GAMEPLAY > SAVE DATA > import**.

## Something went wrong?

- **It stopped, or Termux closed:** Termux's battery use isn't Unrestricted (step 1). Fix that and run the line again. It carries on where it stopped.
- **"No game folder found":** type the folder's path when it asks, for example `/sdcard/Download/WMMT3DX`.
  The folder must have `main` and `data` inside.
- **"App not installed":** you have a copy of the app that was built on a PC. Export your save, uninstall that app, then install this one.
- **Don't delete the `Super3DXPlus` folder** on your device's storage: it holds the key that lets updates install over your app.
- Anything else: [open an issue](https://github.com/smolderyguest/Super3DXPlus/issues) and attach the log. The setup tells you where it is.
