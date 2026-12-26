# Editable ALFP project

Run `make compile` here to build `build/rom.gba` from these files. You need
GNU Make, arm-none-eabi GCC 14.2 and binutils, Python 3 and Pillow. No
cartridge is needed after extraction. Keep a backup of this folder before
editing.

| Edit | Location |
| --- | --- |
| Dialogue | `assets/text/dialogues.csv` |
| Menus, items, journal, character database and credits | `assets/text/*.csv` |
| Event scripts | `data/scripts/*.txt` |
| Enemy behavior | `data/behaviors/` |
| Room layouts (Tiled) and tiles | `assets/maps/layouts/*.tmx`, `assets/maps/` |
| Room contents | `data/maps/room_*.json` |
| Characters and effects | `assets/sprites/`, `data/sprites/` |
| Screens, portraits, icons and fonts | `assets/images/`, `data/images/` |
| Songs | `data/music/songs/*.txt` |
| Instruments and sound effects | `assets/music/` |
| Game logic | `src/` |

## Text

Keep identifiers, language columns and quoting intact, and save as UTF-8.
In dialogue, `\n` starts a new line, `\v` starts a new page and `{XX}` is a raw
byte. Characters must exist in Windows-1252. Longer dialogue moves to free
ROM space automatically.

## Graphics, maps and sound

- Keep image dimensions. Keep PNG files indexed.
- Keep Tiled layers in CSV format.
- Region maps are described in both `assets/maps` and `assets/images`, with
  their data folders. Edit both the same way or the build stops.
- Folders named `previews` are for viewing only.
- Interface images must still fit their original space once compressed.

## Code

The `method` column of `data/code/placement.csv` tells how each function is
installed. Functions marked `jump` or `jump_r3` can grow. Those marked `body`,
`fitted` or `assembly` occupy the original function's space, so a change that
no longer fits stops the build with an error.

Adding commands to a script can move its command table while maps and code
still point to the original address. Changing existing commands is safer.
