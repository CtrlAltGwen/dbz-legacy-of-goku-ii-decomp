# Dragon Ball Z: The Legacy of Goku II

![GBA · ALFP](.github/badges/cart.svg)
![C + ARM/Thumb](.github/badges/code.svg)
![Source only](.github/badges/chip.svg)
[![Noncommercial](.github/badges/heart.svg)](LICENSE)

C and ARM/Thumb sources for the European Game Boy Advance release
(`ALFP`, revision 0), with a Python tool for extracting graphics from
your own cartridge dump.

## Compile the engine

Use GNU Make and the GNU Arm bare-metal toolchain. The research build used
GCC 14.2. On Debian or Ubuntu, install the packages and run Make from the
repository root.

```sh
sudo apt install make gcc-arm-none-eabi binutils-arm-none-eabi
make
```

The build produces individual object files under `build/`. Run `make clean`
to remove them. This source release contains no cartridge data or linked
game image. Extracting graphics is optional and does not produce a playable ROM.

## Extract graphics

Install Python 3 and Pillow. Pass the path to an unmodified European dump.

```sh
sudo apt install python3-pil
python3 tools/extract_graphics.py /path/to/legacy2.gba
```

The script checks the SHA-256 digest before creating any output.
The expected digest is
`a51382a23fbfba425074fc75821ac653b56134648c31ef80a26181e256a54925`.

The [graphics index](tools/graphics.csv) lists 7,783 resources, including
6,061 sprite blocks, 107 portraits and six fonts. PNG files are grouped
under `assets/` and named by their hexadecimal GBA address. Map pages and
animation tiles are exported as tile sheets. Some sprites use a palette
remapping table. Git ignores the output. Move an existing `assets/` directory
before running the tool again.

## Reading the sources

- [Scene loop](src/core/scenes.c) dispatches methods through relative offsets.
- [Actors](src/gameplay/actor.c) and [map layers](src/gameplay/map_layers.c)
  handle character updates and tile streaming.
- [GBA runtime](src/gba) contains hardware access, save routines, decompression
  and ARM assembly. [Analysis](src/analysis) contains separate research probes
  excluded from the default build.

## Coverage

The research builds covered 132,046 of the 132,132 bytes in the original
Ghidra Thumb inventory (99.93%). The remaining 86 bytes consist of 20 assembly
veneers and three false entries. All identified Thumb function bodies in the
audited inventory have C implementations across the research builds.

The main research build retained 96 assembly routines with separately tested
C equivalents. Its 16,200-frame emulator run differed from the cartridge in
eight video frames and 13,268 audio blocks. Engine and world traces matched
on that route. These measurements refer to the research build. The full
test harness and game data are outside this repository.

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
