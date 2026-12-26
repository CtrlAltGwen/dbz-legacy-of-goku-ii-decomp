"""C bodies placed at the exact original position, without a jump.

Each function is compiled alone, with direct calls to the ROM. Its constants are taken from the ROM when
they are already within reach. Otherwise they follow the code, in the original slot.
"""
import re
import subprocess
import tempfile
from functools import lru_cache
from pathlib import Path
from struct import pack_into, unpack_from

import modules
from placed_entries import LEFT, PLACED

ROM = 0x08000000
FLAGS = ("-mcpu=arm7tdmi -mthumb -fno-strict-aliasing -fwrapv -ffreestanding -fno-jump-tables -ffunction-sections "
         "-Wno-builtin-declaration-mismatch -Isrc/gameplay").split()
# Options for some functions, when an attribute in the C code does not give the same result. Cartridge
# prefetch makes the sound duration depend on the access order, so GCC must not move the accesses.
OPTIONS = {a: tuple(o.split()) for o, places in {
    "-O2": (0x5ef2,),                                                # scroll_still_layer
    "-Os {n}": (0x201c0, 0x201e8, 0x2106a, 0x21080, 0x211d6),        # clear_, mix_effects, pause_, resume_sound, start_interrupts
    "-Os -mabi=apcs-gnu": (0x1eb16,),                                # use_expression_zone: 92-byte frame
    "-Os -mabi=apcs-gnu {n}": (0x201d2, 0x20e68),                    # update_effects, mix_music
    "-Os -mabi=apcs-gnu -fno-move-loop-invariants {n}": (0x20ed2,),  # clear_tracks
    "-O2 -mabi=apcs-gnu {n}": (0x2014c,),                            # play_effect
    "-Os -fno-gcse {n}": (0x20fa4,),                                 # start_sound
    "-Os -fno-gcse -fno-crossjumping {n}": (0x21904,),               # load_save
    "-Os -fno-crossjumping -fno-gcse -fno-reorder-blocks {n}": (0x21088, 0x211f0),  # mix_sound, wait_interrupt
}.items() for o in [o.format(n="-fno-schedule-insns -fno-schedule-insns2")] for a in places}
DIRECT = r"""
#undef CALL
#define ROM_NAME(a) ROM_TEXT(a)
#define ROM_TEXT(a) "rom_" #a
#define CALL(type, address) ROM_CALL(type, address, __COUNTER__)
#define ROM_CALL(type, address, n) ROM_CALL_(type, address, n)
#define ROM_CALL_(type, address, n) \
    __builtin_choose_expr(__builtin_constant_p(address), __extension__ ({ \
        extern __typeof__(*(type)0) rom_call_##n __asm__(ROM_NAME(address)); &rom_call_##n; }), (type)(address))
"""


@lru_cache(None)
def sources():
    """Engine module file that defines each function."""
    names = modules.ENGINE
    found = {}
    for n in names:
        source = f"src/gameplay/{n}.c"
        text = Path(source).read_text()
        for section in compiled(source, ("-Os",), False)[0]:
            name = section[6:]
            # An internal function may share its name with a function placed elsewhere.
            if section.startswith(".text.") and not re.search(rf"^static [^;{{}}]*\b{name}\([^;{{]*\)\s*\{{", text, re.M):
                assert name not in found, (name, source, found[name])
                found[name] = source
    for entry in PLACED + LEFT:  # outside the engine module: file given by the list
        assert found.get(entry[2], entry[3]) == entry[3], entry
        found[entry[2]] = entry[3]
    return found


def final(m):
    """Turn "bl" then return, without r4 or stack use, into "b", like the original."""
    used = re.search(r"\br4\b|\bsp\b", re.sub("@.*", "", m[3]))
    return m[0] if used or not m[4].startswith("rom_") else f"{m[1]}:\n{m[2]}{m[3]}\tb\t{m[4]}\n{m[5]}"


def frame(source, code, options):
    """Frame of the original compiler, for the functions in tools/placed_entries.py. The stack is aligned with r3
    instead of a preserved register. A function that calls nothing does not save lr and ends with "bx lr". With the
    "strict" option, "x <= n-1" and "x > n-1" are written "x < n" and "x >= n", as in the C code."""
    for name in (e[2] for e in PLACED if e[3] == source):
        m = re.search(rf"^{name}:\n(?:.*\n)*?\t\.size\t{name},.*\n", code, re.M)
        if not m:
            continue
        text = m[0]
        if "strict" in options:
            text = re.sub(r"(?m)^\tcmp\t(r\d), #(\d+)\n\tb(le|gt)\t", lambda c: f"\tcmp\t{c[1]}, #{int(c[2]) + 1}\n\tb{'lt' if c[3] == 'le' else 'ge'}\t", text)
            code = code[:m.start()] + text + code[m.end():]
            m = re.search(rf"^{name}:\n(?:.*\n)*?\t\.size\t{name},.*\n", code, re.M)
        # A computation already sets the zero flag, and memory writes do not change it.
        text = re.sub(r"(?m)^(\t(?:adds|subs|ands|orrs|lsls|lsrs|asrs)\t(r[0-7]), .*\n(?:\t(?:str|strh|strb)\t.*\n|\t@.*\n)*)\tcmp\t\2, #0\n(?=\tb(?:eq|ne)\t)", r"\1", text)
        text = re.sub(r"(?m)^(\t(?:adds|subs|lsls|lsrs|asrs)\t(r[0-7]), .*\n(?:\t(?:str|strh|strb)\t.*\n|\tmov\t(?:ip|lr|r8|r9), .*\n|\t@.*\n)*)\tcmp\t\2, #0\n\tb(lt|ge)\t", lambda p: p[1] + {"lt": "\tbmi\t", "ge": "\tbpl\t"}[p[3]], text)
        code = code[:m.start()] + text + code[m.end():]
        m = re.search(rf"^{name}:\n(?:.*\n)*?\t\.size\t{name},.*\n", code, re.M)
        push = re.search(r"^\tpush\t\{(.*), lr\}$", text, re.M)
        if not push:
            continue
        rest = re.sub(r"(?m)^\t(push|pop)\t.*|@.*", "", text)
        saved = push[1].split(", ")
        last = saved[-1]
        if saved == ["r4"] and "-mabi=apcs-gnu" in options and not re.search(r"\br4\b", rest):
            text = text.replace("{r4, lr}", "{lr}").replace("{r4, pc}", "{pc}")  # stack aligned to 4 only
        elif last >= "r4" and not re.search(rf"\b{last}\b|\blr\b|\bbl\t|\bbx\t", rest):  # nothing to align without a call
            text = re.sub(rf"(?m)^\t(push|pop)\t\{{(?:(.*), )?{last}, (lr|pc)\}}$",
                          lambda p: (f"\t{p[1]}\t{{{p[2]}}}" if p[2] else "\t@") + ("\n\tbx\tlr" if p[3] == "pc" else ""), text)
        elif last >= "r4" and "r3" not in saved and not re.search(rf"\b{last}\b", rest):
            text = re.sub(rf"(?m)^\t(push|pop)\t\{{(.*)\b{last}, (lr|pc)\}}$", lambda p: f"\t{p[1]}\t{{r3, {p[2]}{p[3]}}}", text)
        elif not re.search(r"\bbl\t|\blr\b|\bbx\t", rest):
            text = re.sub(r"(?m)^\tpush\t\{(.*), lr\}$", r"\tpush\t{\1}", text)
            text = re.sub(r"(?m)^\tpop\t\{(.*), pc\}$", r"\tpop\t{\1}\n\tbx\tlr", text)
        if "returns" in options:
            text = returns(text)
        code = code[:m.start()] + text + code[m.end():]
    return code


def returns(text):
    """Option "returns": a jump to a return becomes that return, as the original compiler often does."""
    def there(m):
        end = re.search(rf"^{re.escape(m[1])}:\n((?:\t@.*\n|\t\.loc.*\n|\.L\w+:\n)*)((?:\tpop\t\{{[^}}]*\}}\n)?\tbx\tlr\n|\tpop\t\{{[^}}]*pc\}}\n)", text, re.M)
        return end[2] if end else m[0]
    return re.sub(r"(?m)^\tb\t(\.L\w+)\n", there, text)


@lru_cache(None)
def compiled(source, options, inline):
    """Object file with direct calls: sections, relocations and symbols."""
    text = Path(source).read_text()
    if inline:
        text = re.sub(r"^static (?=[^=;{]*\([^;{]*\)\s*\{)", "static inline __attribute__((always_inline)) ", text, flags=re.M)
    # Calls written without CALL: ((type)0x08…)(…)
    text = re.sub(r"\(\((\w[^;{}()]*\(\*\)\((?:[^()]|\([^()]*\))*\)|\w+)\)(0x080[0-9a-f]{5}|ALLOC|FREE|UNPACK)\)(?=\()", r"CALL(\1, \2)", text)
    # Calls named by a macro: #define FREE ((void (*)(void *))0x0801f5c1)
    text = re.sub(r"^(#define \w+) \((\([^\n]*\(\*\)\([^\n]*\)\))(0x080[0-9a-f]{5})\)", lambda m: f"{m[1]} CALL({m[2][1:-1]}, {m[3]})", text, flags=re.M)
    if source in {e[3] for e in PLACED}:  # each function has its own options
        text = re.sub(r"^#pragma GCC optimize.*\n", "\n", text, flags=re.M)
    last = list(re.finditer(r"^#include.*\n", text, re.M))[-1].end()
    text = text[:last] + DIRECT + text[last:]
    with tempfile.TemporaryDirectory() as d:
        c, s, o = (Path(d) / n for n in ("x.c", "x.s", "x.o"))
        c.write_text(text)
        subprocess.run([modules.CC, *FLAGS, *(o for o in options if o not in ("strict", "returns")), "-S", str(c), "-o", str(s)], check=True, capture_output=True, text=True)
        code = s.read_text()
        # Return of the original compiler. Every caller is Thumb.
        code = re.sub(r"^\tpop\t\{([^}]*)\}\n\tpop\t\{(r[0-3])\}\n\tbx\t\2$", r"\tpop\t{\1, pc}", code, flags=re.M)
        code = re.sub(r"^\tpop\t\{(r[0-3])\}\n\tbx\t\1$", r"\tpop\t{pc}", code, flags=re.M)
        # Register copy of the original compiler: same duration, carry cleared.
        code = re.sub(r"^\tmovs\t(r[0-7]), (r[0-7])$", r"\tadds\t\1, \2, #0", code, flags=re.M)
        # A single call right before the return, without a frame: final branch.
        code = re.sub(r"(?m)^(\w+):\n((?:\t[.@].*\n)*)\tpush\t\{r4, lr\}\n((?:\t(?![.@]|bl?\t|bx|p|ldr).*\n|\t[.@].*\n)*?)"
                      r"\tbl\t(\S+)\n((?:\t@.*\n)*)\tpop\t\{r4, pc\}\n", final, code)
        code = frame(source, code, options)
        s.write_text(code)
        subprocess.run(["arm-none-eabi-gcc", "-mcpu=arm7tdmi", "-c", str(s), "-o", str(o)], check=True, capture_output=True, text=True)

        def tool(*a):
            return subprocess.run(["arm-none-eabi-" + a[0], *a[1:], str(o)], capture_output=True, text=True, check=True).stdout
        sections, section = {}, None
        for line in tool("objdump", "-h").splitlines():
            f = line.split()
            if len(f) > 5 and f[0].isdigit():
                sections[f[1]] = o.read_bytes()[int(f[5], 16):int(f[5], 16) + int(f[2], 16)]
        relocs, symbols = {}, {}
        for line in tool("objdump", "-r").splitlines():
            m = re.match(r"RELOCATION RECORDS FOR \[(.*)\]", line)
            if m:
                section = m[1]
            elif re.match(r"[0-9a-f]{8} ", line):
                relocs.setdefault(section, []).append((int(line[:8], 16), *line.split()[1:3]))
        for line in tool("objdump", "-t", "--special-syms").splitlines():
            m = re.match(r"([0-9a-f]{8}).{8,9}(\S+)\s+([0-9a-f]{8}) (?:\.hidden )?(\S+)", line)
            if m:
                symbols.setdefault(m[2], []).append((int(m[1], 16), int(m[3], 16), m[4]))
        return sections, relocs, symbols


@lru_cache(None)
def inside(source):
    """Names of the internal (static) functions of a file."""
    return set(re.findall(r"^static [^;{}=]*?\b(\w+)\([^;{]*\)\s*\{", Path(source).read_text(), re.M))


@lru_cache(None)
def addresses():
    from engine_entries import ENGINE_ALL
    found = {}
    for entry in ENGINE_ALL + PLACED + LEFT:
        if entry[0] not in found.setdefault(entry[2], []):
            found[entry[2]].append(entry[0])
    return found


def near(rom, here, end, value):
    """Rank of a ROM constant within reach, outside the rewritten slot."""
    return next((k for k in range(256) if end <= here + 4 * k <= len(rom) - 4 and unpack_from("<I", rom, here + 4 * k)[0] == value), None)


def bl(at, target):
    d = target - at - 4
    assert -0x400000 <= d < 0x400000 and not d & 1
    return 0xF000 | (d >> 12 & 0x7FF), 0xF800 | (d >> 1 & 0x7FF)


def body(rom, entry):
    """Bytes to place at entry[0]. ValueError if the body does not fit or needs another module function."""
    start, end, name = entry[:3]
    options, inline = (), False
    if len(entry) > 4:  # tools/placed_entries.py
        options, inline = entry[4].split(), bool(entry[5])
    options = options or OPTIONS.get(start, ("-Os",))
    source = sources()[name]
    sections, relocs, symbols = compiled(source, tuple(options), inline)
    section = ".text." + name
    if section not in sections:
        raise ValueError("missing function")
    data, marks = sections[section], symbols[section]
    first, size = next((a & ~1, s) for a, s, n in marks if n == name)
    pool = min((a for a, _, n in marks if n == "$d" and a > first), default=first + size)
    if any(a > pool for a, _, n in marks if n == "$t"):
        raise ValueError("constants inside the code")
    code = bytearray(data[first:pool])
    while code[-2:] == b"\xc0\x46":  # constant alignment
        del code[-2:]
    moved = {a - first: (t, s) for a, t, s in relocs.get(section, ())}
    for at, (kind, symbol) in moved.items():
        if at >= len(code):
            raise ValueError("constant linked to " + symbol)
        m = re.fullmatch(r"rom_\(*(0x[0-9a-fA-F]+)\)*", symbol)
        via = re.fullmatch(r"_call_via_r(\d)", symbol)
        if m:
            target = (int(m[1], 16) & ~1) - ROM
        elif via:
            target = 0x221D8 + 2 * int(via[1])
            assert unpack_from("<H", rom, target)[0] == 0x4700 | int(via[1]) << 3
        elif symbol in addresses() and sources().get(symbol) != source and symbol in inside(source):
            raise ValueError("calls the internal function " + symbol)  # same name as another one
        elif len(addresses().get(symbol, ())) == 1:  # another module function: the one in the ROM
            target = addresses()[symbol][0]
        else:
            raise ValueError("calls " + symbol)
        if kind == "R_ARM_THM_JUMP11":
            d = target - (start + at) - 4
            if not -2048 <= d < 2048:
                raise ValueError("final branch out of reach")
            pack_into("<H", code, at, 0xE000 | d >> 1 & 0x7FF)
            continue
        pack_into("<HH", code, at, *bl(start + at, target))
    loads, skip = [], False
    for i in range(0, len(code), 2):
        op = unpack_from("<H", code, i)[0]
        if skip:
            skip = False
        elif op >> 11 == 0x1E:
            skip = True
        elif op >> 11 == 9:
            at = (first + i + 4 & ~3) + 4 * (op & 255)
            loads.append((i, op, unpack_from("<I", data, at)[0]))
        elif op >> 11 == 0x14 or op & 0xFF78 == 0x4478:
            raise ValueError("code-relative address")
    straight = all(unpack_from("<H", code, i)[0] >> 12 not in (0xD, 0xE, 0xF) for i in range(0, len(code), 2))
    if len(loads) == 1 and straight and len(code) + 2 <= end - start:
        # Constant within 255 of another one: "ldr" then "add" or "sub".
        i, op, value = loads[0]
        here, r = start + i + 4 & ~3, op & 0x700
        if near(rom, here, end, value) is None:
            for d in (*range(1, 256), *range(-1, -256, -1)):
                k = near(rom, here, end, value - d)
                if k is not None:
                    return bytes(code[:i]) + (op & 0xFF00 | k).to_bytes(2, "little") + ((0x3000 if d > 0 else 0x3800) | r | abs(d)).to_bytes(2, "little") + bytes(code[i + 2:])
    own, base = [], len(code) + (start + len(code)) % 4 // 2 * 2
    for i, op, value in loads:
        here = start + i + 4 & ~3
        # A ROM constant, outside the slot being rewritten.
        k = near(rom, here, end, value)
        if k is None and value % 4 == 0 and 0 <= value - ROM - here <= 1020:
            pack_into("<H", code, i, 0xA000 | op & 0x700 | (value - ROM - here) // 4)
            continue
        if k is None:
            if value not in own:
                own.append(value)
            k = (start + base + 4 * own.index(value) - here) // 4
        pack_into("<H", code, i, op & 0xFF00 | k)
    if own:
        code += bytes(base - len(code)) + b"".join(v.to_bytes(4, "little") for v in own)
    if len(code) > end - start:
        raise ValueError(f"{len(code)} bytes for {end - start}")
    return bytes(code)
