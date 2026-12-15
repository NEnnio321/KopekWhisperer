# Contributing

Thanks for helping. This is a small one-person project, so keep changes focused.

## Ways to help

- **Bug reports:** open an issue. Include your game version, what you changed, and what happened. Never attach your whole save without checking it for anything personal.
- **Save keys:** know what a value in the save really does (needs direction, a part's maximum bolt stage, brake fluid)? Open an issue or a PR with the key name and how you checked it.
- **Code:** C++17, Win32 and GDI+. `core.h` (save parsing and editing) has no Windows code, so it can be tested on Linux. UI is in `main.cpp`.

## Build

See [INSTALL.md](INSTALL.md#build-it-yourself). You need your own `src/secret.h`, which is gitignored. Do not commit it, and do not paste the password into issues, PRs or commits.

## Pull requests

1. Fork, branch from `main`, keep one change per PR.
2. Build with the command in `build.sh` and test on a **copy** of a save.
3. Don't add game files, game assets, or anyone's save to the repo.
4. Describe what changed and how you tested it.

## Ground rules

- Single-player saves only. No features meant for online play or for getting around the game's checks.
- Keep the editor safe: backups before writing, verify after encrypting, refuse while the game runs.
- By contributing you agree your work is released under the MIT license.
