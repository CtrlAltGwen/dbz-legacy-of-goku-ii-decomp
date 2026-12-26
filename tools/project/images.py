"""Still images and interface: screens, portraits, items, menus, region maps, fonts.

    python3 tools/images.py    extract assets/images and data/images from the cartridge

Sources read by build():
  data/images/resources.csv      one row per image, palette, cell map or font: address, shape, file
  data/images/tables.txt         descriptor tables, with pointers written by name
  data/images/region_maps.txt    region maps (areas, cells, pieces, records), same syntax
  data/images/original.bin       original bytes of the images, cells and palettes
  assets/images/                 indexed PNG files, with palettes, cell maps and fonts in CSV
assets/images/region_maps/previews/ shows the assembled region maps. The build does not read it.
"""
import csv
import struct
from pathlib import Path

from PIL import Image

import codec

ROOT = Path(__file__).resolve().parent.parent
BASE = codec.BASE
DATA, ASSETS = ROOT / "data/images", ROOT / "assets/images"
FIELDS = ["address", "name", "storage", "shape", "width", "height", "views", "bytes", "palette",
          "file", "x", "y", "place", "origin", "length"]
# storage: "block" header (format, size) then stream; "stream" without header; "raw"; "sized"
#          16-bit width and height, then pixels.
# shape:   "rows" pixels row by row; "tiles" views side by side, each made of 8 × 8 tiles;
#          "cells" halfwords in CSV; "palette" BGR555; "palette24" red, green, blue; "font".

DATABASE, MENU, SPRITES = "palette-database", "palette-menus", "palette-sprites"
PALETTES = {DATABASE: 0x086a83f8, MENU: 0x086a85f8, SPRITES: 0x086a87f8}
FONTS = {"font-text": 0x08693614, "font-numbers": 0x08694422, "font-labels": 0x086946f8,
         "font-titles": 0x08694a54, "font-menus": 0x08695dd0, "font-error": 0x087d5630}
ITEMS, PORTRAITS, ATLAS = 0x08696bc8, 0x086a97f8, 0x08303af4


# --- Pixels ---------------------------------------------------------------------------------------

def to_rows(data, width, height, views=1):
    """Views of 8 × 8 tiles stored one after another -> pixels row by row, views side by side."""
    total = width * views
    output, at = bytearray(total * height), 0
    for v in range(views):
        for y in range(0, height, 8):
            for x in range(v * width, (v + 1) * width, 8):
                for k in range(8):
                    p = (y + k) * total + x
                    row = data[at:at + 8]
                    output[p:p + len(row)] = row
                    at += 8
    return bytes(output)


def to_tiles(pixels, width, height, views=1):
    total = width * views
    return b"".join(pixels[(y + k) * total + x:(y + k) * total + x + 8]
                    for v in range(views) for y in range(0, height, 8)
                    for x in range(v * width, (v + 1) * width, 8) for k in range(8))


def colors(data):
    """BGR555 palette -> list of 8-bit triplets, as a PNG stores them."""
    output = []
    for (v,) in struct.iter_unpack("<H", data):
        output.append(tuple(c << 3 | c >> 2 for c in (v & 31, v >> 5 & 31, v >> 10 & 31)))
    return output + [(0, 0, 0)] * (256 - len(output))


def flatten(palette):
    return [c for triplet in palette for c in triplet]


# --- Text tables ----------------------------------------------------------------------------------

def read_tables(text):
    """[(address, name, rows)]. A table starts with "@address name"."""
    tables = []
    for number, row in enumerate(text.splitlines(), 1):
        row = row.split("#")[0].split()
        if not row:
            continue
        if row[0][0] == "@":
            tables.append((int(row[0][1:], 16), row[1], []))
        else:
            tables[-1][2].append((number, row))
    return tables


def all_tables():
    return [t for f in ("tables.txt", "region_maps.txt") for t in read_tables((DATA / f).read_text("utf-8"))]


def assemble(rows, names):
    """"=name" or "=name+n": address; "h:n", "b:n": 16 and 8 bits; "code:n": game function;
    "cells …" (halfwords) and "bytes …" lines in hexadecimal; any other number takes 32 bits."""
    output = bytearray()
    for number, words in rows:
        try:
            if words[0] == "cells":
                output += b"".join(struct.pack("<H", int(m, 16)) for m in words[1:])
                continue
            if words[0] == "bytes":
                output += bytes.fromhex("".join(words[1:]))
                continue
            if words[0] == "align":
                output += bytes(-len(output) % 4)
                continue
            for m in words:
                if m[0] == "=":
                    name, _, offset = m[1:].partition("+")
                    if name not in names:
                        raise ValueError(f"unknown name: {name}")
                    output += struct.pack("<I", names[name] + int(offset or "0", 0))
                elif m[:5] == "code:":
                    output += struct.pack("<I", int(m[5:], 16))
                elif m[:2] == "h:":
                    output += struct.pack("<H", int(m[2:], 0) & 0xffff)
                elif m[:2] == "b:":
                    output += struct.pack("<B", int(m[2:], 0) & 0xff)
                else:
                    output += struct.pack("<I", int(m, 0) & 0xffffffff)
        except (ValueError, struct.error) as e:
            raise ValueError(f"line {number}: {e}") from None
    return bytes(output)


# --- Build ----------------------------------------------------------------------------------------

class Source:
    """Resource files, each read once."""

    def __init__(self):
        with open(DATA / "resources.csv", newline="", encoding="utf-8") as f:
            self.rows = list(csv.DictReader(f, delimiter=";"))
        for r in self.rows:
            r["address"] = int(r["address"], 16)
            for c in ("width", "height", "views", "bytes", "x", "y", "place", "origin", "length"):
                r[c] = int(r[c] or 0)
        self.original = (DATA / "original.bin").read_bytes()
        self.images, self.palettes = {}, {}
        for r in self.rows:
            if r["shape"] == "palette":
                current = colors(read_palette(ASSETS / r["file"]))
                self.palettes[r["name"]] = [current, colors(self.original_data(r))]
        for r in self.rows:  # a sheet has a single palette
            if r["file"].endswith(".png") and r["shape"] != "font":
                self.images.setdefault(r["file"], r["palette"])

    def original_data(self, r):
        return self.original[r["origin"]:r["origin"] + r["length"]]

    def image(self, file):
        """(width, indices or None, triplets) of a sheet."""
        if isinstance(self.images[file], str):
            im = Image.open(ASSETS / file)
            known = self.palettes[self.images[file]]
            indices = None
            if im.mode == "P":
                p = (im.getpalette("RGB") + [0] * 768)[:768]
                if any(p == flatten(c) for c in known):
                    indices = im.tobytes()
            rgb = None if indices else im.convert("RGB").tobytes()
            self.images[file] = (im.width, im.height, indices, rgb, known[0])
        return self.images[file]

    def pixels(self, r, before):
        """Indices of a resource. In a PNG whose palette changed, each pixel is found by its color:
        the original index if it has the same color, else the first one that has it."""
        total, height = r["width"] * r["views"], r["height"]
        width, sheet_height, indices, rgb, palette = self.image(r["file"])
        if r["x"] + total > width or r["y"] + height > sheet_height:
            raise ValueError(f"{r['file']}: image too small for {r['name']}")
        starts = [(r["y"] + y) * width + r["x"] for y in range(height)]
        if indices:
            return b"".join(indices[d:d + total] for d in starts)
        rank = {}
        for i, c in enumerate(palette):
            rank.setdefault(c, i)
        output = bytearray()
        for y, d in enumerate(starts):
            for x in range(total):
                c = tuple(rgb[3 * (d + x):3 * (d + x) + 3])
                if palette[before[len(output)]] == c:
                    output.append(before[len(output)])
                elif c in rank:
                    output.append(rank[c])
                else:
                    raise ValueError(f"{r['file']}: color {c} missing from {r['palette']} at "
                                     f"({r['x'] + x}, {r['y'] + y})")
        return bytes(output)


def read_palette(path):
    output = b""
    with open(path, newline="", encoding="utf-8") as f:
        for l in csv.DictReader(f, delimiter=";"):
            r, g, b = int(l["red"]), int(l["green"]), int(l["blue"])
            if max(r, g, b) > 31 or min(r, g, b) < 0:
                raise ValueError(f"{path.name}: component outside 0 to 31, index {l['index']}")
            output += struct.pack("<H", r | g << 5 | b << 10 | int(l["bit15"]) << 15)
    return output


def read_palette24(path):
    with open(path, newline="", encoding="utf-8") as f:
        return bytes(int(l[c]) for l in csv.DictReader(f, delimiter=";") for c in ("red", "green", "blue"))


def read_cells(path):
    with open(path, newline="", encoding="utf-8") as f:
        return b"".join(struct.pack("<H", int(c, 16)) for l in csv.reader(f, delimiter=";") for c in l)


def read_font(path):
    """PNG of 16 × 16 letters and CSV (code, width, same letter as) -> font bytes.
    256 letter ranks as halfwords, then for each letter: width, one 16-bit column per pixel, zero."""
    im = Image.open(path).convert("L")
    step, points = im.width // 16, im.load()
    ranks, sequence = [0] * 256, []
    with open(path.with_suffix(".csv"), newline="", encoding="utf-8") as f:
        rows = list(csv.DictReader(f, delimiter=";"))
    for l in rows:
        code, width = int(l["code"], 16), int(l["width"])
        if width >= step:
            raise ValueError(f"{path.name}: letter {code:02x} too wide ({width}, {step - 1} at most)")
        ranks[code] = 256 + len(sequence)
        x, y = code % 16 * step, code // 16 * 16
        sequence += [width] + [sum(1 << k for k in range(16) if points[x + i, y + k] > 127)
                               for i in range(width)] + [0]
    for l in rows:
        for c in l["also"].split():
            ranks[int(c, 16)] = ranks[int(l["code"], 16)]
    return struct.pack(f"<{256 + len(sequence)}H", *ranks, *sequence)


def resource_data(source, r):
    path, shape, storage = ASSETS / r["file"], r["shape"], r["storage"]
    if shape == "palette":
        return read_palette(path)
    if shape == "palette24":
        return read_palette24(path)
    if shape == "font":
        return read_font(path)
    original = source.original_data(r)
    if storage == "block":
        before = codec.block(original, 0)[0]
    elif storage == "stream":
        before = codec.decode(original)[0]
    else:
        before = original[4:] if storage == "sized" else original
    if shape == "cells":
        data = read_cells(path)
        if len(data) != r["bytes"]:
            raise ValueError(f"{r['file']}: {len(data)} bytes of cells instead of {r['bytes']}")
    else:
        view_shape = r["width"], r["height"], r["views"]
        rows_before = to_rows(before, *view_shape) if shape == "tiles" else before
        data = source.pixels(r, rows_before)
        if shape == "tiles":
            data = to_tiles(data, *view_shape)[:r["bytes"]]
    if storage == "raw":
        return data
    if storage == "sized":
        return struct.pack("<HH", r["width"], r["height"]) + data
    if data == before:
        return original  # unchanged result: original bytes
    if storage == "stream":
        return codec.encode(data)
    return struct.pack("<iI", struct.unpack_from("<i", original)[0] or 1, len(data)) + codec.encode(data)


def addresses(source=None, tables=None):
    """{name: address} for the whole family."""
    source, tables, names = source or Source(), tables or all_tables(), {}
    for address, name in [(r["address"], r["name"]) for r in source.rows] + [t[:2] for t in tables]:
        if name in names:
            raise ValueError(f"duplicate name: {name}")
        names[name] = address
    return names


def build():
    """Sorted [(address, data, name)], without reading the cartridge."""
    source, tables = Source(), all_tables()
    names, chunks = addresses(source, tables), []
    for r in source.rows:
        data = resource_data(source, r)
        if len(data) > r["place"]:
            raise ValueError(f"{r['name']}: {len(data)} bytes, {r['place']} available at {r['address']:08x}")
        chunks.append((r["address"], data.ljust(r["place"], b"\0"), r["name"]))
    chunks += [(address, assemble(rows, names), name) for address, name, rows in tables]
    chunks.sort()
    for (a, o, n), (b, _, m) in zip(chunks, chunks[1:]):
        if a + len(o) > b:
            raise ValueError(f"{n} ({len(o)} bytes at {a:08x}) overlaps {m} ({b:08x})")
    return chunks


# --- Extraction -----------------------------------------------------------------------------------

class Survey:
    """Resources and tables found by following the game's addresses."""

    def __init__(self, rom):
        self.rom, self.resources, self.names, self.tables = rom, [], {}, []

    def word(self, address):
        return struct.unpack_from("<I", self.rom, address - BASE)[0]

    def words(self, address, n, shape="I"):
        return struct.unpack_from(f"<{n}{shape}", self.rom, address - BASE)

    def add(self, address, name, storage, shape, width, height, sheet, palette=MENU, views=1, data=0):
        if address in self.names:  # shared image: the first one is enough
            return
        at, size = address - BASE, data or width * height * views
        if storage == "block":
            content, end = codec.block(self.rom, at)
        elif storage == "stream":
            content, end = codec.decode(self.rom, at)
        elif storage == "sized":
            assert struct.unpack_from("<HH", self.rom, at) == (width, height), name
            content, end = self.rom[at + 4:at + 4 + size], at + 4 + size
        else:
            content, end = self.rom[at:at + size], at + size
        assert len(content) == size, f"{name}: {len(content)} bytes, {size} expected"
        self.names[address] = name
        self.resources.append(dict(
            address=address, name=name, storage=storage, shape=shape, width=width, height=height, views=views,
            bytes=size, palette=palette, file=sheet, x=0, y=0, place=end - at, content=content,
            raw=b"" if shape in ("font", "palette24") else self.rom[at:end]))

    def table(self, address, name, rows, comment=""):
        """rows: templates, one per row, where "p" is a pointer, "w" a number, "x" a number written
        in hexadecimal, "f" a function, "h" 16 bits and "b" 8 bits."""
        text, at = ([f"# {comment}"] if comment else []) + [f"@{address:08x} {name}"], address - BASE
        for template in rows:
            words = []
            for letter in template:
                shape = {"h": "h", "b": "B", "w": "i"}.get(letter, "I")
                v, = struct.unpack_from("<" + shape, self.rom, at)
                at += struct.calcsize(shape)
                if letter == "p" and v:
                    words.append(("=", v))
                else:
                    words.append({"h": f"h:{v}", "b": f"b:{v}", "x": f"0x{v:08x}", "f": f"code:{v:08x}" if v else "0"}
                                 .get(letter, str(v)))
            text.append(words)
        self.names[address] = name
        self.tables.append((address, text))
        return at + BASE

    def write_tables(self, tables):
        output = []
        for _, text in sorted(tables, key=lambda t: t[0]):
            for row in text:
                if isinstance(row, str):
                    output.append(row)
                else:
                    output.append("    " + " ".join(m if isinstance(m, str) else "=" + self.names[m[1]]
                                                    for m in row))
            output.append("")
        return "\n".join(output)


def states(r, address, name, width, height, sheet, palette=MENU):
    """List of streams without header, as "count, pointers"."""
    n = r.word(address)
    for i, a in enumerate(r.words(address + 4, n)):
        r.add(a, f"{name}-{i}", "stream", "rows", width, height, sheet, palette)
    r.table(address, name, ["w"] + ["p" * n])


def survey_screens(r):
    for a, name, palette in ((0x0802b5f0, "screen-database", DATABASE), (0x0802bcd4, "screen-database-entry", DATABASE),
                             (0x0869a318, "screen-atari", MENU), (0x0869a654, "screen-funimation", MENU),
                             (0x0869aea0, "screen-legal-notices", MENU), (0x0869ba70, "screen-webfoot", MENU),
                             (0x0869c570, "screen-main-menu", MENU)):
        r.add(a, name, "block", "rows", 240, 160, f"screens/{name.removeprefix('screen-')}.png", palette)
    r.add(0x0802c310, "screen-world-map", "block", "tiles", 208, 128, "screens/world-map.png", DATABASE)
    # Expression run after the world map (08010EC0).
    expression(r, 0x0802c254, "screen-world-map-code", r.tables)


def survey_menus(r):
    menu, sprite = "menus/elements.png", "menus/sprites.png"
    A = r.add
    A(0x0869c4d0, "menu-grid", "block", "rows", 16, 16, menu)
    A(0x0869c50c, "menu-character-frame", "block", "rows", 176, 56, menu)
    A(0x0869ff40, "menu-scrolling-background", "block", "rows", 128, 128, menu)
    A(0x086a0ed0, "menu-bar", "block", "rows", 75, 8, menu)
    A(0x086a2f00, "menu-button-background", "block", "rows", 32, 24, menu)
    A(0x086a31c0, "menu-left-tab", "block", "rows", 20, 16, menu)
    A(0x086a3204, "menu-right-tab", "block", "rows", 20, 16, menu)
    A(0x086a3244, "menu-selected-box", "block", "rows", 16, 16, menu)
    A(0x086a3278, "menu-box", "block", "rows", 16, 16, menu)
    A(0x086a32a8, "menu-stats-page", "block", "rows", 208, 88, menu)
    A(0x086a32ec, "menu-page-frame", "block", "rows", 216, 8, menu)
    A(0x086a33cc, "menu-save-frame", "block", "rows", 32, 32, menu)
    A(0x086a3ff4, "menu-question-background", "block", "rows", 152, 64, menu)
    A(0x086a45c0, "menu-page", "block", "rows", 208, 88, menu)
    A(0x086a47a0, "menu-bottom-background", "block", "rows", 16, 24, menu)
    A(0x086a47c4, "menu-top-background", "block", "rows", 16, 24, menu)
    A(0x086a7e4c, "menu-technique-frame", "block", "rows", 20, 10, menu)
    A(0x08696940, "menu-choice-mark", "sized", "rows", 8, 8, menu)
    A(0x086a0f14, "note-finished", "raw", "rows", 16, 16, menu)
    for i, a in enumerate(r.words(0x0802b194, 3)):
        A(a, f"note-{i}", "raw", "rows", 16, 16, menu)
    for i, a in enumerate(r.words(0x0802b150, 10)):
        A(a, f"tab-{'before' if i < 5 else 'after'}-{i % 5}", "block", "rows", 32, 16, menu)
    for i, a in enumerate(r.words(0x0802b2c4, 10)):
        A(a, f"technique-{i // 2}-{i % 2}", "block", "rows", 18, 8, menu)
    r.table(0x0802b150, "tabs-before", ["ppppp"], "Tab strips before and after the selected tab (0800A862).")
    r.table(0x0802b164, "tabs-after", ["ppppp"])
    r.table(0x0802b194, "notes", ["ppp"], "Marks of the current notes (0800B4FC).")
    r.table(0x0802b2c4, "techniques", ["pp"] * 5, "Images of the two techniques of each character (0800E11C).")

    # Main menu and save markers: count, then images.
    states(r, 0x086a1f98, "marker-main", 32, 32, "menus/markers.png")
    for i, a in enumerate(r.words(0x0802b260, 3)):
        states(r, a, f"marker-save-{i}", 16, 16, "menus/markers.png")
    for i, a in enumerate((0x086a1fbc, 0x086a24ac, 0x086a29d0)):
        A(a, f"marker-fixed-{i}", "block", "rows", 16, 16, "menus/markers.png")
    r.table(0x0802b260, "markers-save", ["ppp"], "Marker animation of each row (0800CBA2).")

    # Buttons: images, width, height, keys. The last two belong to the database, with another palette.
    for i in range(12):
        a, width, height, _ = r.words(0x0802b2f8 + 16 * i, 4)
        if a:
            records = i >= 10
            states(r, a, f"button-{i:02d}", width, height,
                   "menus/database-buttons.png" if records else "menus/buttons.png", DATABASE if records else MENU)
    r.table(0x0802b2f8, "buttons", ["pwwx"] * 12, "Buttons: images, width, height, keys (0800EBBC).")
    states(r, 0x086a40e0, "cursor", 8, 16, "menus/buttons.png")
    states(r, 0x086a42b4, "slider", 96, 24, "menus/buttons.png")

    # Scenes with two buttons (0800EF7A), database palette.
    records = "menus/scene.png"
    A(0x0802b3d4, "scene-tiles", "block", "tiles", 176, 8, records, DATABASE)
    A(0x0802b50c, "scene-corner", "raw", "tiles", 8, 8, records, DATABASE)
    A(0x0802b558, "scene-button-background-1", "block", "rows", 32, 24, records, DATABASE)
    A(0x0802b59c, "scene-button-background-2", "block", "rows", 32, 24, records, DATABASE)
    A(0x0802b468, "scene-cells", "block", "cells", 32, 32, "cells/scene.csv", "", data=2048)
    A(0x0802b00c, "pages-cells-before", "block", "cells", 32, 20, "cells/pages-before.csv", "", data=1280)
    A(0x0802b08c, "pages-cells-middle", "block", "cells", 32, 20, "cells/pages-middle.csv", "", data=1280)
    r.table(0x0802b54c, "scene-button-backgrounds", ["ppp"], "Background of each scene button (0800F558).")

    # Interface sprites.
    def sprites(a, name, width, height, views=1, storage="raw", shape="tiles"):
        A(a, name, storage, shape, width, height, sprite, SPRITES, views)
    for i, a in enumerate(r.words(0x0802db4c, 4)):
        sprites(a, f"window-{i}", 160, 64, 1, "block", "rows")
    sprites(0x08693590, "panel", 144, 40, 1, "block", "rows")
    sprites(0x086935f0, "banner", 240, 16, 1, "block", "rows")
    sprites(0x08696984, "menu-character-shadow", 16, 32)
    sprites(0x08696b84, "panel-mark", 8, 8, 1, "sized", "rows")
    sprites(0x0802baa8, "arrows-vertical", 8, 8, 4)
    sprites(0x0802bba8, "arrows-horizontal", 8, 8, 4)
    sprites(0x0802c144, "arrows-database", 8, 8, 4)
    sprites(0x0802d030, "map-arrows-vertical", 16, 8, 4)
    sprites(0x0802d230, "map-arrows-horizontal", 8, 16, 4)
    sprites(0x0802d438, "map-marker", 8, 8, 4)
    sprites(0x0802d550, "choice-cursor", 32, 32, 3, "block")
    sprites(0x0802da10, "sprite-four-images", 16, 16, 4, "block")
    sprites(0x0802df2c, "flight-marker", 8, 8)
    sprites(0x0802df70, "flight-center", 8, 8)
    sprites(0x087d7b48, "twinkle", 8, 8, 8)  # in the block copied to IWRAM at startup (03000C1C)
    r.table(0x0802db4c, "windows", ["pppp"], "Dialogue window frame by style (0801C028).")
    r.table(0x0802d010, "map-arrows", ["xp"] * 2 + ["xp"] * 2, "Region map arrows: attributes, images (08016774).")
    # Both arrows of an axis share their images.
    gauges = "menus/gauges.png"
    A(0x086c4e7c, "gauge-enemy", "raw", "tiles", 32, 8, gauges, SPRITES, 2)
    A(0x086c507c, "gauges-left", "raw", "tiles", 32, 16, gauges, SPRITES)
    A(0x086c527c, "gauges-right", "raw", "tiles", 16, 16, gauges, SPRITES)
    for i in list(range(14)):
        for k, a in enumerate(r.words(0x0802a76c + 16 * i, 2)):
            A(a, f"gauge-technique-{i:02d}-{k}", "raw", "tiles", 32, 16, gauges, SPRITES)
    r.table(0x0802a76c, "gauge-techniques", ["ppff"] * 14,
            "Technique image in the gauges: ready, unavailable, condition, command (0801D612).")


def survey_settings(r):
    """Small layout tables of the interface."""
    T = r.table
    T(0x0802b1cc, "options-rows", ["bbhww"] * 6, "Option menu rows: alignment, text, x, y (0800BCE4).")
    T(0x0802b244, "save-icon-frame", ["wwww"])
    T(0x0802b254, "save-cell-maps", ["xxx"], "Cell maps of the three rows (0800CCD0).")
    T(0x0802b294, "technique-names", ["ww"], "First texts: names, then technique descriptions.")
    T(0x0802b29c, "technique-texts", ["ww"])
    T(0x0802b2a4, "stats-portrait", ["wwww"])
    T(0x0802b2b4, "stats-boxes", ["wwww"])
    T(0x0802d538, "map-marker-bounds", ["wwww"])
    T(0x0802d724, "arrows-attributes", ["xxxx"], "Attributes of the four database arrows (08016FA8).")
    T(0x0802dadc, "number-zone", ["wwww"])
    T(0x0802db40, "window-tints", ["b" * 12], "Tints of the last nine letters written (0801BDC2), then alignment.")
    T(0x0802db60, "gauge-enemy-points", ["wwww"] * 60, "Pixels to erase per step: enemy bar (0801C3C4).")
    T(0x0802dfe8, "gauge-health-points", ["wwww"] * 48, "Pixels to erase per step: health, ki, experience, counter (0801D612).")
    T(0x0802e2e8, "gauge-ki-points", ["wwww"] * 49)
    T(0x0802e5f8, "gauge-experience-points", ["ww"] * 69)
    T(0x0802e820, "gauge-counter-points", ["w" * 10] * 2)
    T(0x0802e870, "gauge-counter-numbers", ["wwwww"])
    T(0x0802e884, "gauge-flash", ["b" * 12], "Flash colors when the level changes, then alignment.")


def survey_items(r):
    """Images used by the fifty item records, whose table belongs to the text family."""
    for n in range(50):
        f = r.words(ITEMS + 56 * n + 8, 10)
        for (width, height, _, a), spot in ((f[0:4], "ground"), (f[4:8], "air")):
            if a:
                r.add(a, f"item-{n:02d}-{spot}", "block", "rows", width, height, "items/map.png", SPRITES)
        if f[8]:
            r.add(f[8], f"item-{n:02d}-icon", "block", "rows", 16, 16, "items/icons.png")
        if f[9]:
            r.add(f[9], f"item-{n:02d}-image", "block", "rows", 32, 32, "items/menu.png")


def survey_portraits(r):
    """Table read by 0801F360: numbers 1 to 7 are computed, then one image per number. The portraits of the
    menu records (character table, 0802A4E8, byte +3) use the menu palette."""
    first = r.word(PORTRAITS + 36)
    n = (first - PORTRAITS) // 4
    in_menu = {r.rom[0x0002a4e8 + 20 * i + 3] for i in range(14)}
    addresses = r.words(PORTRAITS, n)
    for i in range(9, n):
        in_database = i - 1 in in_menu or i - 1 < max(in_menu)
        r.add(addresses[i], f"portrait-{i - 1:03d}", "block", "rows", 64, 64,
              "portraits/menu.png" if in_database else "portraits/dialogues.png", MENU if in_database else SPRITES)
    r.table(PORTRAITS, "portraits", ["x", "wwwwwwww"] + ["p"] * (n - 9),
            "Portraits: address of the party in memory, numbers 0 to 7 without images, then numbers 8 and up.")


def survey_palettes(r):
    for name, a in PALETTES.items():
        r.add(a, name, "raw", "palette", 256, 1, f"palettes/{name.removeprefix('palette-')}.csv", "", data=512)
    r.add(0x087d619e, "palette-error", "raw", "palette", 5, 1, "palettes/error.csv", "", data=10)
    r.add(0x0802a9e8, "palette-world", "raw", "palette24", 512, 1, "palettes/world.csv", "", data=1536)
    # Color replacements: 256 indices, shown as 16 × 16 squares.
    names = ["missing-character", "grayed-icon"] + [f"flash-{i:02d}" for i in range(12)]
    for i, name in enumerate(names):
        r.add(0x086a89f8 + 256 * i, f"tints-{name}", "raw", "rows", 16, 16, "palettes/replacements.png", SPRITES)
    for a, name, n in ((0x0802cd2c, "a", 5), (0x0802cd40, "b", 3), (0x0802cd4c, "c", 3), (0x0802cd58, "d", 8),
                       (0x0802cd78, "e", 4)):
        r.table(a, f"flashes-{name}", ["p" * n], "Color replacement sequences (actor.c)." if name == "a" else "")


def survey_fonts(r):
    for name, a in FONTS.items():
        ranks = r.words(a, 256, "H")
        last = max(ranks)
        end = 2 * (last + r.words(a + 2 * last, 1, "H")[0] + 2)
        r.add(a, name, "raw", "font", 0, 0, f"fonts/{name.removeprefix('font-')}.png", "", data=end)


def expression(r, address, name, tables):
    """Script engine expression (08008308), ended by code 11 then aligned, as original bytes."""
    rom, at = r.rom, address - BASE

    def skip_number(p):
        while rom[p] & 0x80:
            p += 1
        return p + 1
    while True:
        code = rom[at]
        at += 1
        if code == 0x11:
            break
        if code == 1:
            at = skip_number(at)
        elif code == 0x1d:
            count = rom[at]
            at += 1
            for _ in range(count):
                at = skip_number(at)
        elif code in (0, 2, 3, 0x12, 0x13, 0x1c) or 0x15 <= code <= 0x1a:
            at += 1
        elif code > 0x1d:
            raise ValueError(f"{name}: code {code:02x} unknown")
    data = rom[address - BASE:at].hex(" ").split()
    r.names[address] = name
    tables.append((address, [f"@{address:08x} {name}"] +
                   ["    bytes " + " ".join(data[i:i + 32]) for i in range(0, len(data), 32)] + ["    align"]))


def survey_region_maps(r):
    """Region maps (08303AF4): list of records. Each area has its normal cells, then its visited cells."""
    region_maps, previews = Survey(r.rom), []
    region_maps.names = r.names
    count, entries = r.words(ATLAS, 2)
    region_maps.table(ATLAS, "region-maps-atlas", ["wp"], "Number of region maps, then their list.")
    region_maps.table(entries, "region-maps-list", ["pppp"] * (count // 4))
    for i, record in enumerate(r.words(entries, count)):
        name = f"region-map-{i:02d}"
        tiles, code, n, chunks, image, zones = r.words(record, 6)
        size = r.word(tiles + 4)
        height = (size + 1023) // 1024 * 8
        r.add(tiles, f"{name}-tiles", "block", "tiles", 128, height, f"region_maps/{i:02d}-tiles.png", DATABASE, data=size)
        region_maps.table(record, name, ["ppwppw"] + ["p"] * zones, "Tiles, code, number of pieces, pieces, image, areas.")
        if code:
            expression(region_maps, code, f"{name}-code", region_maps.tables)
        if n:
            region_maps.table(chunks, f"{name}-pieces", ["wwwwxhbb"] * n,
                              "Pieces: rectangle, attributes, tile, visible at start.")
        if image:
            data = r.word(image + 4)
            r.add(image, f"{name}-image", "block", "tiles", 8, 8, "region_maps/pieces.png", SPRITES, data // 64)
        screen = {}
        for k, a in enumerate(r.words(record + 24, zones)):
            group, room_map, flag, *c = struct.unpack_from("<BBH8i", r.rom, a - BASE)
            region_maps.names[a] = f"{name}-area-{k:02d}"
            text, at = [f"@{a:08x} {name}-area-{k:02d}", f"    b:{group} b:{room_map} h:{flag}",
                        "    " + " ".join(map(str, c[:4])), "    " + " ".join(map(str, c[4:]))], a + 36
            for title, (x0, y0, x1, y1) in (("normal", c[:4]), ("visited", c[4:])):
                text.append(f"    # {title}")
                for y in range(y0, y1):
                    cells = r.words(at, x1 - x0, "H")
                    at += 2 * (x1 - x0)
                    text.append("    cells " + " ".join(f"{v:04x}" for v in cells))
                    if title == "visited":
                        screen.update({(x0 + j, y): v for j, v in enumerate(cells) if v})
            if at % 4:
                text.append("    align")
            region_maps.tables.append((a, text))
        previews.append((i, screen, codec.block(r.rom, tiles - BASE)[0]))
    return region_maps, previews


def write_previews(previews, palette):
    folder = ASSETS / "region_maps/previews"
    folder.mkdir(parents=True, exist_ok=True)
    for i, screen, tiles in previews:
        x0, y0 = min(x for x, _ in screen), min(y for _, y in screen)
        im = Image.new("P", (8 * (max(x for x, _ in screen) - x0 + 1), 8 * (max(y for _, y in screen) - y0 + 1)))
        im.putpalette(palette)
        for (x, y), cell in screen.items():
            t = Image.frombytes("P", (8, 8), tiles[64 * (cell & 0x3ff):64 * (cell & 0x3ff) + 64])
            if cell & 0x400:
                t = t.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
            if cell & 0x800:
                t = t.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
            im.paste(t, (8 * (x - x0), 8 * (y - y0)))
        im.save(folder / f"{i:02d}.png")


def write_sheets(resources, palettes):
    """Pack the images of a sheet on shelves, in survey order."""
    sheets = {}
    for r in resources:
        if r["shape"] in ("rows", "tiles"):
            sheets.setdefault(r["file"], []).append(r)
    for file, images in sheets.items():
        wide = max([512 if len(images) > 1 else 0] + [r["width"] * r["views"] for r in images])
        x = y = shelf = 0
        for r in images:
            total = r["width"] * r["views"]
            if x + total > wide:
                x, y, shelf = 0, y + shelf, 0
            r["x"], r["y"] = x, y
            x, shelf = x + total, max(shelf, r["height"])
        im = Image.new("P", (max(r["x"] + r["width"] * r["views"] for r in images), y + shelf))
        assert len({r["palette"] for r in images}) == 1, file
        im.putpalette(palettes[images[0]["palette"]])
        for r in images:
            pixels = r["content"]
            if r["shape"] == "tiles":
                pixels = to_rows(pixels, r["width"], r["height"], r["views"])
            im.paste(Image.frombytes("P", (r["width"] * r["views"], r["height"]), pixels), (r["x"], r["y"]))
        (ASSETS / file).parent.mkdir(parents=True, exist_ok=True)
        im.save(ASSETS / file)


def write_csv(path, rows):
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", newline="", encoding="utf-8") as f:
        csv.writer(f, delimiter=";", lineterminator="\n").writerows(rows)


def write_font(r):
    data = r["content"]
    v = struct.unpack(f"<{len(data) // 2}H", data)
    letters = {}
    for code, rank in enumerate(v[:256]):
        if rank:
            letters.setdefault(rank, []).append(code)
    step = max(v[rank] for rank in letters) + 1
    im = Image.new("P", (16 * step, 256))
    im.putpalette([0, 0, 0, 255, 255, 255])
    rows, expected = [["code", "letter", "width", "also"]], 256
    for rank, codes in sorted(letters.items()):
        assert rank == expected, f"{r['name']}: gap before letter {codes[0]:02x}"
        width, code = v[rank], codes[0]
        expected = rank + width + 2
        assert v[expected - 1] == 0
        for i in range(width):
            for k in range(16):
                if v[rank + 1 + i] >> k & 1:
                    im.putpixel((code % 16 * step + i, code // 16 * 16 + k), 1)
        letter = bytes([code]).decode("cp1252", "replace")
        rows.append([f"{code:02x}", letter if letter.isprintable() and letter != "\ufffd" else "", width,
                     " ".join(f"{c:02x}" for c in codes[1:])])
    assert expected == len(v)
    (ASSETS / r["file"]).parent.mkdir(parents=True, exist_ok=True)
    im.save(ASSETS / r["file"])
    write_csv((ASSETS / r["file"]).with_suffix(".csv"), rows)


def extract(rom):
    r = Survey(rom)
    survey_palettes(r)
    survey_fonts(r)
    survey_screens(r)
    survey_menus(r)
    survey_settings(r)
    survey_items(r)
    survey_portraits(r)
    region_maps, previews = survey_region_maps(r)
    palettes = {}
    for e in r.resources:
        path = ASSETS / e["file"]
        if e["shape"] == "palette":
            palettes[e["name"]] = flatten(colors(e["content"]))
            write_csv(path, [["index", "red", "green", "blue", "bit15"]] + [
                [i, v & 31, v >> 5 & 31, v >> 10 & 31, v >> 15]
                for i, (v,) in enumerate(struct.iter_unpack("<H", e["content"]))])
        elif e["shape"] == "palette24":
            write_csv(path, [["index", "red", "green", "blue"]] + [
                [i, *e["content"][3 * i:3 * i + 3]] for i in range(e["bytes"] // 3)])
        elif e["shape"] == "cells":
            v = struct.unpack(f"<{e['bytes'] // 2}H", e["content"])
            write_csv(path, [[f"{c:04x}" for c in v[i:i + e["width"]]] for i in range(0, len(v), e["width"])])
        elif e["shape"] == "font":
            write_font(e)
    write_sheets(r.resources, palettes)
    write_previews(previews, palettes[DATABASE])

    DATA.mkdir(parents=True, exist_ok=True)
    original, rows = bytearray(), [FIELDS]
    for e in sorted(r.resources, key=lambda e: e["address"]):
        e["origin"], e["length"] = len(original) if e["raw"] else "", len(e["raw"]) or ""
        original += e["raw"]
        rows.append([f"{e['address']:08x}" if c == "address" else e[c] for c in FIELDS])
    write_csv(DATA / "resources.csv", rows)
    (DATA / "original.bin").write_bytes(original)
    (DATA / "tables.txt").write_text(r.write_tables(r.tables), "utf-8")
    (DATA / "region_maps.txt").write_text(region_maps.write_tables(region_maps.tables), "utf-8")
    print(f"{len(r.resources)} resources, {len(r.tables)} tables, {len(region_maps.tables)} region map elements")


if __name__ == "__main__":
    extract(codec.read_rom())
