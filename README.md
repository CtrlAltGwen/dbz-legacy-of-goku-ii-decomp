# Dragon Ball Z: The Legacy of Goku II

![GBA · ALFP](.github/badges/cart.svg)
![C + ARM/Thumb](.github/badges/code.svg)
![Source only](.github/badges/chip.svg)
[![Noncommercial](.github/badges/heart.svg)](LICENSE)

Build an editable Game Boy Advance project from your own European cartridge
dump. This repository contains the engine in C and ARM/Thumb assembly, Python
extraction tools and build rules. You supply the game data once. After
extraction, you can edit and rebuild the game offline.

## Quick start

Use an unmodified **European ALFP revision 0** dump (8 MiB). The extractor
checks its SHA-256 before writing any files.

```text
a51382a23fbfba425074fc75821ac653b56134648c31ef80a26181e256a54925
```

You need Python 3.10 or later, Pillow, GNU Make, Arm GCC and binutils.
**GCC 14.2 is required.** Some functions must match the size of the original
code, and other compiler versions may produce different sizes. On Debian or
Ubuntu, run the following from the repository root and check the version.
Replace the example path with the path to your dump.

```sh
sudo apt install python3 python3-pil make gcc gcc-arm-none-eabi binutils-arm-none-eabi
arm-none-eabi-gcc --version
python3 tools/extract_project.py /path/to/legacy2.gba
```

Open **`editable/build/rom.gba`** in a GBA emulator. The extractor copies
the engine into `editable/src/`, extracts the resources and removes its
temporary copy of the dump before compiling. The original file stays untouched.
Without any edits, GCC 14.2.1 produces this SHA-256.

```text
07c65039728ebcb0878b6039f1b51de6334252d33180fc7ddeaa5daa5f0e3651
```

## Make your first edit

1. Open `editable/assets/text/dialogues.csv` in a UTF-8 CSV editor.
2. Change a line in the `english` column. Keep identifiers and control codes
   intact.
3. Save the CSV and run the following command from the repository root.

```sh
make -C editable compile
```

Reopen `editable/build/rom.gba` to test the change. The game retains its
English, French, German, Italian and Spanish text.

| What to edit | Where to start |
| --- | --- |
| Dialogue and menus | `editable/assets/text/` |
| Event scripts and enemy behavior | `editable/data/scripts/`, `editable/data/behaviors/` |
| Maps and sprites | `editable/assets/maps/`, `editable/assets/sprites/` |
| Screens, portraits and fonts | `editable/assets/images/` |
| Sound and music | `editable/assets/music/`, `editable/data/music/` |
| Gameplay | `editable/src/` |

See the [editing guide](tools/project/README.md) for formats and limits.
Changes to the repository's top-level `src/` apply to future extractions.
To change an existing project, edit its own copy of `src/`.

**Back up your edits.** Git ignores `editable/` and `editable-backup/`.
The extractor refuses to overwrite an existing folder. To start over safely,
pass `--out /path/to/new-project` and use that path with `make -C`.

## Other tools

| Command | Result |
| --- | --- |
| `make` | Compile engine objects into `build/`. |
| `make clean` | Remove the top-level `build/` folder. |
| `python3 tools/extract_graphics.py /path/to/legacy2.gba` | Export the 7,783 resources of the [graphics index](tools/graphics.csv) into a separate `assets/` directory. |

Only `make -C editable compile` incorporates edits made in `editable/`.

## Reading the sources

- [Scene loop](src/core/scenes.c) dispatches methods through relative offsets.
- [Actors](src/gameplay/actor.c) and [map layers](src/gameplay/map_layers.c)
  handle character updates and tile streaming.
- [GBA runtime](src/gba) contains hardware access, save routines, decompression
  and ARM assembly. [Analysis](src/analysis) contains separate research probes
  excluded from the default build.

## Build status and coverage

The 16 MiB image combines the recompiled engine with extracted resources. It
is not a byte-for-byte copy of the 8 MiB cartridge. Some routines remain in
assembly, including code disassembled from your dump during extraction.

In a local mGBA comparison of 16,200 frames, eight video frames and 13,279
per-frame audio buffers differed from the cartridge. Engine and world traces
matched. This single route does not establish full gameplay or audio
equivalence, and the build was not tested on real hardware.

The research builds covered 132,046 of the 132,132 bytes in the original
Ghidra Thumb inventory (99.93%). The remaining 86 bytes consist of 20 assembly
veneers and three false entries. All identified Thumb function bodies in the
audited inventory have C implementations across the research builds. The full
test harness is outside this repository.

See [GBA Decompilation Tools](https://github.com/CtrlAltGwen/gba-decomp-tools)
for header inspection and binary comparisons.

## Acknowledgments

AI tools provided substantial help with decompilation, code review,
translation and documentation.

## License

You can use, modify and share CtrlAltGwen’s original contributions for
noncommercial purposes under the [PolyForm Noncommercial License 1.0.0](LICENSE).
When sharing a copy, include the license or its URL and retain any required notices.

This license grants no rights to the original game code, ROMs, graphics,
audio, dialogue or trademarks.
