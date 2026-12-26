#!/usr/bin/env python3
"""Maps: 327 rooms, their layouts, their tiles and the 68 region maps.

    python3 tools/maps.py    extract assets/maps and data/maps from the cartridge

build() reads these files without the cartridge.
"""
import csv
import hashlib
import json
import re
import sys
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path
from struct import pack, unpack, unpack_from

sys.path.insert(0, str(Path(__file__).resolve().parent))
import expressions as language  # shared with the text family
import codec
from codec import BASE

ROOT = Path(__file__).resolve().parent.parent
ASSETS, DATA = ROOT / 'assets/maps', ROOT / 'data/maps'
ROOMS, ROOM_COUNT, PAGES, PAGE_COUNT = 0x0804EB80, 327, 0x08124308, 168
REGIONS, PALETTE = 0x08303AF4, 0x0802A9E8

# --- Structures ------------------------------------------------------------
# One field per "name:code". Codes: B H h I i = integer; pt = two 16-bit
# integers; bN, hN, iN = N bytes, N signed halfwords or N signed words;
# +t = pointer to an element of type t; ? = condition; ! = number or
# expression; s = trigger source; a = action; #field = length of the list held
# by that field; [t = consecutive pointers preceded by their count.
BEHAVIORS = {
    'cautious_path': (0x08003AD3, 'to:pt speed:I'), 'enemy_path': (0x08003AF9, 'to:pt speed:I'),
    'wait': (0x08003B4B, 'duration:h direction:B zero:B'),
    'cautious_walk': (0x08004019, 'speed:I'), 'bounded_cautious_walk': (0x0800404B, 'speed:I bounds:h4'),
    'walk_550c': (0x0800409D, 'speed:I'), 'bounded_walk': (0x080040CF, 'speed:I bounds:h4'),
    'walk_50d4': (0x080040EB, 'speed:I'), 'walk_5db8': (0x08004139, 'speed:I'),
    'idle_look': (0x080041D5, 'duration:I'), 'walking_look': (0x080041FB, 'duration:I'),
    'expression_rule': (0x08008A37, 'code:+expression'), 'dialogue_rule': (0x08008A4F, 'script:+script'),
}
ACTORS = {
    'character': (0x08014B69, 'if:? place:pt script:+script image:I behaviors:[behavior'),
    'enemy': (0x08015127, 'if:? kind:I place:pt image:I after:+behavior behaviors:[behavior'),
    'bystander': (0x08015E83, 'if:? place:pt image:I behaviors:[behavior'),
}
ZONES = {
    'passage': (0x0801EAAB, 'source:s zone:h4 direction:B to:b2 variant:B arrival:pt'),
    'exit': (0x0801EEE3, 'source:s zone:h4 direction:B to:b2 variant:B arrival:pt'),
    'expression_zone': (0x0801EB33, 'source:s zone:h4 code:+expression'),
    'dialogue_zone': (0x0801EBD9, 'source:s zone:h4 script:+script'),
    'save_zone': (0x0801ED13, 'source:s zone:h4'),
    'screen_zone': (0x0801EDEB, 'source:s zone:h4'),
    'title_zone': (0x0801EF33, 'source:s zone:h4 text:I'),
}
LAYERS = {
    'tile_layer': (0x080056F9, 'scale:i2 origin:i2 size:b2 zero:H blocks:*block'),
    'fixed_layer': (0x08005F49, 'scale:i2 origin:i2 speed:i2 block:+block'),
    'tilted_layer': (0x08005E85, 'size:b2 zero:H blocks:*block'),
    'sky_layer': (0x080049B1, 'left:+block right:+block'),
    'empty_layer': (0x080061A5, ''),
}
FAMILIES = {'behavior': BEHAVIORS, 'actor': ACTORS, 'zone': ZONES, 'layer': LAYERS}
RECORDS = {
    'room': 'group:B number:B variants_n:#variants zones_n:#zones actors_n:#actors breakables_n:#breakables '
             'items_n:#items labels_n:#labels in_play:I title:! zones:+zones actors:+actors '
             'breakables:+breakables items:+items labels:+labels music:! variant:+expression '
             'variants:+maps entry:+expression start:+expression',
    'map': 'blend:H alpha:b2 priorities:b4 camera:pt animations_n:N#animations animations:+animations '
             'layers:4+layer pieces_n:N#pieces pieces:+pieces piece_image:+pixels start:pt '
             'ground:+grid shots:+grid flight:I zones_n:N#zones zones:+zone_list tiles:+tiles pages:+pages',
    'animation': 'images_n:#images tiles:B first:H images:*image',
    'breakable': 'if:? target:B hits:B weapons:B zero:B action:a code:d',
    'item': 'if:? kind:I place:i2 action:a code:d',
    'region': 'tiles:+pixels code:+expression pieces_n:N#pieces pieces:+pieces piece_image:+pixels '
              'areas_n:N#areas areas:*area',
    'atlas': 'regions_n:N#regions regions:+region_list',
}
LISTS = {'actors': 'actor', 'breakables': 'breakable', 'items': 'item', 'maps': 'map',
         'animations': 'animation', 'zone_list': 'zone', 'region_list': 'region', 'pages': 'page'}
TABLES = {  # lists of records without pointers to them
    'zones': ('if:? zone:+zone', 8), 'labels': ('place:pt target:B color:B count:B member:B', 8),
    'pieces': ('box:i4 attributes:x tile:H flags:B visible:B', 24),
}
SOURCES = {'touch': 0x0801F1ED, 'act_down': 0x0801F233, 'act_up': 0x0801F237, 'act_right': 0x0801F23D,
           'act_left': 0x0801F243, 'always': 0x0801F263, 'act': 0x0801F29F, 'once': 0x0801F2F1,
           'hold_down': 0x0801F33B, 'hold_up': 0x0801F33F, 'hold_left': 0x0801F345, 'hold_right': 0x0801F34B}
ACTIONS = {'nothing_breakable': 0x080049CD, 'expression_breakable': 0x080049CF, 'dialogue_breakable': 0x080049F3,
           'nothing_item': 0x08004A49, 'expression_item': 0x08004A4B, 'dialogue_item': 0x08004A6F}
CONDITIONS = {1: 'flag', 2: 'no_flag', 3: 'cleared_flag'}
SOURCE_NAME = {v: k for k, v in SOURCES.items()}
ACTION_NAME = {v: k for k, v in ACTIONS.items()}
FUNCTION = {t: f for d in FAMILIES.values() for t, (f, _) in d.items()}
TYPE = {(family, f): t for family, d in FAMILIES.items() for t, (f, _) in d.items()}
FIELDS = dict(RECORDS)
for _d in FAMILIES.values():
    FIELDS.update({t: c for t, (_, c) in _d.items()})
COMPRESSED = ('block', 'grid', 'tiles', 'pixels', 'page', 'image')
SCALARS = {'B': 1, 'H': 2, 'h': 2, 'I': 4, 'i': 4}

BLANK, ANIM, COLLISION = 1, 50001, 60001  # first tile numbers of the Tiled tilesets
TILE_TOTAL = PAGE_COUNT * 256


def fields(text):
    return [c.split(':', 1) for c in text.split()]


def digest(data):
    return hashlib.sha1(data).hexdigest()[:16]


def pad4(data):
    return data + bytes(-len(data) % 4)


def json_line(e):
    return json.dumps(e, ensure_ascii=False, separators=(', ', ': '))


# --- Reading the cartridge ---------------------------------------------------

class Reader:
    """Follow pointers from the root tables, with one element per address."""

    def __init__(self, rom):
        self.rom = rom
        self.by_address = {}   # address -> element
        self.names = Counter()
        self.expressions = {}  # address -> name
        self.context = ''

    def u(self, code, a):
        return unpack_from('<' + code, self.rom, a - BASE)

    def w(self, a):
        return self.u('I', a)[0]

    def unique_name(self, base):
        self.names[base] += 1
        n = self.names[base]
        return base if n == 1 else f'{base}_{n}'

    def add(self, a, kind, name, size=0, **rest):
        e = dict(name=name, type=kind, **rest)
        self.by_address[a] = [e, size, self.context]
        return e

    def reference(self, a, expected, role=''):
        """Name of the element pointed to, reading it on first use."""
        if not a:
            return None
        if expected == 'script':
            return f's_{a:08x}'
        if expected == 'expression':
            if a not in self.expressions:
                self.expressions[a] = self.unique_name(f'{self.context}_code')
            return self.expressions[a]
        if a not in self.by_address:
            if not self.known(a, expected):
                return f'ext_{a:08X}'
            self.read(a, expected, role)
        return self.by_address[a][0]['name']

    def known(self, a, expected):
        return expected != 'behavior' or 0x08032E84 <= a < ROOMS

    def read(self, a, kind, role=''):
        prefix = self.context
        if kind in FAMILIES:
            f = self.w(a)
            if (kind, f) not in TYPE:
                raise ValueError(f'{kind} unknown at {a:08X}: function {f:08X}')
            kind = TYPE[kind, f]
            name = self.unique_name(f'{prefix}_{kind}')
            e = self.add(a, kind, name)
            start = a
            a += 4
        elif kind in COMPRESSED:
            name = self.unique_name(f'{prefix}_{role or kind}'.lstrip('_'))
            self.add(a, kind, name)
            head = 4 if kind == 'image' else 0
            r = codec.decode(self.rom, a + 4 - BASE) if head else codec.block(self.rom, a - BASE)
            data, end = r
            end = (end + 3) & ~3
            self.by_address[a][0]['bytes'] = data
            self.by_address[a][1] = end - (a - BASE)
            return
        elif kind == 'area':
            name = self.unique_name(f'{prefix}_area')
            g, m, flag = self.u('BBH', a)
            cache, visited = list(self.u('4i', a + 4)), list(self.u('4i', a + 20))
            at, blocks = a + 36, []
            for r in (cache, visited):
                l, h = r[2] - r[0], r[3] - r[1]
                blocks.append([list(self.u(f'{l}H', at + 2 * l * y)) for y in range(h)] if l else [])
                at += 2 * l * h
            self.add(a, 'area', name, (at - a + 3) & ~3, room=[g, m], flag=flag, box=cache,
                     visited_box=visited, cells=blocks[0], visited_cells=blocks[1])
            return
        else:
            name = self.unique_name(f'{prefix}_{kind}' if prefix else kind)
            e = self.add(a, kind, name)
            start = a
        a = self.read_fields(a, FIELDS[kind], e)
        self.by_address[start][1] = (a - start + 3) & ~3

    def read_fields(self, a, text, e):
        lists = {}
        for name, code in fields(text):
            if code in SCALARS:
                e[name] = self.u(code, a)[0]
                a += SCALARS[code]
            elif code == 'x':
                e[name] = f'{self.w(a):08X}'
                a += 4
            elif code == 'pt':
                e[name] = list(self.u('hh' if name != 'camera' else 'HH', a))
                a += 4
            elif code[0] in 'bhi':
                n = int(code[1:])
                f = {'b': 'B', 'h': 'h', 'i': 'i'}[code[0]]
                e[name] = list(self.u(f'{n}{f}', a))
                a += n * SCALARS[f]
            elif code[0] == '#':
                lists[code[1:]] = self.u('B', a)[0]
                a += 1
            elif code[:2] == 'N#':
                lists[code[2:]] = self.w(a)
                a += 4
            elif code == '?':
                e[name] = self.condition(self.w(a))
                a += 4
            elif code == '!':
                v = self.w(a)
                e[name] = self.reference(v, 'expression') if v >> 16 else v
                a += 4
            elif code == 's':
                e[name] = SOURCE_NAME[self.w(a)]
                a += 4
            elif code == 'a':
                e[name] = ACTION_NAME[self.w(a)]
                a += 4
            elif code == 'd':
                if not e['action'].startswith('nothing'):
                    e[name] = self.reference(self.w(a), 'script' if e['action'][0] == 'd' else 'expression')
                    a += 4
            elif code[0] == '[':
                n = self.w(a)
                e[name] = [self.reference(self.w(a + 4 + 4 * i), code[1:]) for i in range(n)]
                a += 4 + 4 * n
            elif code[0] == '4':
                e[name] = [self.reference(self.w(a + 4 * i), code[2:]) for i in range(4)]
                a += 16
            elif code[0] == '*':
                n = lists[name] if name in lists else e['size'][0] * e['size'][1]
                if code == '*image':
                    e[name] = [[self.reference(self.w(a + 4 * i), 'image'), self.w(self.w(a + 4 * i))] for i in range(n)]
                else:
                    e[name] = [self.reference(self.w(a + 4 * i), code[1:]) for i in range(n)]
                a += 4 * n
            elif code[0] == '+':
                e[name] = self.pointer(self.w(a), code[1:], name, lists.get(name))
                a += 4
            else:
                raise ValueError(code)
        return a

    def pointer(self, a, kind, role, n):
        if kind == 'pages':
            n = PAGE_COUNT
        if kind in LISTS or kind in TABLES:
            if not a or not n:
                if a or n:
                    raise ValueError(f'list {kind}: pointer {a:08X}, count {n}')
                return None
            if a not in self.by_address:
                name = self.unique_name(f'{self.context}_{role}' if self.context else role)
                e = self.add(a, kind, name, 4 * n)
                if kind in LISTS:
                    e['entries'] = [self.reference(self.w(a + 4 * i), LISTS[kind]) for i in range(n)]
                else:
                    text, step = TABLES[kind]
                    self.by_address[a][1] = n * step
                    e['entries'] = []
                    for i in range(n):
                        row = {}
                        self.read_fields(a + step * i, text, row)
                        e['entries'].append(row)
            elif len(self.by_address[a][0]['entries']) != n:
                raise ValueError(f'shared list with different lengths at {a:08X}')
            return self.by_address[a][0]['name']
        return self.reference(a, kind, role)

    def condition(self, v):
        if v >> 16 > 3:
            return self.reference(v, 'expression')
        return f'{CONDITIONS[v >> 16]} {v & 0xffff}' if v >> 16 else v

    def read_all(self):
        self.context = ''
        self.pointer(PAGES, 'pages', 'pages', PAGE_COUNT)
        seen = Counter()
        for i in range(ROOM_COUNT):
            a = ROOMS + 56 * i
            g, m = self.u('BB', a)
            seen[g, m] += 1
            name = f'room_{g:02d}_{m:02d}' + (f'_alt{seen[g, m]}' if seen[g, m] > 1 else '')
            self.context = name
            e = self.add(a, 'room', name, 56)
            self.read_fields(a, FIELDS['room'], e)
        self.context = ''
        a = REGIONS
        e = self.add(a, 'atlas', 'atlas', 8)
        entries = self.w(a + 4)
        self.add(entries, 'region_list', 'regions', 4 * self.w(a), entries=[])
        for i in range(self.w(a)):
            self.context = f'region_{i:02d}'
            r = self.w(entries + 4 * i)
            if r not in self.by_address:
                e2 = self.add(r, 'region', self.context)
                self.by_address[r][1] = self.read_fields(r, FIELDS['region'], e2) - r
            self.by_address[entries][0]['entries'].append(self.by_address[r][0]['name'])
        e['regions'] = 'regions'


# --- Tiles and images ----------------------------------------------------------

def palette_png(half):
    """World palette colors 0 to 255 (scenery) or 256 to 511 (sprites), for display."""
    return read_palette()[768 * half:768 * half + 768]


def read_palette():
    rows = (DATA / 'world_palette.txt').read_text().split()
    if len(rows) != 512:
        raise ValueError('world_palette.txt: expected 512 colors')
    return bytes.fromhex(''.join(rows))


def open_png(path):
    from PIL import Image
    im = Image.open(path)
    if im.mode != 'P':
        raise ValueError(f'{path}: expected an indexed PNG, not {im.mode}')
    return im


def lay_tiles(tiles, places, size, palette):
    """Indexed image of 64-byte tiles, with tile i at places[i] (in cells)."""
    from PIL import Image
    l, h = size
    pixels = bytearray(l * h * 64)
    step = l * 8
    for i, (x, y) in enumerate(places):
        p = (y * step + x) * 8
        for r in range(8):
            pixels[p + r * step:p + r * step + 8] = tiles[64 * i + 8 * r:64 * i + 8 * r + 8]
    im = Image.frombytes('P', (l * 8, h * 8), bytes(pixels))
    im.putpalette(palette)
    return im


def take_tiles(im, places):
    pixels, step = im.tobytes(), im.width
    out = bytearray()
    for x, y in places:
        p = (y * step + x) * 8
        if x * 8 + 8 > im.width or y * 8 + 8 > im.height:
            raise ValueError('image too small')
        for r in range(8):
            out += pixels[p + r * step:p + r * step + 8]
    return bytes(out)


def grid_places(n, wide):
    return [(i % wide, i // wide) for i in range(n)], (wide, (n + wide - 1) // wide)


def piece_places(pieces, n):
    """Lay out pieces on a sheet 32 cells wide. A tile shared by two pieces appears
    only in the first one. Tiles that belong to no piece follow."""
    places, x, y, tall = {}, 0, 0, 0
    for m in pieces:
        x0, y0, x1, y1 = m['box']
        l, h, base = (x1 - x0) // 8, (y1 - y0) // 8, m['tile'] // 2
        numbers = range(base, base + l * h)
        if l < 1 or h < 1 or l > 32 or m['tile'] & 1 or numbers[-1] >= n or all(k in places for k in numbers):
            continue
        if x + l > 32:
            x, y, tall = 0, y + tall, 0
        for i, k in enumerate(numbers):
            places.setdefault(k, (x + i % l, y + i // l))
        x, tall = x + l, max(tall, h)
    y += tall
    rest = [k for k in range(n) if k not in places]
    for i, k in enumerate(rest):
        places[k] = (i % 32, y + i // 32)
    return [places[k] for k in range(n)], (32, max(1, y + (len(rest) + 31) // 32))


# --- Room layouts in Tiled format ---------------------------------------------------

def layer_cells(layer, blocks, map_tiles, animated):
    """Tiled numbers of a layer as (width, height, rows). blocks: decoded bytes or None."""
    kind = layer['type']
    if kind == 'empty_layer':
        return 0, 0, []
    lb, hb = layer.get('size', [2, 1] if kind == 'sky_layer' else [1, 1])
    rows = [[0] * (32 * lb) for _ in range(32 * hb)]
    for i, data in enumerate(blocks):
        if data is None:
            continue
        x0, y0 = i % lb * 32, i // lb * 32
        cells = data if kind == 'tilted_layer' else unpack('<1024H', data)
        for y in range(32):
            rows[y0 + y][x0:x0 + 32] = [
                tiled_number(c, map_tiles, animated, kind == 'tilted_layer')
                for c in cells[32 * y:32 * y + 32]]
    return 32 * lb, 32 * hb, rows


def tiled_number(cell, tiles, animated, byte):
    t = cell if byte else cell & 1023
    if t in animated:
        gid = ANIM + t
    elif t < len(tiles):
        gid = tiles[t] + BLANK
    else:
        raise ValueError(f'tile {t} has no image')
    if not byte:
        if cell >> 12:
            raise ValueError(f'cell {cell:04X}')
        gid |= (cell >> 10 & 1) << 31 | (cell >> 11 & 1) << 30
    return gid


def expand(data):
    """Tile list of a map: first number, then gaps minus one."""
    n = unpack(f'<{len(data) // 2}H', data)
    out = [n[0]]
    for x in n[1:]:
        out.append((x + out[-1] + 1) & 0xffff)
    return out


def collapse(tiles):
    return pack(f'<{len(tiles)}H', *[tiles[0]] + [(b - a - 1) & 0xffff for a, b in zip(tiles, tiles[1:])])


def write_tmx(path, room_map, layers, grids, width, height, anim):
    out = ['<?xml version="1.0" encoding="UTF-8"?>',
           f'<map version="1.10" orientation="orthogonal" renderorder="right-down" width="{width}" '
           f'height="{height}" tilewidth="8" tileheight="8" infinite="0">',
           f' <tileset firstgid="{BLANK}" name="tiles" tilewidth="8" tileheight="8" tilecount="{TILE_TOTAL}" '
           f'columns="64"><image source="../tiles.png" width="512" height="{TILE_TOTAL // 8}"/></tileset>']
    if anim:
        out.append(f' <tileset firstgid="{ANIM}" name="animations" tilewidth="8" tileheight="8" tilecount="1024" '
                   f'columns="32"><image source="../previews/animations/{room_map["name"]}.png" width="256" height="256"/>'
                   '</tileset>')
    out.append(f' <tileset firstgid="{COLLISION}" name="occupied" tilewidth="8" tileheight="8" tilecount="1" '
               'columns="1"><image source="../occupied.png" width="8" height="8"/></tileset>')

    def layer(number, name, l, h, rows, properties, attributes=''):
        out.append(f' <layer id="{number}" name="{name}" width="{width}" height="{height}"{attributes}>')
        out.append('  <properties>' + ''.join(
            f'<property name="{k}" type="int" value="{v}"/>' for k, v in properties.items()) + '</properties>')
        empty = ','.join('0' * width)
        text = [','.join(map(str, r + [0] * (width - l))) if any(r) else empty for r in rows]
        text += [empty] * (height - h)
        out.append('  <data encoding="csv">\n' + ',\n'.join(text) + '\n</data>\n </layer>')

    # Layer 3 is the farthest. Tiled draws in file order.
    order = sorted(range(4), key=lambda i: (-(room_map['priorities'][i] & 3), -i))
    for i in order:
        l, h, rows = layers[i]
        if l:
            layer(i + 1, f'layer_{i}', l, h, rows, {'width': l, 'height': h})
    for i, (name, (outside, _, _, bits)) in enumerate(grids.items()):
        bits = bits + [bits[-1]] * (height - 256)
        l = min(width, 256)
        rows = [[0 if b >> x & 1 else COLLISION for x in range(l)] for b in bits[:height]]
        layer(5 + i, name, l, height, rows, {'outside_free': outside}, ' opacity="0.4" visible="0"')
    out.append('</map>\n')
    path.write_text('\n'.join(out))


def read_tmx(path):
    """{name: (properties, width, height, rows)}"""
    root = ET.parse(path).getroot()
    out = {}
    for c in root.iter('layer'):
        p = {q.get('name'): int(q.get('value')) for q in c.iter('property')}
        l, h = int(c.get('width')), int(c.get('height'))
        d = c.find('data')
        if d.get('encoding') != 'csv':
            raise ValueError(f'{path}: save the layers as CSV')
        n = list(map(int, d.text.replace('\n', '').split(',')))
        if len(n) != l * h:
            raise ValueError(f'{path}, {c.get("name")}: {len(n)} cells instead of {l * h}')
        out[c.get('name')] = p, l, h, [n[i * l:i * l + l] for i in range(h)]
    return out


def read_grid(data):
    """256 × 256 bit grid (set = free): outside value, then useful width and height."""
    bits = [int.from_bytes(data[32 * y:32 * y + 32], 'little') for y in range(256)]
    outside = bits[255] >> 255 & 1
    full = (1 << 256) - 1 if outside else 0
    gaps = [b ^ full for b in bits]
    h = max([y + 1 for y in range(256) if gaps[y]] or [1])
    l = max([e.bit_length() for e in gaps] + [1])
    return outside, l, h, bits


def rows_to_grid(outside, rows, l, h):
    out = bytearray()
    for y in range(256):
        v = (1 << 256) - 1 if outside else 0
        if y < h:
            for x in range(min(l, 256)):
                v = v & ~(1 << x) if rows[y][x] else v | 1 << x
        out += v.to_bytes(32, 'little')
    return bytes(out)


# --- Extraction ------------------------------------------------------------------------

def extract(rom):
    from PIL import Image
    reader = Reader(rom)
    reader.read_all()
    elements = reader.by_address
    names = {e['name']: (a, e) for a, (e, _, _) in elements.items()}
    if len(names) != len(elements):
        raise ValueError('duplicate names')
    for d in (ASSETS, ASSETS / 'layouts', ASSETS / 'animations', ASSETS / 'pieces', ASSETS / 'regions',
              ASSETS / 'previews/animations', DATA):
        d.mkdir(parents=True, exist_ok=True)
    raw = rom[PALETTE - BASE:PALETTE - BASE + 1536]
    colors = [raw[i:i + 3].hex() for i in range(0, 1536, 3)]
    (DATA / 'world_palette.txt').write_text(''.join(' '.join(colors[i:i + 16]) + '\n' for i in range(0, 512, 16)))
    scenery, sprites = palette_png(0), palette_png(1)
    # Menu colors (images family), only used to display the region maps.
    menus = [bytes(c >> k * 5 << 3 & 0xf8 for c in unpack_from('<256H', rom, a - BASE) for k in range(3))
             for a in (0x086A83F8, 0x086A87F8)]

    # Expression code, in the script language described in expressions.py.
    bounds = sorted(set(elements) | set(reader.expressions) | {0x08053308})
    following = dict(zip(bounds, bounds[1:]))
    codes, sizes = [], {}
    for a, name in sorted(reader.expressions.items()):
        rows, end = language.disassemble(rom[a - BASE:a - BASE + 4096])
        if language.assemble('\n'.join(rows)) != rom[a - BASE:a - BASE + end]:
            raise ValueError(f'expression {name} at {a:08X}: does not read back identically')
        # Code is packed to the byte. Only zero alignment may follow it.
        empty = rom[a - BASE + end:following[a] - BASE]
        if len(empty) > 3 or any(empty):
            raise ValueError(f'expression {name} at {a:08X}: {len(empty)} extra bytes')
        sizes[a] = name, end + len(empty)
        codes.append(f'code {name}\n' + ''.join(f'    {x}\n' for x in rows))
    (DATA / 'expressions.txt').write_text('\n'.join(codes))

    # Index: address of each element. The original compressed bytes follow one another in a single file.
    index, compressed, place = [], bytearray(), 0
    for a in sorted(elements):
        e, size, _ = elements[a]
        row = [e['name'], f'{a:08X}', size, e['type'], '', '', '']
        if e['type'] in COMPRESSED:
            row[4:] = [place, len(e['bytes']), digest(e['bytes'])]
            compressed += rom[a - BASE:a - BASE + size]
            place += size
        index.append(row)
    index += [[n, f'{a:08X}', t, 'expression', '', '', ''] for a, (n, t) in sizes.items()]
    index.append(['world_palette', f'{PALETTE:08X}', 1536, 'palette', '', '', ''])
    with (DATA / 'index.csv').open('w', newline='') as f:
        output = csv.writer(f, lineterminator='\n')
        output.writerow(['name', 'address', 'size', 'type', 'position', 'bytes', 'digest'])
        output.writerows(index)
    (DATA / 'compressed.bin').write_bytes(compressed)

    def data(name):
        return names[name][1]['bytes'] if name else None

    # Tiles shared by every map.
    pages = b''.join(data(n).ljust(16384, b'\0') for n in names['pages'][1]['entries'])
    lay_tiles(pages, *grid_places(TILE_TOTAL, 64), scenery).save(ASSETS / 'tiles.png', optimize=True)
    im = Image.new('P', (8, 8), 1)
    im.putpalette([0, 0, 0, 255, 0, 0])
    im.save(ASSETS / 'occupied.png')

    maps = [(a, e) for a, (e, _, _) in sorted(elements.items()) if e['type'] == 'map']
    sheets = {}
    for _, c in maps:
        tiles = expand(data(c['tiles']))
        anims = [names[n][1] for n in names[c['animations']][1]['entries']] if c['animations'] else []
        animated = {t for x in anims for t in range(x['first'], x['first'] + x['tiles'])}
        layers, used = [], {0}
        for n in c['layers']:
            layer = names[n][1]
            blocks = [data(b) for b in layer_blocks(layer)]
            l, h, rows = layer_cells(layer, blocks, tiles, animated)
            layers.append((l, h, rows))
            for r in rows:
                used.update((g & 0x3fffffff) - BLANK for g in r if g and g & 0x3fffffff < ANIM)
        if sorted(used) != tiles:
            c['forced_tiles'] = tiles
        grids = {}
        for n in ('ground', 'shots'):
            grids[n] = read_grid(data(c[n]))
        width = max([x[0] for x in layers] + [g[1] for g in grids.values()])
        height = max([x[1] for x in layers] + [g[2] for g in grids.values()])
        write_tmx(ASSETS / f'layouts/{c["name"]}.tmx', c, layers, grids, width, height, anims)
        if anims:
            view = bytearray(65536)
            for x in anims:
                d, p = data(x['images'][0][0]), x['first'] * 64
                view[p:p + 64 * x['tiles']] = d[:64 * x['tiles']]
            lay_tiles(view, *grid_places(1024, 32), scenery).save(
                ASSETS / f'previews/animations/{c["name"]}.png', optimize=True)
        for x in anims:
            sheets.setdefault(x['name'], x)
        if c['piece_image']:
            write_piece_sheet(names, c, 'piece_image', 'pieces', sprites)
    # Animated images: one sheet per animation, one image per row. A shared image is written once.
    done = {}
    for x in sheets.values():
        fresh = [n for n, _ in x['images'] if n not in done]
        for i, n in enumerate(dict.fromkeys(fresh)):
            done[n] = [x['name'], i]
        fresh = list(dict.fromkeys(fresh))
        if fresh:
            l = x['tiles']
            lay_tiles(b''.join(data(n) for n in fresh), *grid_places(l * len(fresh), l), scenery).save(
                ASSETS / f'animations/{x["name"]}.png', optimize=True)
    for e, _, _ in elements.values():
        if e['type'] == 'region':
            write_region_sheet(names, e, *menus)

    # Sources: one record per line, one file per group of rooms.
    files = {}
    for a in sorted(elements):
        e, _, context = elements[a]
        if e['type'] in COMPRESSED:
            continue
        group = re.match(r'(room_\d\d|region)', context or ('region' if e['type'] == 'region_list' or
                                                             e['type'] == 'atlas' else 'common'))
        files.setdefault({'region': 'regions'}.get(group[1], group[1]) if group else 'common', []).append(e)
    for old in DATA.glob('*.json'):
        old.unlink()
    for name, entries in files.items():
        (DATA / f'{name}.json').write_text('[\n' + ',\n'.join(map(json_line, entries)) + '\n]\n')
    (DATA / 'animated_images.json').write_text('{\n' + ',\n'.join(
        f'"{n}": {json.dumps(v)}' for n, v in done.items()) + '\n}\n')
    print(f'{len(elements)} elements, {len(reader.expressions)} expressions')


def layer_blocks(layer):
    kind = layer['type']
    return layer['blocks'] if 'blocks' in layer else [layer['block']] if kind == 'fixed_layer' else \
        [layer['left'], layer['right']] if kind == 'sky_layer' else []


def write_piece_sheet(names, e, field, folder, palette):
    data = names[e[field]][1]['bytes']
    if len(data) % 64:
        raise ValueError(e['name'])
    places = piece_places(names[e['pieces']][1]['entries'] if e['pieces'] else [], len(data) // 64)
    lay_tiles(data, *places, palette).save(ASSETS / folder / f'{e[field]}.png', optimize=True)


def write_region_sheet(names, e, scenery, sprites):
    data = names[e['tiles']][1]['bytes']
    lay_tiles(data, *grid_places(len(data) // 64, 16), scenery).save(
        ASSETS / f'regions/{e["tiles"]}.png', optimize=True)
    if e['piece_image']:
        write_piece_sheet(names, e, 'piece_image', 'regions', sprites)


# --- Build ------------------------------------------------------------------------------------

class Builder:
    """Read the sources without the cartridge. place: free ranges [(start, end)] for data that grows."""

    def __init__(self, place=None):
        self.place = [list(p) for p in place or []]
        self.elements, self.usage = {}, {}
        for f in sorted(DATA.glob('*.json')):
            if f.name == 'animated_images.json':
                continue
            for e in json.loads(f.read_text()):
                if e['name'] in self.elements:
                    raise ValueError(f'{f}: {e["name"]} defined twice')
                self.elements[e['name']] = e
        self.index = {}
        with (DATA / 'index.csv').open() as f:
            for l in csv.DictReader(f):
                self.index[l['name']] = l
        self.original = (DATA / 'compressed.bin').read_bytes()
        self.addresses, self.expressions, self.errors = {}, {}, []
        for block in re.split(r'^code ', (DATA / 'expressions.txt').read_text(), flags=re.M)[1:]:
            name, text = block.split('\n', 1)
            try:
                data = language.assemble(text)
                self.expressions[name] = data.ljust(int(self.index[name]['size']) if name in self.index else 0, b'\0')
            except language.Error as e:
                raise ValueError(f'expressions.txt, {name}: {e}') from e

    # Decoded content of each compressed resource, from the images and layouts.
    def contents(self):
        out = {}

        def put(name, data, owner):
            if name in out and out[name][0] != data:
                raise ValueError(f'{name} is shared by {out[name][1]} and {owner}, which give it two versions: '
                                 'edit both, or use a new name in the record')
            out.setdefault(name, (data, owner))

        im = open_png(ASSETS / 'tiles.png')
        every_tile = take_tiles(im, grid_places(TILE_TOTAL, 64)[0])
        for i, n in enumerate(self.elements['pages']['entries']):
            end = int(self.index[n]['bytes'])
            page = every_tile[16384 * i:16384 * i + 16384]
            put(n, page[:end] if not any(page[end:]) else page, 'tiles.png')
        images = json.loads((DATA / 'animated_images.json').read_text())
        sheets = {}
        for e in list(self.elements.values()):
            if e['type'] == 'animation':
                for n, _ in e['images']:
                    source, i = images[n]
                    if source not in sheets:
                        sheets[source] = open_png(ASSETS / f'animations/{source}.png')
                    l = e['tiles']
                    put(n, take_tiles(sheets[source], [(x, i) for x in range(l)]), e['name'])
            elif e['type'] == 'map':
                self.map_content(e, put)
                self.piece_content(e, 'pieces', put)
            elif e['type'] == 'region':
                n = int(self.index[e['tiles']]['bytes']) // 64
                im = open_png(ASSETS / f'regions/{e["tiles"]}.png')
                put(e['tiles'], take_tiles(im, grid_places(n, 16)[0]), e['name'])
                self.piece_content(e, 'regions', put)
        return out

    def piece_content(self, e, folder, put):
        if not e['piece_image']:
            return
        name = e['piece_image']
        n = int(self.index[name]['bytes']) // 64
        places, _ = piece_places(self.elements[e['pieces']]['entries'] if e['pieces'] else [], n)
        put(name, take_tiles(open_png(ASSETS / folder / f'{name}.png'), places), e['name'])

    def map_content(self, c, put):
        path = ASSETS / f'layouts/{c["name"]}.tmx'
        layout = read_tmx(path)
        first = min([self.elements[n]['first'] for n in self.elements[c['animations']]['entries']],
                    default=1024) if c['animations'] else 1024
        layers, used = [], {0}
        for i, n in enumerate(c['layers']):
            layer = self.elements[n]
            blocks = layer_blocks(layer)
            if not blocks:
                continue
            p, l, h, rows = layout[f'layer_{i}']
            lb = layer.get('size', [2 if layer['type'] == 'sky_layer' else 1])[0]
            if l < 32 * lb or h < 32 * (len(blocks) // lb):
                raise ValueError(f'{path}, layer_{i}: layout smaller than its blocks')
            for k, b in enumerate(blocks):
                x0, y0 = k % lb * 32, k // lb * 32
                cells = [g for r in rows[y0:y0 + 32] for g in r[x0:x0 + 32]]
                if b is None:
                    if any(cells):
                        raise ValueError(f'{path}, layer_{i}: block {k} ({x0}, {y0}) was empty; '
                                         f'give it a new name in record {n}')
                    continue
                layers.append((layer, b, i, cells))
                for g in cells:
                    t = g & 0x1fffffff
                    if t and t < ANIM:
                        used.add(t - BLANK)
        tiles = c.get('forced_tiles') or sorted(used)
        if 'forced_tiles' not in c and len(tiles) > min(first, 896):
            raise ValueError(f'{path}: {len(tiles)} different tiles, at most {min(first, 896)}')
        number = {}
        for i, t in enumerate(tiles):
            number.setdefault(t, i)
        put(c['tiles'], collapse(tiles), c['name'])
        for layer, b, i, cells in layers:
            v = []
            for g in cells:
                t = g & 0x1fffffff
                if g >> 29 & 1 or t >= COLLISION:
                    raise ValueError(f'{path}, layer_{i}: rotation or foreign tile ({g})')
                k = 0 if not t else t - ANIM if t >= ANIM else number.get(t - BLANK, -1)
                if k < 0:
                    raise ValueError(f'{path}, layer_{i}: tile {t - BLANK} missing from forced_tiles')
                v.append(k | (g >> 31 & 1) << 10 | (g >> 30 & 1) << 11)
            if layer['type'] == 'tilted_layer':
                if max(v) > 255:
                    raise ValueError(f'{path}, layer_{i}: a tilted layer can only use the first 256 tiles')
                put(b, bytes(v), c['name'])
            else:
                put(b, pack('<1024H', *v), c['name'])
        for n in ('ground', 'shots'):
            p, l, h, rows = layout[n]
            put(c[n], rows_to_grid(p['outside_free'], rows, l, h), c['name'])

    def compress(self, name, data, duration):
        """Bytes to place: the original ones as long as the content is unchanged."""
        l = self.index.get(name)
        head = b'' if duration is None else pack('<I', duration)
        if l and l['digest'] == digest(data):
            at = int(l['position'])
            original = self.original[at:at + int(l['size'])]
            return head + original[len(head):]
        stream = codec.encode(data)
        return pad4(head + stream if duration is not None else pack('<iI', 1, len(data)) + stream)

    def install(self, name, size):
        l = self.index.get(name)
        if l and size <= int(l['size']):
            self.addresses[name] = int(l['address'], 16)
            return
        for p in self.place:
            if p[1] - p[0] >= size:
                self.addresses[name] = p[0]
                p[0] += size
                return
        self.errors.append(f'{name}: {size} bytes, {l["size"] if l else 0} in its original place')

    def address(self, name):
        if name is None:
            return 0
        if name in self.addresses:
            return self.addresses[name]
        m = re.fullmatch(r'(?:ext|s)_([0-9A-Fa-f]{8})', name)
        if m:
            return int(m[1], 16)
        raise ValueError(f'unknown name: {name}')

    def words(self, names):
        return b''.join(pack('<I', self.address(n)) for n in names)

    def condition(self, v):
        if isinstance(v, int):
            return v
        if ' ' in v:
            kind, n = v.split()
            return {b: a for a, b in CONDITIONS.items()}[kind] << 16 | int(n)
        return self.address(v)

    def record(self, e):
        kind = e['type']
        if kind in LISTS:
            return self.words(e['entries'])
        if kind in TABLES:
            return b''.join(self.fields(x, TABLES[kind][0]) for x in e['entries'])
        if kind == 'area':
            out = pack('<BBH8i', *e['room'], e['flag'], *e['box'], *e['visited_box'])
            for b, cells in ((e['box'], e['cells']), (e['visited_box'], e['visited_cells'])):
                if [len(r) for r in cells] != [b[2] - b[0]] * (b[3] - b[1]) and (cells or b[2] - b[0]):
                    raise ValueError(f'{e["name"]}: cells and box do not match')
                out += b''.join(pack(f'<{len(r)}H', *r) for r in cells)
            return pad4(out)
        head = pack('<I', FUNCTION[kind]) if kind in FUNCTION else b''
        return pad4(head + self.fields(e, FIELDS[kind]))

    def length(self, e, name):
        v = e[name]
        return 0 if v is None else len(v) if isinstance(v, list) else len(self.elements[v]['entries'])

    def fields(self, e, text):
        out = b''
        for name, code in fields(text):
            if code in SCALARS:
                out += pack('<' + code, e[name])
            elif code == 'x':
                out += pack('<I', int(e[name], 16))
            elif code == 'pt':
                out += pack('<hh' if name != 'camera' else '<HH', *e[name])
            elif code[0] in 'bhi':
                out += pack(f'<{int(code[1:])}' + {'b': 'B', 'h': 'h', 'i': 'i'}[code[0]], *e[name])
            elif code[0] == '#':
                out += pack('<B', self.length(e, code[1:]))
            elif code[:2] == 'N#':
                out += pack('<I', self.length(e, code[2:]))
            elif code in '?!':
                out += pack('<I', self.condition(e[name]))
            elif code == 's':
                out += pack('<I', SOURCES[e[name]])
            elif code == 'a':
                out += pack('<I', ACTIONS[e[name]])
            elif code == 'd':
                if name in e:
                    out += self.words([e[name]])
            elif code[0] == '[':
                out += pack('<I', len(e[name])) + self.words(e[name])
            elif code[0] == '4':
                out += self.words(e[name])
            elif code[0] == '*':
                if 'size' in e and len(e[name]) != e['size'][0] * e['size'][1]:
                    raise ValueError(f'{e["name"]}: number of blocks')
                out += self.words(x[0] if code == '*image' else x for x in e[name])
            elif code[0] == '+':
                out += self.words([e[name]])
        return out

    def build(self):
        contents = self.contents()
        durations = {}
        for e in self.elements.values():
            if e['type'] == 'animation':
                for n, d in e['images']:
                    if durations.setdefault(n, d) != d:
                        raise ValueError(f'{n}: two durations, {durations[n]} and {d}')
        pieces = {n: self.compress(n, o, durations.get(n)) for n, (o, _) in contents.items()}
        pieces.update(self.expressions)
        for n, o in pieces.items():
            self.install(n, len(o))
        # A first dry run gives the size of the records, and so their place.
        address, self.address = self.address, lambda name: 0
        for n, e in self.elements.items():
            self.install(n, len(self.record(e)))
        self.address = address
        if self.errors:
            raise ValueError('not enough space:\n' + '\n'.join(self.errors))
        for n, e in self.elements.items():
            pieces[n] = self.record(e)
        out = [(self.addresses[n], o, n) for n, o in pieces.items()]
        out.append((PALETTE, read_palette(), 'world_palette'))
        out.sort()
        for (a, o, n), (b, _, m) in zip(out, out[1:]):
            if a + len(o) > b:
                raise ValueError(f'{n} ({a:08X}, {len(o)} bytes) overlaps {m} ({b:08X})')
        return out


def build(place=None):
    """Sorted [(address, data, name)], without reading the cartridge."""
    return Builder(place).build()


if __name__ == '__main__':
    extract(codec.read_rom())
