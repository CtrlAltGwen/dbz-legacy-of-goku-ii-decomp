"""Build the cartridge image from the sources, without reading any ROM.

Each family (texts, sprites, maps, images, music, code) has a tools/<family>.py module whose build()
returns [(address, data, name)]. A build() with a `place` ([(start, end)]), `free` ((start, end)) or
`allocate` (allocate(size, name) -> address) parameter receives its family's free range, for data that
no longer fits in its original place.

    python3 tools/image.py    write build/rom.gba and build/coverage.csv
"""
import csv
import hashlib
import pickle
import re
import subprocess
import sys
from array import array
from bisect import bisect_right
from pathlib import Path

from codec import BASE

FAMILIES = ("texts", "sprites", "maps", "images", "music", "code")
SIZE = 0x1000000
END = 0x7D7DA8                       # end of the original data; 0xFF beyond
# Compiled modules use 0x800000 to 0x9E6930. Data that grows starts at 0xA00000.
ZONES = {f: (0xA00000 + i * 0x100000, 0xB00000 + i * 0x100000) for i, f in enumerate(FAMILIES)}
# Chunks built by two families. The second copy is not placed, but it must match the first one.
DUPLICATES = {"images": re.compile(r"screen-world-map-code"               # placed by texts
                                   r"|choice-cursor|sprite-four-images"   # placed by sprites
                                   r"|region-maps?-.*|palette-world"      # placed by maps
                                   r"|twinkle")}                          # placed by code


class Error(Exception):
    pass


# --- Modules ---

CALL = """import importlib, inspect, pickle, sys
sys.path.insert(0, "tools")
output, sys.stdout = sys.stdout.buffer, sys.stderr
build = importlib.import_module(sys.argv[1]).build
start, end = int(sys.argv[2]), int(sys.argv[3])
def allocate(size, name=""):
    global start
    a = start + 3 & ~3
    if a + size > end:
        raise ValueError(f"{name}: no free space left")
    start = a + size
    return a
options = dict(place=[(start, end)], free=(start, end), allocate=allocate)
known = inspect.signature(build).parameters
pickle.dump(list(build(**{k: v for k, v in options.items() if k in known})), output)
"""


def chunks():
    """Sorted [(start, data, family, name)]. Each module runs in its own process."""
    out = []
    for family in FAMILIES:
        start, end = ZONES[family]
        got = subprocess.run([sys.executable, "-B", "-c", CALL, family, str(BASE + start), str(BASE + end)],
                             stdout=subprocess.PIPE)
        if got.returncode:
            raise Error(f"{family}: build() failed")
        for address, data, name in pickle.loads(got.stdout):
            if data:
                out.append((address - BASE if address >= BASE else address, bytes(data), family, str(name)))
    return remove_duplicates(sorted(out, key=lambda m: m[0]))


def remove_duplicates(pieces):
    """Drop the DUPLICATES already placed by another family, after comparing them."""
    double = lambda m: m[2] in DUPLICATES and DUPLICATES[m[2]].fullmatch(m[3])
    others = [m for m in pieces if not double(m)]
    starts, out = [m[0] for m in others], list(others)
    for m in pieces:
        if not double(m):
            continue
        start, data, family, name = m
        i, at = bisect_right(starts, start) - 1, start
        seen = bytearray()
        while 0 <= i < len(others) and at < start + len(data):
            a, o = others[i][:2]
            if not a <= at < a + len(o):
                break
            part = o[at - a:start + len(data) - a]
            seen, at, i = seen + part, at + len(part), i + 1
        if seen != data[:len(seen)]:
            raise Error(f"{BASE + start:08X}: {family}:{name} and {others[bisect_right(starts, start) - 1][2]} "
                        "give two versions of the same bytes; edit both sources")
        if len(seen) < len(data):                    # alignment that the other family does not place
            out.append((at, data[len(seen):], family, name + " (end)"))
    return sorted(out, key=lambda m: m[0])


def check(pieces):
    """Reject chunks that overlap or leave the ROM."""
    faults, end, before = [], 0, None
    for m in pieces:
        start, data, family, name = m
        if start < 0 or start + len(data) > SIZE:
            faults.append(f"{family}:{name} outside the ROM ({BASE + start:08X})")
        if start < end:
            faults.append(f"{BASE + start:08X}-{BASE + min(end, start + len(data)):08X}: "
                          f"{before[2]}:{before[3]} and {family}:{name}")
        if start + len(data) > end:
            end, before = start + len(data), m
    if faults:
        raise Error(f"{len(faults)} chunks overlap or leave the ROM:\n  " + "\n  ".join(faults[:20]))


# --- Assembly ---

def gaps(pieces, end=SIZE):
    """Ranges that nothing claims."""
    out, at = [], 0
    for start, data, *_ in pieces:
        if start > at:
            out.append((at, start))
        at = max(at, start + len(data))
    return out + ([(at, end)] if at < end else [])


def assemble(pieces):
    """Complete image. Ranges freed by data that shrank stay at 0xFF."""
    check(pieces)
    rom = bytearray(b"\xff" * SIZE)
    for start, data, *_ in pieces:
        rom[start:start + len(data)] = data
    freed = [(BASE + a, BASE + min(b, END)) for a, b in gaps(pieces) if a < END]
    if freed:
        print(f"{sum(b - a for a, b in freed)} bytes freed in {len(freed)} ranges")
        starts = [a for a, _ in freed]
        words = array("I", bytes(rom))
        if sys.byteorder == "big":
            words.byteswap()
        for i, word in enumerate(words):
            if not word & 3 and starts[0] <= word < freed[-1][1] and word < freed[bisect_right(starts, word) - 1][1]:
                print(f"check this word, which points to a freed range: {BASE + i * 4:08X} -> {word:08X}")
    return bytes(rom)


def coverage(pieces, path=Path("build/coverage.csv")):
    """Write one row per run of chunks from the same family, and print a summary."""
    rows = []
    for start, data, family, name in pieces:
        if rows and rows[-1][2] == family and rows[-1][1] == start:
            rows[-1][1] += len(data)
            rows[-1][3] += 1
        else:
            rows.append([start, start + len(data), family, 1, name])
    rows += [[a, b, "free", 0, ""] for a, b in gaps(pieces)]
    with path.open("w", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["start", "end", "bytes", "family", "chunks", "first"])
        w.writerows([f"{BASE + a:08X}", f"{BASE + b:08X}", b - a, family, n, name]
                    for a, b, family, n, name in sorted(rows))
    for family in (*FAMILIES, "free"):
        mine = [r for r in rows if r[2] == family]
        print(f"  {family:8} {sum(r[1] - r[0] for r in mine):9} bytes in {len(mine)} ranges, "
              f"{sum(r[3] for r in mine)} chunks")


def main():
    Path("build").mkdir(exist_ok=True)
    try:
        pieces = chunks()
        rom = assemble(pieces)
    except Error as e:
        sys.exit(f"image.py: {e}")
    Path("build/rom.gba").write_bytes(rom)
    coverage(pieces)
    print(f"build/rom.gba: {len(rom)} bytes, sha256 {hashlib.sha256(rom).hexdigest()}")


if __name__ == "__main__":
    main()
