"""Images of the characters, shots and effects.

    python3 tools/sprites.py    extract assets/sprites and data/sprites from the cartridge

build() does not read the cartridge. Character pixels keep their original compressed bytes as long as
the sheet image is unchanged.
"""
import csv
import re
from pathlib import Path
from struct import iter_unpack, pack, unpack_from

from PIL import Image

import codec

ROOT = Path(__file__).resolve().parent.parent
ASSETS, DATA = ROOT / "assets/sprites", ROOT / "data/sprites"
BASE = 0x08000000
PALETTE = 0x086A87F8  # object colors, data of the images family
CHARACTERS, CHARACTER_COUNT = 0x08692E68, 150  # character n is at entry n - 7
CHARACTER_NAMES = 0x086D4114  # 52-byte database entries: English name at +0, character number at +40
DIRECTIONS = ("down", "up", "left", "right")

# Characters without a database entry (players, passers-by), named after their image and the forms at 0802A4E8.
# Characters missing here borrow all their images from another one and take its name.
NAMES = {
    10: "android-17-b", 15: "android-20-c", 16: "man-in-suit", 20: "bird", 27: "cell-inflated",
    42: "punching-bag", 43: "egg", 49: "frieza-cyborg", 53: "gohan-a", 54: "gohan-super-a", 55: "gohan-b",
    56: "gohan-c", 57: "gohan-d", 58: "gohan-super-b", 59: "gohan-super-c", 61: "goku-super",
    62: "goku-open-tunic", 66: "soldier-a", 67: "soldier-b", 104: "piccolo-b", 128: "trunks-a",
    131: "trunks-b", 132: "trunks-c", 133: "trunks-super-a", 134: "trunks-super-b", 135: "trunks-d",
    140: "vegeta-super",
}

# Effects: (name, address of the first image, count), with addresses used by the C code.
EFFECTS = [
    ("shot46-charge", 0x08303D44, 3), ("shot46-flight", 0x08305D68, 16), ("shot47", 0x08306F68, 6),
    ("beam48b-charge", 0x08307230, 3), ("beam48b-shot", 0x08307CD4, 32), ("ki-shot", 0x08308D54, 16),
    ("ki-shot-impact", 0x08308E14, 1), ("hit-flash", 0x08309B20, 4), ("puff", 0x0830AE50, 20),
    ("thrown-object", 0x0830B240, 3), ("beam48a-charge", 0x0830B4A4, 3), ("beam48a-shot", 0x0830BF48, 32),
    ("shot45-impact", 0x0830CCC8, 4), ("shot45", 0x0830CF38, 3), ("straight-shot", 0x0830D15C, 4),
    ("explosion", 0x0830DACC, 4), ("fan-flash", 0x0830E3FC, 3), ("fan", 0x08310020, 36),
    ("broken-object", 0x08310ED0, 4), ("beam49-charge", 0x08311100, 2), ("beam49-shot", 0x08311B18, 28),
    ("shot51-charge", 0x083126A8, 5), ("shot51-flight", 0x083126E4, 5), ("spark", 0x083127A0, 2),
    ("shot50-impact", 0x083134B8, 4), ("shot50", 0x08313BE8, 12), ("small-shot", 0x08313CF8, 2),
]
# Pixels without a `Frame` record: (sheet, address, width, height, count, compressed).
SINGLES = [
    ("item-flash", 0x08306FB0, 8, 8, 1, 0),     # map_objects.c, 64 bytes copied to VRAM
    ("actor-beam", 0x08307E54, 32, 8, 3, 0),    # actor.c, left and right directions
    ("actor-beam", 0x08308154, 8, 32, 3, 0),    # down and up directions
    ("cursor", 0x0802D550, 32, 96, 1, 1),       # actor.c, three 32 x 32 images
    ("four-images", 0x0802DA10, 16, 64, 1, 1),  # map_objects.c, four 16 x 16 images
]


# --- Pixels: tiles of 8 x 8 bytes, stored row by row ---

def to_rows(tiles, l, h):
    out = bytearray(l * h)
    for y in range(h):
        for tx in range(l // 8):
            s = ((y // 8) * (l // 8) + tx) * 64 + (y % 8) * 8
            out[y * l + tx * 8:y * l + tx * 8 + 8] = tiles[s:s + 8]
    return bytes(out)


def to_tiles(rows, l, h):
    out = bytearray(l * h)
    for y in range(h):
        for tx in range(l // 8):
            s = ((y // 8) * (l // 8) + tx) * 64 + (y % 8) * 8
            out[s:s + 8] = rows[y * l + tx * 8:y * l + tx * 8 + 8]
    return bytes(out)


def write_sheet(path, strips, palette):
    """strips: lists of (pixel record, tiles). Write sheet, x and y to each record."""
    y, places, width = 0, [], 8
    for strip in strips:
        x = 0
        for p, tiles in strip:
            p["sheet"], p["x"], p["y"] = path.relative_to(ASSETS).as_posix(), x, y
            places.append((p, tiles))
            x += p["width"]
        width = max(width, x)
        y += max(p["height"] for p, _ in strip)
    im = Image.new("P", (width, y), 0)
    im.putpalette(palette)
    for p, tiles in places:
        l, h = p["width"], p["height"]
        im.paste(Image.frombytes("P", (l, h), to_rows(tiles, l, h)), (p["x"], p["y"]))
    path.parent.mkdir(parents=True, exist_ok=True)
    im.save(path, transparency=0, optimize=False)


def write_csv(path, fields, rows):
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fields, lineterminator="\n")
        w.writeheader()
        w.writerows(rows)


def read_csv(name):
    with open(DATA / name, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


# OAM shape and size attributes for each object dimension.
SHAPES = {(8, 8): (0, 0), (16, 16): (0, 1), (32, 32): (0, 2), (64, 64): (0, 3),
          (16, 8): (1, 0), (32, 8): (1, 1), (32, 16): (1, 2), (64, 32): (1, 3),
          (8, 16): (2, 0), (8, 32): (2, 1), (16, 32): (2, 2), (32, 64): (2, 3)}


def dimensions(attributes):
    """Width and height displayed by the console, from bits 14-15 and 30-31."""
    return next(d for d, v in SHAPES.items() if v == (attributes >> 14 & 3, attributes >> 30))


# --- Extraction ---

class Reader:
    def __init__(self, rom):
        self.rom = rom

    def words(self, a, n):
        return unpack_from(f"<{n}I", self.rom, a - BASE)

    def text(self, a):
        o = a - BASE
        return self.rom[o:self.rom.index(0, o)].decode("latin1")

    def image(self, a):
        dx, dy, l, h, attributes, pixels = unpack_from("<bbBBII", self.rom, a - BASE)
        return dict(dx=dx, dy=dy, width=l, height=h, attributes=f"{attributes:08x}"), pixels


def colors(rom, remap=None):
    raw = [c for c, in iter_unpack("<H", rom[PALETTE - BASE:PALETTE - BASE + 512])]
    rgb = [tuple((c >> d & 31) * 255 // 31 for d in (0, 5, 10)) for c in raw]
    return [v for i in range(256) for v in rgb[remap[i] if remap else i]]


def character_names(reader):
    names, a = dict(NAMES), CHARACTER_NAMES
    while True:
        m = reader.words(a, 13)
        if not 0x086D4114 < m[0] < 0x086F0000 or m[10] >= 7 + CHARACTER_COUNT:
            return names
        names.setdefault(m[10], re.sub(r"[^a-z0-9]+", "-", reader.text(m[0]).lower()).strip("-"))
        a += 52


def extract_characters(reader):
    rom = reader.rom
    addresses = reader.words(CHARACTERS, CHARACTER_COUNT)
    assert len(set(addresses)) == CHARACTER_COUNT
    names = character_names(reader)
    first_images = [reader.words(a + 76, 1)[0] for a in addresses]
    for i in range(CHARACTER_COUNT):  # unnamed character: the one with the same idle animation
        if i + 7 not in names:
            names[i + 7] = next(names[j + 7] for j in range(CHARACTER_COUNT) if first_images[j] == first_images[i] and j + 7 in names)
    characters = []
    for i, a in enumerate(addresses):
        name = names[i + 7]
        data = rom[a - BASE:a - BASE + 12]
        characters.append(dict(name=f"{i + 7:03}-{name}", number=i + 7, address=a, tiles=data[0] | data[1] << 8,
                               rows=data[2], extent_x=data[3], extent_y=data[4],
                               remap=reader.words(a + 8, 1)[0]))
        assert not any(data[5:8])
    by_address = sorted(characters, key=lambda f: f["address"])

    remaps = {}
    for f in by_address:
        if f["remap"]:
            remaps.setdefault(f["remap"], f"remap-{f['name']}")
    bounds = set(addresses) | set(remaps)
    for f in characters:
        f["sequences"] = reader.words(f["address"] + 76, 4 * f["rows"])
        bounds |= set(f["sequences"]) - {0}

    sequences, pixels, animations, images = {}, {}, [], []
    for f in by_address:
        a, strips = f["remap"], []
        table = rom[a - BASE:a - BASE + 256] if a else None
        for n, p in enumerate(f["sequences"]):
            if not p or p in sequences:
                continue
            sequences[p] = f"{f['name']}/{n // 4:02}-{DIRECTIONS[n % 4]}"
            strip = []
            while True:  # the sequence stops at the next structure
                image, source = reader.image(p)
                if source not in pixels:
                    content, end = codec.block(rom, source - BASE)
                    assert len(content) == image["width"] * image["height"]
                    pixels[source] = dict(name=f"{f['name']}/{sum(len(r) for r in strips) + len(strip):03}",
                                          address=source, bytes=end - (source - BASE),
                                          width=image["width"], height=image["height"])
                    strip.append((pixels[source], content))
                images.append(dict(sequence=sequences[f["sequences"][n]], **image, pixels=pixels[source]["name"]))
                p += 12
                if p in bounds or not is_image(reader, p):
                    break
            if strip:
                strips.append(strip)
        if strips:
            write_sheet(ASSETS / "characters" / f"{f['name']}.png", strips, colors(rom, table))
    for f in characters:
        for row in range(f["rows"]):
            four = f["sequences"][4 * row:4 * row + 4]
            animations.append(dict(character=f["name"], row=row,
                                   **{d: sequences.get(p, "") for d, p in zip(DIRECTIONS, four)}))
    boxes = []
    for f in characters:
        b = unpack_from("<16i", rom, f["address"] - BASE + 12)
        boxes += [dict(character=f["name"], direction=d, left=b[4 * i], top=b[4 * i + 1], right=b[4 * i + 2],
                       bottom=b[4 * i + 3]) for i, d in enumerate(DIRECTIONS)]

    write_csv(DATA / "characters.csv",
              ["name", "number", "address", "tiles", "rows", "extent_x", "extent_y", "remap"],
              [{**{k: v for k, v in f.items() if k != "sequences"}, "address": f"{f['address']:08x}",
                "remap": remaps.get(f["remap"], "")} for f in characters])
    write_csv(DATA / "boxes.csv", ["character", "direction", "left", "top", "right", "bottom"], boxes)
    write_csv(DATA / "animations.csv", ["character", "row", *DIRECTIONS], animations)
    write_csv(DATA / "sequences.csv", ["name", "address"],
              [dict(name=n, address=f"{a:08x}") for a, n in sorted(sequences.items())])
    write_csv(DATA / "images.csv", ["sequence", "dx", "dy", "width", "height", "attributes", "pixels"], images)
    write_csv(DATA / "remaps.csv", ["name", "address", "table"],
              [dict(name=n, address=f"{a:08x}", table=rom[a - BASE:a - BASE + 256].hex(" "))
               for a, n in sorted(remaps.items())])
    return list(pixels.values())


def is_image(reader, p):
    """True if the record at p is an image: compressed pixels of the announced size."""
    image, source = reader.image(p)
    if not BASE <= source < BASE + len(reader.rom) - 8 or source & 3:
        return False
    kind, size = reader.words(source, 2)
    return kind == 1 and size == image["width"] * image["height"]


def extract_effects(reader):
    rom, pixels, images = reader.rom, {}, []
    for name, a, count in EFFECTS:
        for rank in range(count):
            image, source = reader.image(a + 12 * rank)
            assert image["width"] and image["height"]
            images.append(dict(effect=name, rank=rank, address=f"{a + 12 * rank:08x}", **image, pixels=source))
            # One start address serves images of different sizes. Keep the largest.
            p = pixels.setdefault(source, dict(effect=name, address=source, width=0, height=0))
            l, h = dimensions(int(image["attributes"], 16))
            if l * h > p["width"] * p["height"]:
                p.update(width=l, height=h)
    for name, a, l, h, count, compressed in SINGLES:
        for i in range(count):
            pixels[a + i * l * h] = dict(effect=name, address=a + i * l * h, width=l, height=h, compressed=compressed)
    groups = {}
    for a, p in sorted(pixels.items()):
        group = groups.setdefault(p.pop("effect"), [])
        p["bytes"] = p["width"] * p["height"]
        content = rom[a - BASE:a - BASE + p["bytes"]]
        if p.pop("compressed", 0):
            content, end = codec.block(rom, a - BASE)
            assert len(content) == p["bytes"]
            p["bytes"] = end - (a - BASE)
            p["format"] = 1
        else:
            p["format"] = "raw"
        group.append((p, content))
    for name, group in groups.items():
        strips = []
        for i, (p, content) in enumerate(group):
            p["name"] = f"{name}/{i:03}"
            if not strips or len(strips[-1]) == 8:
                strips.append([])
            strips[-1].append((p, content))
        write_sheet(ASSETS / "effects" / f"{name}.png", strips, colors(rom))
    for image in images:
        image["pixels"] = pixels[image["pixels"]]["name"]
    write_csv(DATA / "effects.csv",
              ["effect", "rank", "address", "dx", "dy", "width", "height", "attributes", "pixels"], images)
    return list(pixels.values())


def extract(rom):
    reader = Reader(rom)
    for folder in (ASSETS / "characters", ASSETS / "effects"):  # sheets from a previous extraction
        for f in folder.glob("*.png") if folder.exists() else ():
            f.unlink()
    pixels = extract_characters(reader)
    for p in pixels:
        p["format"] = 1
    pixels = sorted(pixels + extract_effects(reader), key=lambda p: p["address"])
    raw = bytearray()
    for p in pixels:
        p["origin"] = ""
        if p["format"] == 1:
            p["origin"] = len(raw)
            raw += rom[p["address"] - BASE:p["address"] - BASE + p["bytes"]]
        p["address"] = f"{p['address']:08x}"
    (DATA / "pixels.bin").write_bytes(raw)
    write_csv(DATA / "pixels.csv", ["name", "address", "format", "bytes", "origin", "width", "height",
                                    "sheet", "x", "y"], pixels)


# --- Build ---

def image_data(i, address):
    l, h, attributes = int(i["width"]), int(i["height"]), int(i["attributes"], 16)
    # Eight original effect images have swapped width and height. Only the area matters here.
    true_size = dimensions(attributes)
    if l * h != true_size[0] * true_size[1]:
        raise ValueError(f"image {i['pixels']}: attributes {attributes:08x} do not match {l} x {h}")
    return pack("<bbBBII", int(i["dx"]), int(i["dy"]), l, h, attributes, address)


def compress(tiles):
    """Complete block {format, size, content}. Format 0 (raw) is read by draw_actor."""
    block = codec.encode_block(tiles)
    if len(block) < 8 + len(tiles):
        return block
    return pack("<II", 0, len(tiles)) + tiles


def build(allocate=None):
    """Sorted [(address, data, name)]. `allocate(size, name) -> address` places edited images that
    became too large, and the pointers follow."""
    output, addresses, sheets, too_large = [], {}, {}, []
    original = (DATA / "pixels.bin").read_bytes()
    pixels = {p["name"]: p for p in read_csv("pixels.csv")}
    for name, p in pixels.items():
        if p["sheet"] not in sheets:
            im = Image.open(ASSETS / p["sheet"])
            if im.mode != "P":
                raise ValueError(f"{p['sheet']}: the image must stay indexed")
            sheets[p["sheet"]] = im
        l, h, x, y = (int(p[k]) for k in ("width", "height", "x", "y"))
        im = sheets[p["sheet"]]
        if x + l > im.width or y + h > im.height:
            raise ValueError(f"{p['sheet']}: sheet too small")
        tiles = to_tiles(im.crop((x, y, x + l, y + h)).tobytes(), l, h)
        a, place = int(p["address"], 16), int(p["bytes"])
        if p["format"] == "raw":
            block = tiles
        else:
            block = original[int(p["origin"]):int(p["origin"]) + place]
            if codec.block(block + bytes(8), 0)[0] != tiles:
                block = compress(tiles)
                if len(block) > place:
                    if not allocate or p["name"].startswith(("cursor/", "four-images/")):
                        too_large.append(f"{name}: {len(block)} bytes for {place}")
                        continue
                    a = allocate(len(block), f"pixels {name}")
                    output.append((int(p["address"], 16), bytes(place), f"space freed by {name}"))
                else:
                    block += bytes(place - len(block))
        addresses[name] = a
        output.append((a, block, f"pixels {name}"))
    if too_large:
        raise ValueError("edited images too large for their place:\n  " + "\n  ".join(too_large))

    for i in read_csv("effects.csv"):
        output.append((int(i["address"], 16), image_data(i, addresses[i["pixels"]]), f"effect {i['effect']}/{i['rank']}"))
    output.append((0x08303D3C, bytes(8), "eight zero bytes after shot46-charge"))

    content = {}
    for i in read_csv("images.csv"):
        p = pixels[i["pixels"]]
        if (i["width"], i["height"]) != (p["width"], p["height"]):
            raise ValueError(f"{i['sequence']}: size differs from {p['name']}")
        content.setdefault(i["sequence"], bytearray()).extend(image_data(i, addresses[i["pixels"]]))
    for l in read_csv("sequences.csv"):
        addresses[l["name"]] = int(l["address"], 16)
        output.append((addresses[l["name"]], bytes(content[l["name"]]), f"list {l['name']}"))
    for d in read_csv("remaps.csv"):
        table = bytes.fromhex(d["table"])
        if len(table) != 256 or table[0]:
            raise ValueError(f"{d['name']}: expected 256 bytes, starting with zero")
        addresses[d["name"]] = int(d["address"], 16)
        output.append((addresses[d["name"]], table, d["name"]))

    boxes, rows = {}, {}
    for b in read_csv("boxes.csv"):
        boxes.setdefault(b["character"], []).extend(int(b[k]) for k in ("left", "top", "right", "bottom"))
    for l in read_csv("animations.csv"):
        rows.setdefault(l["character"], []).extend(addresses[l[d]] if l[d] else 0 for d in DIRECTIONS)
    table = []
    for f in read_csv("characters.csv"):
        pointers = rows[f["name"]]
        if len(pointers) != 4 * int(f["rows"]):
            raise ValueError(f"character {f['name']}: wrong number of animation rows")
        data = pack("<HBBB3xI16i", int(f["tiles"]), int(f["rows"]), int(f["extent_x"]), int(f["extent_y"]),
                    addresses[f["remap"]] if f["remap"] else 0, *boxes[f["name"]])
        a = int(f["address"], 16)
        table.append((int(f["number"]), a))
        output.append((a, data + pack(f"<{len(pointers)}I", *pointers), f"character {f['name']}"))
    assert [n for n, _ in table] == list(range(7, 7 + len(table)))
    output.append((CHARACTERS, pack(f"<{len(table)}I", *(a for _, a in table)), "character table"))

    output.sort()
    for (a, o, n), (b, _, m) in zip(output, output[1:]):
        if a + len(o) > b:
            raise ValueError(f"overlap at {b:08x}: {n} and {m}")
    return output


if __name__ == "__main__":
    extract(codec.read_rom())
