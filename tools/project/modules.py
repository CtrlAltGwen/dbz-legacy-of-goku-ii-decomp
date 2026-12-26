"""Compile src/ with GCC 14.2: C modules added at the end of the ROM, fitted bodies and existing assembly."""
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
CC = "arm-none-eabi-gcc"
ARM7, THUMB, FREESTANDING = "-mcpu=arm7tdmi", "-mthumb", ["-ffreestanding", "-nostdlib", "-Wall", "-Wextra", "-Werror"]
SAFE = ["-fno-strict-aliasing", "-fwrapv"]
ENGINE = re.search(r"^ENGINE\s*=((?:.*\\\n)*.*)", Path("Makefile").read_text(), re.M)[1].replace("\\\n", " ").split()
G = "src/gameplay/"
# name: (address, in the ROM?, entry, options, sources)
MODULES = {
    "runtime": (0x08800000, True, "dma_wait", ["-O2"], ["src/gba/runtime.c", "src/core/scenes.c", G + "player.c",
                G + "movement.c", G + "commands.c", "src/gba/save.c", "-lgcc"]),
    "combat": (0x08910000, True, "dispatch_hit", ["-Os", "-fno-inline", "-fno-strict-aliasing"], [G + "combat.c"]),
    "enemy": (0x08920000, True, "melee_start", ["-Os", *SAFE], [G + "enemy.c"]),
    # projectile only serves to build six fitted bodies. It is not placed.
    "projectile": (0x08930000, False, "ki_fire", ["-Os", *SAFE, "-fno-jump-tables"], [G + "projectile.c"]),
    "special": (0x08940000, True, "enter_46", ["-Os", *SAFE], [G + "special.c"]),
    "batch_init": (0x08950000, True, "init_0802338c", ["-Os"], ["src/core/batch_init.c"]),
    "actor": (0x089C0000, True, "player_message", ["-Os", *SAFE, "-fno-jump-tables"], [G + "actor.c"]),
    "engine": (0x089D0000, True, "0", ["-Os", *SAFE, "-fno-jump-tables", "-Isrc/gameplay"],
               [f"{G}{n}.c" for n in ENGINE]),
}
LOOPS = ["-fno-ivopts", "-fno-reorder-blocks", "-fno-reorder-blocks-and-partition"]
COMPACT = ["-O2", "-fno-schedule-insns2"]
WINDOW = ["-Os", "-fno-crossjumping", "-fno-reorder-blocks", "-fno-strict-aliasing"]
# object name: (source, options, {output file: section})
FITTED = {
    "init_fit": ("src/gba/init_fit.c", ["-O2"], {"init_fit.raw": ".text"}),
    "page_fit": ("src/gba/page_fit.c", COMPACT, {"page_fit.raw": ".text"}),
    "storage_fit": ("src/gba/storage_fit.c", COMPACT + LOOPS, {"storage_fit.raw": ".text"}),
    "technique_fit": (G + "technique_fit.c", COMPACT, {"technique_fit.raw": ".text"}),
    "response_fit": (G + "response_fit.c", COMPACT + LOOPS, {"response_fit.raw": ".text"}),
    "checksum_fit": ("src/gba/checksum_fit.c", COMPACT + LOOPS + ["-fno-if-conversion", "-fno-if-conversion2"],
                     {"checksum_fit.raw": ".text"}),
    "load_fit": ("src/gba/load_fit.c", COMPACT + LOOPS, {"load_fit.raw": ".text"}),
    "text_fit": ("src/gba/text_fit.c", ["-Os", "-fno-ivopts"], {"text_fit.raw": ".text", "widths.raw": ".widths"}),
    "script_fit": ("src/gba/script_fit.c", WINDOW,
                   {"script_fit.raw": ".text", "layout_fit.raw": ".layout", "speech_fit.raw": ".speech"}),
    "window_fit": ("src/gba/window_fit.c", WINDOW,
                   {f"{n}_fit.raw": "." + n for n in ("type", "write", "blit", "fade", "close", "open")}),
}
# Assembly from src/: object: (source, {ROM address: section}). The r_xxxxx sections carry their address.
ASSEMBLY = {
    "start": ("src/gba/start.s", {0xC0: ".reset", 0x7D7750: ".irq"}),
    "scenes": ("src/core/scenes.s", {0x11B34: ".outer", 0x1F744: ".inner"}),
    "copy": ("src/gba/copy.s", {0x1F8C2: ".dma_words", 0x22358: ".block", 0x23134: ".div10"}),
    "text_lines": ("src/gba/text_lines.s", {}),
    "arm_runtime": ("src/gba/arm_runtime.s", None),
    "fast_ram": ("src/gba/fast_ram.s", {}),
    "library_asm": ("src/gba/library.s", None),
    "float_asm": ("src/gba/float.s", None),
}


def run(*command):
    r = subprocess.run([str(c) for c in command], capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(" ".join(map(str, command)) + "\n" + r.stderr)
    return r.stdout


def section(obj, name, to):
    run("arm-none-eabi-objcopy", "-j", name, "-O", "binary", obj, to)


def sections(obj):
    for f in map(str.split, run("arm-none-eabi-objdump", "-h", obj).splitlines()):
        if len(f) > 5 and f[0].isdigit():
            yield f[1], Path(obj).read_bytes()[int(f[5], 16):int(f[5], 16) + int(f[2], 16)]


def assemble():
    """{address: bytes} of the assembly already in src/."""
    chunks = {}
    for name, (source, places) in ASSEMBLY.items():
        run("arm-none-eabi-as", source, "-o", f"build/{name}.o")
        obj = f"build/{name}.o"
        if name == "arm_runtime":  # its routines continue into one another: link them at their addresses
            obj = "build/arm_runtime.elf"
            run("arm-none-eabi-ld", "-e", "0", f"build/{name}.o", "-o", obj,
                *(f"--section-start={n}={0x08000000 + int(n[2:], 16):#x}" for n, d in sections(f"build/{name}.o") if d and n.startswith("r_")))
        content = {n: d for n, d in sections(obj) if d}
        if places is None:
            chunks |= {int(n[2:], 16): d for n, d in content.items() if n.startswith("r_")}
        else:
            chunks |= {a: content[s] for a, s in places.items()}
    # Fast RAM: one slot per routine, from one global symbol to the next.
    content = dict(sections("build/fast_ram.o"))
    starts = [l.split() for l in run("arm-none-eabi-objdump", "-t", "build/fast_ram.o").splitlines() if re.match(r"\S+ g ", l)]
    for s, base in ((".fast_ram", 0x7D6F2C), (".fast_ram_mapped", 0x7D7884)):
        bounds = sorted(int(l[0], 16) for l in starts if l[2] == s) + [len(content[s])]
        chunks |= {base + a: content[s][a:b] for a, b in zip(bounds, bounds[1:])}
    chunks[0x1F744] = chunks[0x1F744][:58]  # end-of-section alignment
    section("build/text_lines.o", ".text", "build/text_lines.bin")
    return chunks


def compile_all():
    """Compile everything src/ provides. Return ({module: (address, bytes, symbols)}, assembly)."""
    b = Path("build")
    b.mkdir(exist_ok=True)
    sources = [p for p in Path("src/").rglob("*") if p.is_file()] + [Path(__file__), *HERE.glob("fit_*.py")]
    stamp = b / "modules.done"
    version = subprocess.run([CC, "-E", "-P", "-xc", "-"], input="__VERSION__", capture_output=True, text=True).stdout
    if '"14.2' not in version:
        raise SystemExit(f"GCC 14.2 is required, found {version.strip()}")
    if not stamp.exists() or stamp.stat().st_mtime < max(p.stat().st_mtime for p in sources):
        for name, (address, _, entry, options, files) in MODULES.items():
            run(CC, ARM7, THUMB, *options, *FREESTANDING, f"-Wl,-Ttext={address:#x},-e,{entry}", *files,
                "-o", b / f"{name}.elf")
            run("arm-none-eabi-objcopy", "-O", "binary", b / f"{name}.elf", b / f"{name}.bin")
        for name, (source, options, outputs) in FITTED.items():
            run(CC, ARM7, THUMB, *options, "-ffreestanding", "-Wall", "-Wextra", "-Werror", "-c", source,
                "-o", b / f"{name}.o")
            for file, s in outputs.items():
                section(b / f"{name}.o", s, b / file)
        run(CC, ARM7, "-marm", "-O2", "-ffreestanding", "-c", "src/gba/modulo_fit.c", "-o", b / "modulo_fit.o")
        section(b / "modulo_fit.o", ".text", b / "modulo_fit.bin")
        run(CC, ARM7, THUMB, "-Os", "-fno-inline", "-ffunction-sections", *FREESTANDING, "-T", "src/gba/eeprom.ld",
            "src/gba/eeprom_fit.c", "-o", b / "eeprom_fit.elf")
        run("arm-none-eabi-objcopy", "-O", "binary", "--pad-to=0x08022160", b / "eeprom_fit.elf", b / "eeprom_fit.bin")
        run(CC, ARM7, THUMB, "-Os", *FREESTANDING, "-Wl,--defsym,state=0x03003890,-Ttext=0x080218ac,-e,next_random",
            G + "random_fit.c", "-o", b / "random_fit.elf")
        section(b / "random_fit.elf", ".text", b / "random_fit.raw")
        for name in ("init", "random", "page", "storage", "technique", "response", "checksum", "load"):
            run(sys.executable, HERE / f"fit_{name}.py")
        stamp.touch()
    modules = {}
    for name, (address, *_) in MODULES.items():
        symbols = {n: int(a, 16) for a, kind, n in map(str.split, run(
            "arm-none-eabi-nm", "--defined-only", b / f"{name}.elf").splitlines()) if kind == "T" and n[0] != "_"}
        modules[name] = address, (b / f"{name}.bin").read_bytes(), symbols
    return modules, assemble()
