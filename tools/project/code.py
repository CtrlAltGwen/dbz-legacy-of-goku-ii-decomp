"""Code zone (0x000000 to 0x028BA8), fast RAM (0x7D6F2C), constants and added C modules.

    python3 tools/code.py    extract data/code from the cartridge

Three sources share the zone without overlapping:
  src/                       everything the C code and existing assembly provide;
  data/code/placement.csv    where each body is placed, and how;
  data/code/*.s              the rest, as assembly: original code, constants, tables, strings.
"""
import csv
from pathlib import Path
from struct import pack, unpack_from

import inplace
import codec
import modules
from compact_commands import install, link_call
from engine_entries import ENGINE_IN_PLACE
from placed_entries import PLACED
from modules import run

ROM, END = 0x08000000, 0x28BA8
RAM, FAST, FAST_END = 0x03000000, 0x7D6F2C, 0xE7C
D = Path("data/code")
FILES = [(0, "header", "Cartridge header and startup"), (0x158, "behaviors", "Actor behaviors"),
         (0x4228, "maps", "Maps, layers and camera"), (0x61BC, "reads", "Script reads and commands"),
         (0x7F44, "expressions", "Script expressions and dialogue"), (0x8A36, "party", "Party, levels and saved games"),
         (0x90F4, "scenes", "World scenes and menus"), (0x11B34, "player", "Player and actor states"),
         (0x17108, "techniques", "Techniques, shots and effects"), (0x1B058, "items", "Map objects, windows and panels"),
         (0x1DD38, "actors", "Actor and tile management"), (0x1EA00, "services", "Services, text and sound"),
         (0x21240, "canvases", "Canvases, random numbers and EEPROM saves"), (0x22160, "library", "Compiler library"),
         (0x23378, "constructors", "Constructors called at startup"), (0x23B4C, "methods", "ARM relays and method tables"),
         (0x264D4, "destructors", "Shared methods and destructors"), (0x28508, "floats", "Floating-point numbers")]


def read(name):
    with (D / name).open() as f:
        return list(csv.DictReader(f))


def placement():
    return [(int(r["address"], 16), int(r["bytes"]), r["method"], r["module"], r["name"]) for r in read("placement.csv")]


# --- Build ---

def fitted_bodies(base, mods):
    """Bodies adjusted by tools/fit_*.py after compilation, placed in a copy of the zone."""
    from fit_state import fit_state_effect
    from fit_dialogue import install_text
    from fit_projectile import install_shots
    from fit_sprite import install_destructors
    from fit_window import install_drawing, install_opening, install_window
    z = bytearray(base)
    install(z)
    z[0x8BC8:0x8C10] = Path("build/init_fit.bin").read_bytes()
    z[0x218AC:0x218DE] = Path("build/random_fit.bin").read_bytes()
    address, code, symbols = mods["combat"]
    reset_motion, tick_recoil = symbols["reset_motion"] - address, symbols["tick_recoil"] - address
    z[0x11D54:0x11D66] = code[reset_motion:reset_motion + 18]
    # tick_recoil: Thumb return, closer branches, call through the library's BX r3.
    ops = list(unpack_from("<21H", code, tick_recoil))
    assert ops[0] == 0xB510 and ops[8] == 0xD908 and ops[15:18] == [0xBC10, 0xBC01, 0x4700] and ops[20] == 0xE7F9
    ops[13:15] = [0xF7FF, 0xFFFE]
    link_call(ops, 13, 0x11D66, 0x221DE)
    ops[8], ops[20] = 0xD906, 0xE7FB
    ops[15:18] = [0xBD10]
    z[0x11D66:0x11D8C] = pack("<19H", *ops)
    address, code, symbols = mods["projectile"]
    install_shots(z, code, {n: a - address for n, a in symbols.items()})
    address, code, symbols = mods["special"]
    install_destructors(z, code, symbols["destroy_sprite"] - address,
                        {int(r["address"], 16): int(r["rank"]) for r in read("handlers.csv")})
    install_text(z)
    install_window(z)
    install_drawing(z)
    install_opening(z)
    address, code, symbols = mods["actor"]
    far = bytearray(address - ROM) + code
    for a, _, f, m, n in placement():
        if f == "fitted" and m == "actor":
            body = fit_state_effect(n, far, symbols[n], a)
            z[a:a + len(body)] = body
    return z


def base(mods):
    """Assemble data/code/*.s: the code zone with its gaps, the fast RAM and the constants."""
    with open("build/modules.inc", "w") as f:
        for name, (_, _, symbols) in mods.items():
            f.writelines(f".set {name}.{n}, {a:#x}\n" for n, a in sorted(symbols.items()))
    run("arm-none-eabi-as", "-mcpu=arm7tdmi", "-I", ".", D / "code.s", "-o", "build/code.o")
    run("arm-none-eabi-ld", f"-Ttext={ROM:#x}", f"--section-start=.fast_ram_code={RAM:#x}", "-e", "0", "build/code.o",
        *(f"--section-start={n}=0x{n[3:]}" for n, _ in modules.sections("build/code.o") if n.startswith(".c_")),
        "-o", "build/code.elf")
    zones = []
    for section, size in ((".text", END), (".fast_ram_code", FAST_END)):
        modules.section("build/code.elf", section, "build/zone.bin")
        zones.append(Path("build/zone.bin").read_bytes())
        if len(zones[-1]) != size:
            raise SystemExit(f"{section}: {len(zones[-1])} bytes for {size}")
    constants = {int(n[3:], 16) - ROM: d for n, d in modules.sections("build/code.elf") if n.startswith(".c_")}
    return bytearray(zones[0]), bytearray(zones[1]), constants


def assemble_zone():
    """(code zone, fast RAM, modules). Each gap in data/code/*.s is filled from src/."""
    mods, assembly = modules.compile_all()
    zone, fast, constants = base(mods)
    fitted = fitted_bodies(zone, mods)
    text = Path("build/text_lines.bin").read_bytes()
    body = []
    view = bytearray(zone)  # a body only borrows constants from data/code/*.s
    for a, n, method, module, name in placement():
        if a < END and method in ("body", "fitted", "assembly"):
            view[a:a + n] = b"\xde" * n
        if method == "assembly":
            d = text[a - 0x1FAE6:a - 0x1FAE6 + n] if module == "text_lines" else assembly[a]
            z, a = (fast, a - FAST) if a >= FAST else (zone, a)
            if len(d) != n:
                raise SystemExit(f"{name}: {len(d)} bytes for {n}")
            z[a:a + n] = d
        elif method == "fitted":
            zone[a:a + n] = fitted[a:a + n]
        elif method == "body":
            body.append((a, n))
    entries = {e[0]: e for e in (*ENGINE_IN_PLACE, *PLACED)}
    if entries.keys() != {a for a, _ in body}:
        raise SystemExit("placement.csv no longer matches engine_entries.py: " +
                         " ".join(map(hex, entries.keys() ^ {a for a, _ in body})))
    for a, n in body:
        d = inplace.body(view, entries[a])
        if len(d) != n:
            raise SystemExit(f"{entries[a][2]} ({a:#x}): {len(d)} bytes for {n}; fix placement.csv and run the extraction again")
        zone[a:a + n] = d
    zone[0xBD] = -(sum(zone[0xA0:0xBD]) + 0x19) & 0xFF
    return zone, fast, constants, mods


def build():
    """[(address, data, name)] for the whole family, without reading the cartridge."""
    zone, fast, constants, mods = assemble_zone()
    starts = [a for a, _, _ in FILES] + [END]
    result = [(a, bytes(zone[a:b]), "code_" + n) for (a, n, _), b in zip(FILES, starts[1:])]
    result.append((FAST, bytes(fast), "fast_ram"))
    result += [(a, d, "constants") for a, d in constants.items()]
    result += [(a - ROM, d, "module_" + n) for n, (a, d, _) in mods.items() if modules.MODULES[n][1]]
    return sorted(result)


# --- Extraction ---

def extract(rom):
    from extract_code import write
    write(rom)


if __name__ == "__main__":
    extract(codec.read_rom())
