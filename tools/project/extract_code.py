"""Extract the code zone: write data/code/*.s from the cartridge and placement.csv."""
from collections import defaultdict
from pathlib import Path
from struct import unpack_from

from code import D, FAST, FAST_END, FILES, END, RAM, ROM, read, placement
from disassembler import Trace, Listing, quote

MACROS = """@ Assembled by tools/code.py. "module.name" symbols come from the compiled C modules (build/modules.inc).
.syntax unified
.cpu arm7tdmi

@ Jump to C: four free registers, except r3 when it carries an argument.
.macro jump_c target
    .thumb
    ldr r3, 9f
    bx r3
    .balign 4
9:  .word \\target + 1
.endm
.macro jump_c_r3 target
    .thumb
    push {r3}
    ldr r3, 9f
    mov ip, r3
    pop {r3}
    bx ip
    .balign 4
9:  .word \\target + 1
.endm
@ Place of a compiled body, put there by tools/code.py without a jump.
.macro body_c name, size
    .space \\size
.endm
@ Entry of a constructor table: distance from the entry itself.
.macro relative target
9:  .word \\target + 1 - (9b - cartridge) - 0x08000000
.endm

.include "build/modules.inc"
.include "data/code/externals.inc"
"""


def placed():
    """{position: (size, lines)} of what src/ provides, for the ROM and for the fast RAM."""
    rom, ram = {}, {}
    jumps = {}
    for a, n, method, module, name in placement():
        if method in ("jump", "jump_r3"):
            jumps[name] = a
    for a, n, method, module, name in placement():
        if method == "jump":
            x = [f"jump_c {module}.{name}"]
        elif method == "jump_r3":
            x = [f"jump_c_r3 {module}.{name}"]
        elif method == "table":
            x = [f"relative {module}.{name}"]
        elif method == "relay":
            x = [("b", jumps[name])]
        else:
            x = [f"body_c {module}.{name}, {n}"]
        if a >= FAST:
            ram[a - FAST] = n, x
        else:
            rom[a] = n, x
    return rom, ram


def header(rom):
    code = rom[0xAC:0xB0].decode()
    title = rom[0xA0:0xAC].decode().rstrip("\0")
    return {4: (156, '.incbin "data/code/logo.bin"'),
            0xA0: (12, f'.ascii "{title}"' + "\n.byte 0" * (12 - len(title))),
            0xAC: (4, f'.ascii "{code}"  @ game code'), 0xB0: (2, f'.ascii "{rom[0xB0:0xB2].decode()}"  @ publisher'),
            0xB2: (14, f".byte {rom[0xB2]:#x}, " + ", ".join(str(x) for x in rom[0xB3:0xBC])
                   + f", {rom[0xBC]}, 0, 0, 0  @ version; the checksum (0xBD) is computed")}


def tables(rom, p, starts):
    """Method tables: distances from the start of the table, and ARM relays of the secondary tables."""
    lines, a, table = {}, 0x23BD0, 0
    needed = []
    while a < 0x264D4:
        if a in starts:
            table = a
        v = p.w(a)
        if v == 4 and p.w(a + 4) == 0xE59FC008:  # table with a single method, followed by its relay
            lines[a] = 4, ("relay", a + 4, a)
            c = p.w(a + 20)
            needed.append(a + 20 + (c - (1 << 32) if c >> 31 else c) & ~1)
            lines[a + 4] = 20, None
            a += 24
            continue
        c = table + (v - (1 << 32) if v >> 31 else v)
        if c & 1 and 0x158 <= c < END:
            lines[a] = 4, ("method", c - 1, table)
            needed.append(c - 1)
        a += 4
    return lines, needed


def constants(rom, label, externals):
    """data/code/constants.s: constants read by the C code outside the code zone, from constants.csv."""
    lines, end, names, functions = [], None, set(), []
    ranks = read("constants.csv")
    starts = {int(r["address"], 16) for r in ranks}
    for r in ranks:
        a, n, shape = int(r["address"], 16), int(r["bytes"]), r["shape"]
        if a != end:
            lines += ["", f'.section .c_{a:08x}, "a"']
        end, i = a + n, a - ROM
        note = "; ".join(x for x in (r["note"], r["readers"] and "read by " + r["readers"].replace(" ", ", ")) if x)
        lines += [f"D_{a:08x}:" + (f"  @ {note}" if note else "")]
        names.add(a)
        kind, per = shape[0], int(shape[1:] or 0)

        def word(j):
            v, = unpack_from("<I", rom, j)
            if ROM + 0xC0 <= v < ROM + END:
                return label(v - ROM - (v & 1)) + (" + 1" if v & 1 else "")
            if ROM + END <= v < ROM + 0x7D7DA8:
                if v not in starts:
                    externals.add(v)
                return f"D_{v:08x}"
            return str(v - (1 << 32)) if v >> 31 else hex(v) if v >> 25 else str(v)
        if kind == "Z":
            if any(rom[i:i + n]):
                raise SystemExit(f"{a:08x} is not zero")
            lines.append(f"    .space {n}")
        elif kind == "S":
            lines += [f"    .ascii {quote(rom[j:j + per])}" for j in range(i, i + n, per)]
        elif kind == "T":
            lines.append(f"    .asciz {quote(rom[i:i + n - 1])}")
        elif kind == "E":
            data, pages, pending, bits = unpack_from("<IHHI", rom, i)
            lines += [f"    .word {data}", f"    .hword {pages}, {pending:#x}", f"    .word {bits}"]
        elif kind == "A":
            lines += [f"    .byte {', '.join(map(str, rom[i:i + 4]))}", f"    .word {word(i + 4)}"]
        else:
            per = per or {"P": 2, "R": 4}[kind]
            size = {"B": 1, "H": 2}.get(kind, 4)
            one = word if size == 4 else lambda j: str(int.from_bytes(rom[j:j + size], "little")) if kind == "B" \
                else hex(int.from_bytes(rom[j:j + 2], "little"))
            directive = {1: ".byte", 2: ".hword", 4: ".word"}[size]
            for j in range(i, i + n, size * per):
                lines.append(f"    {directive} " + ", ".join(one(k) for k in range(j, min(j + size * per, i + n), size)))
    return "@ Constants read by the code, outside the code zone. Pairs: x, y; rectangles: x, y, width, height.\n" \
        + "\n".join(lines) + "\n", names


def trace_rom(rom):
    rom_names, ram_names, roots, ram_roots = {}, {}, [], []
    for r in read("names.csv"):
        a = int(r["address"], 16)
        zone, entries, b = (rom_names, roots, a - ROM) if a >= ROM else (ram_names, ram_roots, a - RAM)
        entries.append((b, int(r["mode"] == "arm")))
        if r["name"]:
            zone[b] = r["name"]
    # "bx pc" relays of the library, which nothing else announces.
    roots += [(a, 0) for a in range(0x158, END, 4) if rom[a:a + 2] == b"\x78\x47" and rom[a + 2:a + 4] in (b"\0\0", b"\xc0\x46")]
    p = Trace(rom, END).follow(roots)
    # Each method table is named by a constant in the code.
    starts = {p.w(m) - ROM for m in p.words if m < END and 0x23BD0 <= p.w(m) - ROM < 0x264D4}
    lines, needed = tables(rom, p, starts)
    p.follow([(c, 0) for c in needed])
    return p, lines, rom_names, ram_names, ram_roots


def write(rom):
    D.mkdir(parents=True, exist_ok=True)
    p, lines, rom_names, ram_names, ram_roots = trace_rom(rom)
    fast = Trace(rom[FAST:FAST + FAST_END], FAST_END, RAM).follow(ram_roots)
    rom_placed, ram_placed = placed()
    for a, _, method, module, name in placement():
        zone, b = (ram_names, a - FAST) if a >= FAST else (rom_names, a)
        zone.setdefault(b, name if method == "assembly" else f"{name}_{a:05x}")
    externals = set()

    def value(text, v, a):
        if v == ROM or ROM + 0xC0 <= v < ROM + END:
            b = v - ROM
            if v & 1 and b - 1 in p.thumb:
                return rom_text.label(b - 1) + " + 1"
            return rom_text.label(b)
        if RAM <= v < RAM + FAST_END:
            return ram_text.label(v - RAM)
        if v == ROM + FAST:
            return "fast_ram_rom"
        if ROM + END <= v < ROM + 0x800000 and (v < ROM + 0x7D7DA8):
            externals.add(v)
            return f"D_{v:08x}"
        return str(v) if v < 10 else hex(v)

    forced = header(rom)
    rom_text = Listing(p, rom_names, rom_placed, "L", value, forced)
    # 8 × 8 pixel dots and interrupt vectors, at the end of the fast RAM.
    tiles = {0xC1C + i: (8, ".byte " + ", ".join(str(x) for x in fast.d[0xC1C + i:0xC24 + i])) for i in range(0, 512, 8)}
    ram_text = Listing(fast, ram_names, ram_placed, "R_", value, tiles)
    for a, (n, what) in lines.items():
        if a in rom_placed:
            continue
        if what:
            kind, c, table = what
            forced[a] = 4, f".word {rom_text.label(c)}{' + 1' if kind == 'method' else ''} - {rom_text.label(table)}"
    for a in range(0x23B40, 0x23B4C, 4):  # three constructors outside the startup table
        v = p.w(a)
        forced[a] = 4, f"relative {rom_text.label(a + (v - (1 << 32)) - 1)}"
    for a, (n, x) in rom_placed.items():
        if isinstance(x[0], tuple):
            rom_placed[a] = n, ["b " + rom_text.label(x[0][1])]
    constants_text, inside = constants(rom, rom_text.label, externals)
    (D / "constants.s").write_text(constants_text)
    for _ in range(3):
        rom_lines, ram_lines = rom_text.render(), ram_text.render()
    (D / "logo.bin").write_bytes(rom[4:0xA0])
    files = defaultdict(list)
    bounds = [a for a, _, _ in FILES] + [END]
    for a, line in rom_lines:
        i = max(k for k, b in enumerate(bounds[:-1]) if b <= a)
        files[i].append(line)
    main_lines = [MACROS, ".text", ".org 0"]
    for i, (a, name, title) in enumerate(FILES):
        (D / f"{name}.s").write_text(f"@ {title}: {ROM + a:08x} to {ROM + bounds[i + 1]:08x}.\n" + "\n".join(files[i]) + "\n")
        main_lines += [f'.include "data/code/{name}.s"']
    (D / "fast_ram.s").write_text(f"@ Fast RAM: copied at startup from {ROM + FAST:08x} to {RAM:08x}.\n"
                                  + "\n".join(x for _, x in ram_lines) + "\n")
    main_lines += ['', '.section .fast_ram_code, "ax"', '.include "data/code/fast_ram.s"', '.include "data/code/constants.s"', ""]
    (D / "code.s").write_text("\n".join(main_lines))
    (D / "externals.inc").write_text(
        "@ Addresses of data from the other families used by the code.\n"
        f".set fast_ram_rom, {ROM + FAST:#010x}\n" + "".join(f".set D_{v:08x}, {v:#010x}\n" for v in sorted(externals - inside)))
    # Rank of the actor manager (030013B0) in the constant table of each sprite destructor.
    with (D / "handlers.csv").open("w") as f:
        f.write("address,rank\n")
        for a, _, method, _, name in placement():
            if method == "fitted" and name == "destroy_sprite":
                f.write(f"{a:06x},{unpack_from('<3I', rom, p.w(a + 52) - ROM).index(0x030013B0)}\n")
    print(f"{len(FILES) + 2} files, {len(rom_lines) + len(ram_lines)} lines, {len(externals)} external addresses, "
          f"{sum(y - x for x, y in rom_text.unknown)} bytes of data not identified by the trace")
    for d in (*p.doubts, *fast.doubts):
        print("doubtful", hex(d[0]), d[1])
