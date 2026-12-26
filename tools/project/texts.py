"""Texts and scripts: extraction, then build without the cartridge.

    python3 tools/texts.py    extract assets/text, data/scripts, data/texts and data/behaviors

build(free=None) returns [(address, data, name)].
- free: (start, end) of an empty ROM range for data that no longer fits in its place.
"""
import csv
import re
from bisect import bisect_right
from pathlib import Path
from struct import pack, unpack_from

import expressions
import codec

ROOT = Path(__file__).resolve().parent.parent

BASE = 0x08000000
LANGUAGES = ("english", "french", "german", "italian", "spanish")  # order of byte 03001213
TEXT, SCRIPTS, DATA = ROOT / "assets/text", ROOT / "data/scripts", ROOT / "data/texts"
BEHAVIORS = ROOT / "data/behaviors"

# Root tables
CREDITS, CREDITS_N = 0x086C857C, 60           # 2 pointers per page
SYSTEM, SYSTEM_N = 0x086C9044, 260            # 5 pointers per text
CONDITIONS = 0x086D107C                       # journal expressions
JOURNAL, JOURNAL_N = 0x086D1298, 43           # 32 bytes
DATABASE, DATABASE_N = 0x086D4114, 128        # 52 bytes
SCENES, SCENES_END = 0x086EA080, 0x087D561C   # script texts, commands and arrays
ITEMS, ITEMS_N = 0x08696BC8, 50               # 56 bytes
ROOMS, ROOMS_N = 0x0804EB80, 327              # owned by the map family, used here to name the scripts
MAP_EXPRESSION = 0x0802C254                   # run by 08010EC0 (still image screen)
RULES, RULES_N = 0x08031F34, 304              # 152 pairs
ENEMY_TYPES, ENEMY_TYPES_N = 0x0803244C, 109  # 24 bytes


class Error(ValueError):
    pass


# --- Characters: Windows-1252, with \n, \v (next page) and {XX} for the rest ---

def readable(data):
    out = []
    for c in data:
        if c == 10:
            out.append("\\n")
        elif c == 11:
            out.append("\\v")
        elif c < 32 or c in (0x5C, 0x7B, 0x7D, 0x7F, 0x81, 0x8D, 0x8F, 0x90, 0x9D):
            out.append(f"{{{c:02X}}}")
        else:
            out.append(bytes((c,)).decode("cp1252"))
    return "".join(out)


def encode_text(text):
    def one(m):
        if m[1]:
            return bytes.fromhex(m[1])
        if m[0] in ("\\n", "\\v"):
            return b"\n" if m[0] == "\\n" else b"\v"
        if m[0] in "\\{}":
            raise Error(f"'{m[0]}' alone in {text[:40]!r} (write \\n, \\v or {{XX}})")
        try:
            return m[0].encode("cp1252")
        except UnicodeEncodeError:
            raise Error(f"'{m[0]}' does not exist in Windows-1252, in {text[:40]!r}") from None
    text = text.replace("\r\n", "\\n").replace("\n", "\\n")
    data = b"".join(one(m) for m in re.finditer(r"\{([0-9A-Fa-f]{2})\}|\\[nv]|.", text))
    if 0 in data:
        raise Error(f"zero byte not allowed in {text[:40]!r}")
    return data


# --- Files ---

def write_csv(path, header, lines):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(header)
        w.writerows(lines)


def read_csv(path):
    with path.open(encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


# ================================ Extraction ================================

class Rom:
    def __init__(self, data):
        self.data = data

    def word(self, a):
        return unpack_from("<I", self.data, a - BASE)[0]

    def half(self, a):
        return unpack_from("<H", self.data, a - BASE)[0]

    def byte(self, a):
        return self.data[a - BASE]

    def read(self, a, end):
        return self.data[a - BASE:end - BASE]

    def string(self, a):
        return self.data[a - BASE:self.data.index(0, a - BASE)]


def function_name(v):
    return f"fn_{v & ~1:08x}" if v else "0"


def read_command(rom, a):
    """Script command as a dictionary, or None if the bytes are not one."""
    kind = rom.byte(a + 2)
    if kind > 3 or a & 1 or kind and a & 3:
        return None
    c = {"address": a, "kind": kind, "next": rom.half(a), "texts": []}
    try:
        if kind == 0:
            c["code"], end = expressions.disassemble(rom.data, a - BASE + 3)
        elif kind == 3:
            c["speaker"], c["target"], end = rom.byte(a + 3), rom.word(a + 4), a + 8 - BASE
            if not SCENES <= c["target"] < SCENES_END:
                return None
        else:
            c["speaker"], bits = rom.byte(a + 3), rom.word(a + 4)
            if bits > 31:
                return None
            for i in range(5):
                p = rom.word(a + 8 + 4 * i)
                if not SCENES <= p < SCENES_END:
                    return None
                if bits >> i & 1:
                    decoded = codec.decode(rom.data, p - BASE, 2048)
                    if not decoded or 0 not in decoded[0]:
                        return None
                    c["texts"].append((p, decoded[1] + BASE, True, decoded[0][:decoded[0].index(0)]))
                else:
                    t = rom.string(p)
                    c["texts"].append((p, p + len(t) + 1, False, t))
            end = a + 28 - BASE
            if kind == 2:
                c["code"], end = expressions.disassemble(rom.data, a - BASE + 28)
    except (expressions.Error, IndexError):
        return None
    c["end"] = end + BASE
    return c


def read_scenes(rom):
    """Arrays and commands of the script zone: (arrays {address: [words]}, commands)."""
    commands, rejected = {}, set()

    def command(v):
        if not SCENES <= v < SCENES_END or v in rejected:
            return None
        if v not in commands:
            c = read_command(rom, v)
            if c is None:
                rejected.add(v)
                return None
            commands[v] = c
        return commands[v]

    # Roots: words of the code (literals) and of the room records that point to an array.
    roots = {}
    for a in range(BASE, ROOMS + 56 * ROOMS_N, 4):
        v = rom.word(a)
        if SCENES <= v < SCENES_END and v % 4 == 0 and command(rom.word(v)):
            roots.setdefault(v, []).append(a)
    arrays, raw_ends = {}, {}

    def array(start):
        p = start
        while p < SCENES_END and (p == start or p not in roots):
            v = rom.word(p)
            if v >= 256 and not command(v):
                break
            p += 4
        raw_ends[start] = p

    for v in roots:
        array(v)
    for c in list(commands.values()):
        if c["kind"] == 3 and c["target"] not in raw_ends:
            array(c["target"])

    def items():
        o = {}
        for a, c in commands.items():
            o[a] = c["end"]
            for p, end, *_ in c["texts"]:
                o[p] = end
        return o

    def shrink():
        """An array stops at the next object (a small word may be the start of a command)."""
        o = items()
        starts = sorted([*o, *raw_ends])
        for v, end in raw_ends.items():
            i = bisect_right(starts, v)
            arrays[v] = min(end, starts[i]) if i < len(starts) else end
        return o

    # Scripts that nothing points to: in the gaps, sequences of pointers to commands of the same gap.
    dead = set()
    while True:
        o = shrink()
        o.update(arrays)
        pos, found = SCENES, False
        for a in sorted(o) + [SCENES_END]:
            if a - pos > 3:
                for p in range(pos + 3 & ~3, a, 4):
                    if pos <= rom.word(p) < a and command(rom.word(p)):
                        array(p)
                        dead.add(p)
                        found = True
                        break
                if found:
                    break
                raise Error(f"unexplained gap from {pos:08x} to {a:08x}")
            pos = max(pos, o[a]) if a in o else pos
        if not found:
            break
    seen = {rom.word(p) for d, f in arrays.items() for p in range(d, f, 4)}
    commands = {a: c for a, c in commands.items() if a in seen}
    return {d: [rom.word(p) for p in range(d, f, 4)] for d, f in arrays.items()}, commands, roots, dead


def script_rooms(rom):
    """{array: [room numbers]}, by walking the room records without interpreting them."""
    low, high = ENEMY_TYPES + 24 * ENEMY_TYPES_N, ROOMS
    targets = sorted({rom.word(a) & ~3 for a in range(low, ROOMS + 56 * ROOMS_N, 4) if low <= rom.word(a) < high})
    out = {}
    for n in range(ROOMS_N):
        a = ROOMS + 56 * n
        stack, seen = [rom.word(p) for p in range(a, a + 56, 4)], set()
        while stack:
            v = stack.pop()
            if SCENES <= v < SCENES_END:
                out.setdefault(v, set()).add(n)
            v &= ~3
            if low <= v < high and v not in seen:
                seen.add(v)
                i = bisect_right(targets, v)
                stack += [rom.word(p) for p in range(v, targets[i] if i < len(targets) else high, 4)]
    return {v: sorted(s) for v, s in out.items()}


def extract_scenes(rom, speaker_names):
    arrays, commands, roots, dead = read_scenes(rom)
    rooms = script_rooms(rom)
    jumps = {c["target"]: d for d, words in arrays.items() for v in words
             if (c := commands.get(v)) and c["kind"] == 3}

    def title(n):
        t = rom.word(ROOMS + 56 * n + 12)
        return readable(rom.string(rom.word(SYSTEM + 20 * t))) if t < SYSTEM_N else ""

    # Original places: each object keeps its own as long as it fits.
    places = []
    for d, words in arrays.items():
        places.append((d, d + 4 * len(words), f"s_{d:08x}", ""))
    stream = {}
    for a, c in commands.items():
        name = f"{'t' if c['texts'] else 'c'}_{a:08x}"
        places.append((a, c["end"], name, ""))
        for i, (p, end, compressed, _) in enumerate(c["texts"]):
            places.append((p, end, f"{name}.{i}", "x" if compressed else ""))
            if compressed:
                stream[p] = rom.read(p, end)
    places.sort()
    lines = []
    for i, (a, end, name, compressed) in enumerate(places):
        following = places[i + 1][0] if i + 1 < len(places) else SCENES_END
        if not 0 <= following - end <= 3:
            raise Error(f"{name}: {following - end} bytes before the next one")
        lines.append((name, f"{a:08x}", end - a, rom.read(end, following).hex(), compressed))
    DATA.mkdir(parents=True, exist_ok=True)
    write_csv(DATA / "places.csv", ("name", "address", "size", "padding", "compressed"), lines)
    (DATA / "streams.bin").write_bytes(b"".join(stream[p] for p in sorted(stream)))

    # Script sources, one file per region (first byte of the room record).
    files, script_of = {}, {}
    for d in sorted(arrays):
        where = rooms.get(d) or rooms.get(jumps.get(d), [])
        if d in dead:
            region, note = "uncalled", "no known caller"
        elif where:
            jump = f", through a jump from s_{jumps[d]:08x}" if d not in rooms else ""
            region = f"region_{rom.byte(ROOMS + 56 * where[0]):02d}"
            note = "rooms " + ", ".join(map(str, where)) + (f" ({title(where[0])})" if title(where[0]) else "") + jump
        else:
            region, note = "engine", "used at " + ", ".join(f"{a:08x}" for a in roots.get(d, []))
        out = files.setdefault(region, [])
        out += [f"script s_{d:08x}  # {note}"]
        for i, v in enumerate(arrays[d]):
            if v < 0x10000:
                out.append(f"  {i}: end {v}")
                continue
            c = commands[v]
            name = f"{'t' if c['texts'] else 'c'}_{v:08x}"
            script_of.setdefault(v, f"s_{d:08x}")
            if script_of[v] != f"s_{d:08x}" or arrays[d].index(v) != i:
                out.append(f"  {i}: see {name}")
                continue
            if c["kind"] == 3:
                speaker = f" byte3={c['speaker']}" if c["speaker"] else ""
                out.append(f"  {i}: jump {name} next={c['next']} to=s_{c['target']:08x}{speaker}")
                continue
            word = ("compute", "text", "format")[c["kind"]]
            head = f"  {i}: {word} {name} next={c['next']}"
            if c["texts"]:
                excerpt = readable(c["texts"][0][3])
                out.append(head + (" {" if c["kind"] == 2 else "") +
                           f"  # {excerpt[:70]}{'…' if len(excerpt) > 70 else ''}")
            else:
                out.append(head + " {")
            if "code" in c:
                out += ["      " + x for x in c["code"]] + ["  }"]
        out.append("")
    SCRIPTS.mkdir(parents=True, exist_ok=True)
    for f in SCRIPTS.glob("*.txt"):
        f.unlink()
    for region, out in sorted(files.items()):
        (SCRIPTS / f"{region}.txt").write_text("\n".join(out), encoding="utf-8")

    order = {f"s_{d:08x}": k for k, d in enumerate(sorted(arrays))}
    dialogues = sorted((c for c in commands.values() if c["texts"]),
                       key=lambda c: (order[script_of[c["address"]]], c["address"]))
    write_csv(TEXT / "dialogues.csv", ("name", "script", "speaker", "character", *LANGUAGES),
              [(f"t_{c['address']:08x}", script_of[c["address"]], c["speaker"],
                speaker_names.get(c["speaker"], ""), *(readable(t[3]) for t in c["texts"])) for c in dialogues])
    return len(arrays), len(commands), len(dialogues), len(dead)


# Behavior rules: methods (creation, hit received, visit) -> name, then the layout of the data:
# e integer, r child rule, d squared distance, * count then rules.
RULE_LAYOUTS = {
    0x0800253B: ("sequence", "*"), 0x080028C7: ("group_first", "*"), 0x080028A1: ("group_one", "*"),
    0x0800287F: ("group_all", "*"), 0x08001655: ("reaction_distance", "er"), 0x08001695: ("reaction_choice", "rr"),
    0x0800236D: ("by_facing", "err"), 0x080020F7: ("by_distance", "err"), 0x08000777: ("probability", "er"),
    0x080006CB: ("range", "r"), 0x08001899: ("range_1898", "r"), 0x08002C47: ("charge", "ee"),
    0x080033A5: ("rule_33a4", "ee"),
}


def read_rules(rom):
    """Every rule reached from the table and the enemy types: {address: (methods, words, layout)}."""
    stack = [rom.word(RULES + 4 * i) for i in range(RULES_N)]
    stack += [rom.word(ENEMY_TYPES + 24 * i + 20) for i in range(ENEMY_TYPES_N)]
    out = {}
    while stack:
        a = stack.pop()
        if a in out:
            continue
        methods = [rom.word(a + 4 * i) for i in range(3)]
        key = methods[0] or methods[1]
        if a < 0x0802E988:
            shape = ""  # shared actions, without data
        else:
            shape = RULE_LAYOUTS.get(key, ("", "e"))[1]
        if shape == "*":
            shape = "*" + "r" * rom.word(a + 12)
        words = [rom.word(a + 12 + 4 * i) for i in range(len(shape))]
        out[a] = (methods, words, shape)
        stack += [m for m, f in zip(words, shape) if f == "r"]
    return out


def extract_rules(rom):
    rules = read_rules(rom)
    lines = ["# Behavior rules (08031F34 and following).",
             "# rule name: creation, hit received, visit | integers and child rules."]
    pos = None
    for a in sorted(rules):
        methods, words, shape = rules[a]
        if pos != a:
            lines += ["", f"address {a:08x}"]
        elif pos == RULES + 4 * RULES_N:
            lines += ["", f"address {a:08x}"]
        key = methods[0] or methods[1]
        name = RULE_LAYOUTS.get(key, (None,))[0]
        body = " ".join(f"r_{m:08x}" if f == "r" else str(m) for m, f in zip(words, shape) if f != "*")
        lines.append(f"r_{a:08x}: {' '.join(function_name(m) for m in methods)}"
                     f" | {'*' if shape[:1] == '*' else ''}{body}" + (f"  # {name}" if name else ""))
        pos = a + 12 + 4 * len(words)
    BEHAVIORS.mkdir(parents=True, exist_ok=True)
    (BEHAVIORS / "rules.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    write_csv(BEHAVIORS / "pairs.csv", ("number", "action", "reaction"),
              [(i, *(f"r_{rom.word(RULES + 8 * i + 4 * k):08x}" for k in (0, 1))) for i in range(RULES_N // 2)])
    kinds = []
    for i in range(ENEMY_TYPES_N):
        a = ENEMY_TYPES + 24 * i
        kinds.append((i, *unpack_from("<iii", rom.data, a - BASE), *rom.read(a + 12, a + 20),
                      f"r_{rom.word(a + 20):08x}"))
    write_csv(BEHAVIORS / "enemy_types.csv", ("number", "gain", "hp", "behavior", *(f"byte{k}" for k in range(12, 20)),
                                              "death"), kinds)
    return len(rules)


# Tables of the interpreter and the party: (address, name, number of words, meaning).
TABLES = ((0x0802A1A0, "reads", 146, "function of opcode 02"),
          (0x0802A3E8, "opcodes", 30, "opcodes 00 to 1D; 0: end"),
          (0x0802A460, "active_record", 1, "RAM address"),
          (0x0802A464, "writes", 17, "function of opcode 03"),
          (0x0802A4B8, "factories", 4, "command type: compute, text, format, jump"),
          (0x0802A910, "growth", 18, "per character: strength, power, endurance (low, high << 16)"),
          (0x0802A6A0, "levels", 50, "experience per level"))
PLAYER_FORMS, FORMS_N = 0x0802A4E8, 22  # 20 bytes
PARTY = 0x0802A868                      # six 28-byte records, starting values
LANGUAGE_NAMES = 0x0802A964


def extract_tables(rom):
    lines = ["# Tables of the script interpreter and the party. fn_: Thumb function (bit 0 added)."]
    for a, name, n, meaning in TABLES:
        lines += ["", f"table {name} {a:08x}  # {meaning}"]
        for i in range(n):
            v = rom.word(a + 4 * i)
            note = f"  # {expressions.READS[i][0]}" if name == "reads" else ""
            if BASE < v < 0x08028000 and v & 1:
                lines.append(f"  {function_name(v)}{note}")
            else:
                lines.append(f"  {v:#x}{note}" if v >= 0x03000000 else f"  {v}{note}")
    DATA.mkdir(parents=True, exist_ok=True)
    (DATA / "tables.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    write_csv(DATA / "forms.csv", ("number", *(f"byte{k}" for k in range(8)), "word8", "word12", "state"),
              [(i, *rom.read(PLAYER_FORMS + 20 * i, PLAYER_FORMS + 20 * i + 8),
                *(rom.word(PLAYER_FORMS + 20 * i + k) for k in (8, 12)),
                f"{rom.word(PLAYER_FORMS + 20 * i + 16):#x}") for i in range(FORMS_N)])
    write_csv(DATA / "party.csv", ("number", "hp", "hp_max", "ki", "ki_max", "form", "command", "strength",
                                   "power", "endurance", "experience", "bits", *(f"byte{k}" for k in range(24, 28))),
              [(i, *unpack_from("<4h2B3HiI4B", rom.data, PARTY + 28 * i - BASE)) for i in range(6)])
    write_csv(TEXT / "languages.csv", ("number", "name"),
              [(i, readable(rom.string(rom.word(LANGUAGE_NAMES + 4 * i)))) for i in range(5)])


def extract_fixed_texts(rom):
    five = lambda a: [readable(rom.string(rom.word(a + 4 * i))) for i in range(5)]
    write_csv(TEXT / "system.csv", ("number", *LANGUAGES),
              [(i, *five(SYSTEM + 20 * i)) for i in range(SYSTEM_N)])
    ptr = lambda a: readable(rom.string(rom.word(a))) if rom.word(a) else "-"
    write_csv(TEXT / "credits.csv", ("page", "large", "small"),
              [(i, ptr(CREDITS + 8 * i), ptr(CREDITS + 8 * i + 4)) for i in range(CREDITS_N)])
    code = lambda a: " ".join(x.strip() for x in expressions.disassemble(rom.data, a - BASE)[0])
    write_csv(TEXT / "journal.csv", ("number", "mark", "finished", "known", *LANGUAGES),
              [(i, rom.word(a), code(rom.word(a + 4)), code(rom.word(a + 8)), *five(a + 12))
               for i, a in ((i, JOURNAL + 32 * i) for i in range(JOURNAL_N))])
    write_csv(TEXT / "characters.csv", ("number", "sheet", "portrait", "kind", *(f"name_{x}" for x in LANGUAGES),
                                        *(f"text_{x}" for x in LANGUAGES)),
              [(i, *(rom.word(a + k) for k in (40, 44, 48)), *five(a), *five(a + 20))
               for i, a in ((i, DATABASE + 52 * i) for i in range(DATABASE_N))])
    image = lambda v: f"img_{v:08x}" if v else "0"
    lines = []
    for i in range(ITEMS_N):
        a = ITEMS + 56 * i
        m = [rom.word(a + 8 + 4 * k) for k in range(12)]
        name = readable(rom.string(rom.word(SYSTEM + 20 * rom.half(a + 4)))) if rom.half(a + 4) else ""
        lines.append((i, name, *rom.read(a, a + 4), rom.half(a + 4), rom.half(a + 6),
                      m[0], m[1], f"{m[2]:#x}", image(m[3]), m[4], m[5], f"{m[6]:#x}", image(m[7]),
                      image(m[8]), image(m[9]), function_name(m[10]), function_name(m[11])))
    write_csv(TEXT / "items.csv", ITEM_COLUMNS, lines)


ITEM_COLUMNS = ("number", "name", "bag", "shown", "dialogue", "maximum", "name_text", "description_text",
                "ground_width", "ground_height", "ground_attributes", "ground_image", "air_width", "air_height",
                "air_attributes", "air_image", "icon", "image", "use", "take")


def extract(rom):
    r = Rom(rom)
    extract_fixed_texts(r)
    names = {}
    for i in range(DATABASE_N):
        portrait = r.word(DATABASE + 52 * i + 44)
        if portrait:
            names.setdefault(portrait, readable(r.string(r.word(DATABASE + 52 * i))))
    n = extract_scenes(r, names)
    rules = extract_rules(r)
    extract_tables(r)
    lines, _ = expressions.disassemble(rom, MAP_EXPRESSION - BASE)
    (SCRIPTS / "world_map.txt").write_text(
        f"expression {MAP_EXPRESSION:08x} {{  # 08010EC0: marker of the current region\n  "
        + "\n  ".join(lines) + "\n}\n", encoding="utf-8")
    print(f"{n[0]} scripts ({n[3]} uncalled), {n[1]} commands, {n[2]} dialogues in five languages, "
          f"{rules} behavior rules")


# ================================ Build ================================

class Image:
    """Placed chunks, and the free range for those that no longer fit."""

    def __init__(self, free):
        self.chunks, self.missing = [], []
        self.free, self.end = free or (0, 0)

    def put(self, a, data, name):
        if data:
            self.chunks.append((a, bytes(data), name))

    def add(self, size, name):
        """Address in the free range. Without room, record the shortage and return a provisional address."""
        a = self.free + 3 & ~3
        if a + size > self.end:
            self.missing.append((name, size))
            return 0
        self.free = a + size
        return a

    def external(self, name):
        if name in ("0", ""):
            return 0
        m = re.fullmatch(r"(?:fn|img)_([0-9a-f]{8})", name)
        if not m:
            raise Error(f"unknown name: {name}")
        return int(m[1], 16)

    def function(self, name):
        v = self.external(name)
        return v | 1 if v else 0


def reserve(image, start, end, strings, name, padding=b""):
    """Strings without duplicates, in order of first appearance. Return {bytes: address}."""
    addresses, block = {}, bytearray()
    for t in strings:
        if t is None or t in addresses:
            continue
        if start + len(block) + len(t) + 1 <= end:
            addresses[t] = start + len(block)
            block += t + b"\0"
        else:
            a = addresses[t] = image.add(len(t) + 1, f"{name}: {readable(t)[:30]}")
            if a:
                image.put(a, t + b"\0", name)
    rest = end - start - len(block)
    image.put(start, block + (padding if len(padding) == rest else bytes(rest)), name)
    return addresses


def build_fixed_texts(image):
    def five(line, prefix=""):
        return [encode_text(line[prefix + x]) for x in LANGUAGES]

    def lines(name, n):
        t = read_csv(TEXT / name)
        if [int(x[next(iter(x))]) for x in t] != list(range(n)):
            raise Error(f"{name}: {n} rows expected, numbered from 0 to {n - 1}")
        return t

    def table(a, words, name):
        image.put(a, pack(f"<{len(words)}I", *words), name)

    credits = [None if x[c] == "-" else encode_text(x[c]) for x in lines("credits.csv", CREDITS_N) for c in ("large", "small")]
    where = reserve(image, CREDITS + 8 * CREDITS_N, SYSTEM, credits, "credits.strings")
    table(CREDITS, [where[t] if t is not None else 0 for t in credits], "credits")

    system = [t for x in lines("system.csv", SYSTEM_N) for t in five(x)]
    where = reserve(image, SYSTEM + 20 * SYSTEM_N, CONDITIONS, system, "system.strings")
    table(SYSTEM, [where[t] for t in system], "system")

    journal = lines("journal.csv", JOURNAL_N)
    texts = [t for x in journal for t in five(x)]
    where = reserve(image, JOURNAL + 32 * JOURNAL_N, DATABASE, texts, "journal.strings")
    codes, words = bytearray(), []
    for i, x in enumerate(journal):
        words.append(int(x["mark"]))
        for c in ("finished", "known"):
            code = expressions.assemble(x[c])
            if CONDITIONS + len(codes) + len(code) <= JOURNAL:
                words.append(CONDITIONS + len(codes))
                codes += code
            else:
                a = image.add(len(code), f"journal {i}, condition {c}")
                words.append(a)
                image.put(a, code, "journal.conditions")
        words += [where[t] for t in texts[5 * i:5 * i + 5]]
    image.put(CONDITIONS, codes.ljust(JOURNAL - CONDITIONS, b"\0"), "journal.conditions")
    table(JOURNAL, words, "journal")

    database = lines("characters.csv", DATABASE_N)
    texts = [five(x, "name_") + five(x, "text_") for x in database]
    where = reserve(image, DATABASE + 52 * DATABASE_N, SCENES, [t for x in texts for t in x], "database.strings")
    table(DATABASE, [m for x, t in zip(database, texts)
                     for m in (*(where[u] for u in t), int(x["sheet"]), int(x["portrait"]), int(x["kind"]))], "database")

    data = bytearray()
    for x in lines("items.csv", ITEMS_N):
        n = lambda c: int(x[c], 0)
        data += pack("<4B2H", *(n(c) for c in ITEM_COLUMNS[2:8]))
        for p in ("ground", "air"):
            data += pack("<4I", n(p + "_width"), n(p + "_height"), n(p + "_attributes"), image.external(x[p + "_image"]))
        data += pack("<4I", image.external(x["icon"]), image.external(x["image"]),
                     image.function(x["use"]), image.function(x["take"]))
    image.put(ITEMS, data, "items")

    names = [encode_text(x["name"]) for x in lines("languages.csv", 5)]
    words, block, start = [], bytearray(), LANGUAGE_NAMES + 20
    for t in names:
        words.append(start + len(block))
        block += t + b"\0"
    if len(block) > 0x2C:
        raise Error(f"languages.csv: {len(block)} bytes, at most 44")
    image.put(LANGUAGE_NAMES, pack("<5I", *words) + block.ljust(0x2C, b"\0"), "languages")


def read_scripts():
    """Sources in data/scripts: ({array: [entries]}, {command: description}, [(address, code)])."""
    arrays, commands, standalone = {}, {}, []
    for path in sorted(SCRIPTS.glob("*.txt")):
        lines, i, current = path.read_text(encoding="utf-8").split("\n"), 0, None

        def block():
            nonlocal i
            body, level = [], 1
            while level:
                if i >= len(lines):
                    raise Error("unclosed brace")
                x = lines[i].split("#")[0]
                i += 1
                level += x.count("{") - x.count("}")
                body.append(x)
            body[-1] = body[-1][:body[-1].rindex("}")]
            return expressions.assemble("\n".join(body))

        while i < len(lines):
            number, raw = i + 1, lines[i].split("#")[0].strip()
            i += 1
            if not raw:
                continue
            try:
                if m := re.fullmatch(r"script (s_\w+)", raw):
                    if m[1] in arrays:
                        raise Error(f"{m[1]} already exists")
                    current = arrays[m[1]] = []
                    continue
                if m := re.fullmatch(r"expression ([0-9a-f]{8}) \{", raw):
                    standalone.append((int(m[1], 16), block()))
                    continue
                m = re.fullmatch(r"(\d+): (end|see|compute|text|format|jump) (\w+)((?: \w+=\w+)*)( \{)?", raw)
                if not m or current is None:
                    raise Error(f"cannot parse: {raw}")
                if int(m[1]) != len(current):
                    raise Error(f"command {m[1]}, {len(current)} expected")
                kind, name, options = m[2], m[3], dict(x.split("=") for x in m[4].split())
                if kind == "end":
                    current.append(int(name))
                    continue
                current.append(name)
                if kind == "see":
                    continue
                if name in commands:
                    raise Error(f"{name} already exists")
                if name[:2] != ("t_" if kind in ("text", "format") else "c_"):
                    raise Error(f"{name}: use prefix t_ for a text, c_ otherwise")
                c = commands[name] = {"kind": kind, "next": int(options.pop("next"))}
                if kind == "jump":
                    c["to"], c["byte3"] = options.pop("to"), int(options.pop("byte3", 0))
                if options:
                    raise Error(f"unknown option: {', '.join(options)}")
                if (kind in ("compute", "format")) != bool(m[5]):
                    raise Error(f"brace {'missing' if not m[5] else 'not expected'} after {kind}")
                if m[5]:
                    c["code"] = block()
            except (ValueError, KeyError) as e:
                raise Error(f"{path.name}, line {number}: {e}") from None
    return arrays, commands, standalone


def build_scenes(image):
    arrays, commands, standalone = read_scripts()
    for a, code in standalone:
        if a == MAP_EXPRESSION and len(code) > 0xBB:
            raise Error(f"world_map.txt: {len(code)} bytes, at most 187")
        image.put(a, code, "world_map")
    dialogues = {x["name"]: x for x in read_csv(TEXT / "dialogues.csv")}
    places, stream, pos = {}, (DATA / "streams.bin").read_bytes(), 0
    for x in read_csv(DATA / "places.csv"):
        size, original = int(x["size"]), None
        if x["compressed"]:
            original = stream[pos:pos + size]
            pos += size
        places[x["name"]] = (int(x["address"], 16), size, bytes.fromhex(x["padding"]), original)
    addresses, contents = {}, {}

    def place(name, size):
        if name in places and size <= places[name][1] + len(places[name][2]):
            addresses[name] = places[name][0]
        else:
            addresses[name] = image.add(size, name)
        return addresses[name]

    # Texts: original stream if the text is unchanged, else plain, else compressed again.
    compressed_bits = {}
    for name, c in commands.items():
        if c["kind"] not in ("text", "format"):
            continue
        if name not in dialogues:
            raise Error(f"{name} missing from dialogues.csv")
        bits = 0
        for i, language in enumerate(LANGUAGES):
            key = f"{name}.{i}"
            try:
                t = encode_text(dialogues[name][language])
            except Error as e:
                raise Error(f"dialogues.csv, {name}, {language}: {e}") from None
            content = t + b"\0"
            _, size, padding, original = places.get(key, (0, 0, b"", None))
            if original:
                decoded = codec.decode(original + bytes(4), 0, 2048)[0]
                if decoded[:decoded.index(0)] == t:
                    content, bits = original, bits | 1 << i
            if content is not original and len(content) > size + len(padding) and len(content) <= 2048:
                short = codec.encode(content)
                if len(short) < len(content):
                    content, bits = short, bits | 1 << i
            contents[key] = content
            place(key, len(content))
        compressed_bits[name] = bits
    orphans = set(dialogues) - set(commands)
    if orphans:
        raise Error(f"dialogues without a command: {', '.join(sorted(orphans)[:5])}")

    for name, c in commands.items():
        place(name, {"compute": 3, "jump": 8}.get(c["kind"], 28) + len(c.get("code", b"")))
    for name, entries in arrays.items():
        place(name, 4 * len(entries))

    def address(name):
        if name not in addresses:
            raise Error(f"unknown name: {name}")
        return addresses[name]

    for name, c in commands.items():
        if c["kind"] == "compute":
            contents[name] = pack("<HB", c["next"], 0) + c["code"]
        elif c["kind"] == "jump":
            contents[name] = pack("<HBBI", c["next"], 3, c["byte3"], address(c["to"]))
        else:
            contents[name] = pack("<HBBI5I", c["next"], 1 if c["kind"] == "text" else 2,
                                  int(dialogues[name]["speaker"]), compressed_bits[name],
                                  *(addresses[f"{name}.{i}"] for i in range(5))) + c.get("code", b"")
    for name, entries in arrays.items():
        contents[name] = pack(f"<{len(entries)}I", *(e if isinstance(e, int) else address(e) for e in entries))

    # Bytes of the zone, in the order of the places. An abandoned place is filled with zeros.
    zone = bytearray()
    for name, (a, size, padding, _) in places.items():
        if a != SCENES + len(zone):
            raise Error(f"places.csv: {name} does not follow the previous one")
        total = size + len(padding)
        data = contents[name] if addresses.get(name) == a else b""
        zone += data + (padding if len(data) == size else bytes(total - len(data)))
    image.put(SCENES, zone, "scenes")
    for name, a in addresses.items():
        if a and (name not in places or a != places[name][0]):
            image.put(a, contents[name], name)


def build_rules(image):
    lines = [x.split("#")[0].strip() for x in (BEHAVIORS / "rules.txt").read_text(encoding="utf-8").split("\n")]
    addresses, rules, pos = {}, [], None
    for x in filter(None, lines):
        if m := re.fullmatch(r"address ([0-9a-f]{8})", x):
            pos = int(m[1], 16)
            continue
        m = re.fullmatch(r"(r_\w+): (\S+) (\S+) (\S+) \|\s*(\*?)(.*)", x)
        if not m or pos is None:
            raise Error(f"rules.txt: cannot parse: {x}")
        values = m[6].split()
        if m[5]:
            values.insert(0, str(len(values)))
        if m[1] in addresses:
            raise Error(f"rules.txt: {m[1]} already exists")
        addresses[m[1]] = pos
        rules.append((pos, m[1], (m[2], m[3], m[4]), values))
        pos += 12 + 4 * len(values)

    def rule(name):
        if name not in addresses:
            raise Error(f"unknown rule: {name}")
        return addresses[name]

    block, start, used = bytearray(), None, []
    for a, name, methods, values in rules + [(None, None, (), ())]:
        if start is not None and a != start + len(block):
            image.put(start, block, "rules")
            used.append((start, start + len(block)))
            block, start = bytearray(), None
        if a is None:
            break
        start = a if start is None else start
        block += pack("<3I", *(image.function(f) for f in methods))
        block += pack(f"<{len(values)}I", *(rule(v) if v.startswith("r_") else int(v) for v in values))
    pairs = read_csv(BEHAVIORS / "pairs.csv")
    if len(pairs) != RULES_N // 2:
        raise Error(f"pairs.csv: expected {RULES_N // 2} rows")
    image.put(RULES, b"".join(pack("<2I", rule(x["action"]), rule(x["reaction"])) for x in pairs), "rules.pairs")
    kinds = read_csv(BEHAVIORS / "enemy_types.csv")
    if len(kinds) != ENEMY_TYPES_N:
        raise Error(f"enemy_types.csv: expected {ENEMY_TYPES_N} rows")
    image.put(ENEMY_TYPES, b"".join(
        pack("<iii8BI", int(x["gain"]), int(x["hp"]), int(x["behavior"]),
             *(int(x[f"byte{k}"]) for k in range(12, 20)), rule(x["death"])) for x in kinds), "enemy_types")


def build_tables(image):
    tables = {}
    for x in (DATA / "tables.txt").read_text(encoding="utf-8").split("\n"):
        x = x.split("#")[0].split()
        if x and x[0] == "table":
            current = tables[x[1]] = (int(x[2], 16), [])
        elif x:
            current[1].append(image.function(x[0]) if x[0].startswith("fn_") else int(x[0], 0))
    for a, name, n, _ in TABLES:
        if name not in tables or len(tables[name][1]) != n:
            raise Error(f"tables.txt: {name}, {n} words expected")
        image.put(tables[name][0], pack(f"<{n}I", *tables[name][1]), name)
    forms = read_csv(DATA / "forms.csv")
    party = read_csv(DATA / "party.csv")
    if len(forms) != FORMS_N or len(party) != 6:
        raise Error("expected 22 rows in forms.csv and 6 rows in party.csv")
    line = lambda x: [int(v, 0) for v in list(x.values())[1:]]
    image.put(PLAYER_FORMS, b"".join(pack("<8B3I", *line(x)) for x in forms), "forms")
    image.put(PARTY, b"".join(pack("<4h2B3HiI4B", *line(x)) for x in party), "party")


def build(free=None):
    """Sorted [(address, data, name)], without reading the cartridge."""
    image = Image(free)
    build_fixed_texts(image)
    build_scenes(image)
    build_rules(image)
    build_tables(image)
    if image.missing:
        total = sum(t + 3 & ~3 for _, t in image.missing)
        raise Error(f"{len(image.missing)} elements no longer fit in their place, {total} free bytes "
                    "are needed: "
                    + "; ".join(f"{n} ({t} bytes)" for n, t in image.missing[:8]))
    image.chunks.sort()
    for (a, d, n), (b, _, m) in zip(image.chunks, image.chunks[1:]):
        if a + len(d) > b:
            raise Error(f"{n} and {m} overlap at {b:08x}")
    return image.chunks


if __name__ == "__main__":
    extract(codec.read_rom())
