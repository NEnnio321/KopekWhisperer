# Installing Kopek Whisperer

Kopek Whisperer is one portable `.exe`. There is no installer, nothing is written to the registry except your light / dark choice, and it needs no admin rights.

## Requirements

- Windows 10 or 11 (64-bit)
- Red Life on Steam, with at least one save

## Install

1. Go to the [Releases](../../releases) page and download `KopekWhisperer.exe` from the latest release.
2. Put it anywhere you like, for example `C:\Tools\KopekWhisperer\`.
3. Double-click it.

**Windows SmartScreen:** the exe is not code-signed, so Windows may say "Windows protected your PC". Click **More info**, then **Run anyway**. If you don't trust a download, build it yourself (see below). The source is in this repo.

## First run

1. Close Red Life. The editor refuses to save while the game is running.
2. Back up your save folder. Copy this whole folder somewhere safe:
   `C:\Users\<you>\AppData\LocalLow\Black Sea Studios\Red Life`
3. In Kopek Whisperer press **Open save...** (it opens that folder), pick `SaveFile.es3`, or drag the file onto the window.
4. Change values, then press **Save** (Ctrl+S).

On every save the editor first copies your file to `SaveFile.es3.editor-backup-<date-time>` in the same folder.

## Restore a backup

Close the game, delete or rename `SaveFile.es3`, copy the `.editor-backup-...` file next to it and rename the copy to `SaveFile.es3`. The game also keeps its own `SaveFile.es3.bac` and `SaveFile.es3.old`.

## Uninstall

Delete the exe. To remove the saved theme choice, delete the registry key `HKEY_CURRENT_USER\Software\Ennio\RedLifeSaveEditor`.

## Build it yourself

You need mingw-w64 (`x86_64-w64-mingw32-g++` and `windres`). On Windows, install it with [MSYS2](https://www.msys2.org/) (`pacman -S mingw-w64-x86_64-gcc`), on Debian / Ubuntu `sudo apt install mingw-w64`.

```sh
git clone https://github.com/NEnnio321/KopekWhisperer.git
cd KopekWhisperer
cp src/secret.example.h src/secret.h      # then put the game's save password in it
./build.sh
```

The password is the game's own constant for `SaveFileCrypt`. It is not stored in this repo on purpose. Without it the build still works, but the editor can't open real saves.

## Troubleshooting

| Problem | What to do |
|---|---|
| "That isn't a Red Life save file" | Pick `SaveFile.es3`, not `.bac`/`.old` from a different version, and make sure the exe was built with the right password. |
| "Red Life is running" when saving | Close the game completely (check Task Manager). |
| Save doesn't load in game | Restore the `.editor-backup-...` file and open an issue with what you changed. |
| Window looks wrong or text overlaps | Open an issue with a screenshot and your Windows version and display scaling. |
