<p align="center"><img src="docs/banner.png" alt="Kopek Whisperer" width="100%"></p>

# Kopek Whisperer

A save editor for **Red Life** (Black Sea Studios, early access). Open your `SaveFile.es3`, change anything, save it back. Think MSCEditor, but for Red Life.

One small Windows app. No install, no admin rights, no mods needed. Clean Windows 10 style with a light and a dark theme.

> Unofficial fan tool. Not affiliated with or endorsed by Black Sea Studios. Use it on your own single-player save only.

## Features

- **Quick edit**: name, money, day, time of day, days in jail, position, hunger / thirst / bladder / stress / fatigue / dirtiness / hangover / drunk, keys, and fuel for every car.
- **All values**: every one of the ~29,000 values in the save, with search by name or type, a "changed only" filter, edit and undo.
- **Car report**: every part of the Kopek (and RIVA) with bolts tight / total, condition and installed state. Fix loose bolts, loosen all bolts, repair all parts, or edit one part's bolt stages and condition. Also fuel, odometer, pistons and gasket.
- **Fluids and leaks**: oil, coolant and clutch fluid levels and purity, wrong fuel, caps, oil filter, tyre leak / pressure / ruined, and a leak-source check for the parts that can leak. Buttons for *Fill all fluids* and *Fix all leaks*.
- **Dark mode** with a smooth fade, animated buttons and tabs.

## Screenshots

![Fluids and leaks](docs/fluids-and-leaks.png)
![Car report](docs/car-report.png)

## Install

Download `KopekWhisperer.exe` from the [Releases](../../releases) page and run it. Full steps, SmartScreen note and restoring a backup are in [INSTALL.md](INSTALL.md).

## Use

1. Close Red Life.
2. Run `KopekWhisperer.exe` and press **Open save...** (it starts in `%LOCALAPPDATA%Low\Black Sea Studios\Red Life`), or drag `SaveFile.es3` onto the window.
3. Edit things. Changed values are highlighted.
4. Press **Save** (Ctrl+S).

## Safety

- It refuses to save while `Red Life.exe` is running.
- Before writing, it copies your save to `SaveFile.es3.editor-backup-<date-time>`.
- It checks its own output: the new file is decrypted and parsed again before it replaces your save.
- Values you didn't touch are kept byte for byte.
- Keep your own copy of the whole save folder as well. Editing a save can break it.

## Good to know

- Oil and coolant **leaks are not stored** in the save. The game works them out while it runs, from loose bolts, worn gasket / hoses / radiator and the filter and caps. *Fix all leaks* repairs those parts. Only tyre leaks are a stored value.
- Part state is read from the save: a part with all bolts at 0 counts as removed (it lies in the world). Bolt maximums (5, or 20 for head gasket, fan belt, clutch disc and rear spring) are inferred from the save, not from game tables.
- The needs values (hunger and so on) are raw numbers. Which end is "good" isn't verified, so change one and check in game.
- Brake fluid isn't a plain value in the save, so it isn't listed.
- The editor was written against the current early-access build. A game update can change the save, so keep backups.

## How it works

`SaveFile.es3` is the game's own Easy Save 3 file: AES-128-CBC, the IV is the first 16 bytes of the file, the key comes from PBKDF2-SHA1 (100 rounds, salt = IV) over the game's save password. The plaintext is tab-indented JSON of `"key": {"__type": T, "value": V}` entries. Kopek Whisperer parses it into a flat list of values, remembers the byte range of each one, and only rewrites the ones you change.

## Building

C++17, Win32, GDI+ and Windows CNG (bcrypt). No other dependencies.

1. Copy `src/secret.example.h` to `src/secret.h` and put the game's save password in it. The password is the game's own constant and is not included in this repo.
2. Run `./build.sh` with mingw-w64 installed (`x86_64-w64-mingw32-g++`), or run the same commands in MSYS2 on Windows. This produces `KopekWhisperer.exe`.

## Contributing

Bug reports and save-key findings are welcome, see [CONTRIBUTING.md](CONTRIBUTING.md). Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## License

MIT, see [LICENSE](LICENSE).
