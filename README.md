# Super3DX+

Play *Wangan Midnight Maximum Tune 3DX+* natively on PC, Android, macOS and Raspberry Pi, with controllers, wheels and touch controls. It has online functionality, built-in garage and save data, unlocked framerates, and more.

You build it yourself from **your own copy of the game** (Japan or Export) in one step. The original game data is **not** included.

[Discord](https://discord.com/invite/khk4RWWpEj) · [Showcase video](https://www.youtube.com/watch?v=WwAjkctDoF4) · [Changelog](CHANGELOG.md)

## Install

| You have | Do this |
|---|---|
| Windows PC | At the top of this page, click the green **Code** button, then **Download ZIP**, unzip the folder somewhere, and double-click **`setup.bat`** |
| Android device, no PC | Download Termux and run one command: [Android setup guide](docs/ANDROID_ON_DEVICE.md) |
| Android device and a PC | Run the PC setup, then `setup-android.bat` |
| Linux or a Mac | Run `./setup.sh` in the project folder |
| Raspberry Pi | Run the PC setup, then `setup-pi.bat` ([Pi guide](docs/PI.md)) |

The setup asks for your game folder (it should be one that has `main` and `data` inside), works out which version it is, and builds the game for you. 
A first build takes around 5 to 20 minutes on a PC. Full guide, updating and fixes: [Setting up](docs/SETUP.md).

## Questions

**Where do I download the game?** You don't. This project contains none of the actual game data. You need your own legally obtained copy of 3DX+ (Japan or
Export). Any ready-made APK or EXE you find is an unauthorised copy and not from this project.

**Which version do I use? (Japan or Export)** Choose either one first. The setup offers to include the other, and builds the combined version (English text with Gemballa cars) if you would like.

**I built the Japan version. Can I switch to English?** Yes, but you need an Export copy of the game too: the English text and menus come from
its files. Run the setup again with it; it offers to copy your saves over.

**Can I play it with a wheel?** Yes, with FFB and everything. Logitech (RS50, G29, G920, DFGT), Thrustmaster T300RS, Fanatec ClubSport DD+ and Moza R5 / R12 are known to work,
with force feedback. [Controls](docs/INPUT.md)

**How do I play online?** VERSUS BATTLE has LAN, DIRECT CONNECT (a room code) and SERVER BROWSER. The online services are off until you turn them
on. With them on, no port forwarding is needed, and ghost battles and time attack rankings go online too. [Versus](docs/VERSUS.md) ·
[Ghost battles](docs/GHOST.md)

**How do I update?** Just run the setup again. Most updates take a few minutes and never touch your saves.

**Can I import my card data from TeknoParrot?** Yes! You can import YACardEmu save data using `card-import.bat` or `card-import.sh` once your game is built.

**Something broke!** Open an [issue](https://github.com/smolderyguest/Super3DXPlus/issues) and attach the log: `log.txt` in the game's save folder
(after a crash, `log-prev.txt`), or the setup's in `build/logs/`.

## Legal Disclosure

No content from the game is in this repository, and nothing generated from it: only MIT-licensed tools that convert your own copy.
*Wangan Midnight Maximum Tune* is a trademark of Bandai Namco Entertainment Inc. This is an unofficial, non-commercial fan project, not affiliated
with them.

## Credits

By [smolderyguest](https://github.com/smolderyguest),

building on Re3DX+ by [Allannn-sudo](https://github.com/Allannn-sudo).

Raspberry Pi composite output: [libretro/Lakka-LibreELEC](https://github.com/libretro/Lakka-LibreELEC).

MIT licence: `LICENSE`, `NOTICE.md`. 

For developers: [Architecture](docs/ARCHITECTURE.md) · [Building by hand](docs/BUILDING.md) · [Testing](docs/TESTING.md)
