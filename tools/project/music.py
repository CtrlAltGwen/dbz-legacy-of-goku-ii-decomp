"""Sound: scores as text, samples as WAV.

    python3 tools/music.py    extract assets/music and data/music from the cartridge

Players: src/gameplay/sound.c (songs, effects), src/gameplay/services.c (Sample,
update_voice, mix_voice).

Sources:
- data/music/songs/NN.txt: tempo, speed, orders, then patterns. One text line per pattern row:

      07  1 C-4 05 40 A06 | 3 = . 32 . | 4 ^^^ . . .

  A cell holds a track (1 to 15), note (C-0 to B-9, ^^^ cuts), instrument, volume (0 to 64) and effect
  (S3M letter and hexadecimal parameter; @ = effect 27, delayed note). "=" repeats the previous
  value of the track, "." marks an absent field. The number at the start of a line is only a guide.
- assets/music/instruments/NN.wav and assets/music/sounds/NN.wav: 8-bit mono, at their own rate.
- data/music/instruments.csv and sounds.csv: play mode and loop start (the loop ends with the WAV).
- data/music/effects.csv, slides.csv, addresses.csv, symbols.csv: pointer tables, by name.
- data/music/masks.txt: common cell masks.
"""
import csv
import math
import struct
import wave
from pathlib import Path

import codec

ROOT = Path(__file__).resolve().parent.parent
DATA, ASSETS = ROOT / 'data/music', ROOT / 'assets/music'
BASE = 0x08000000

# Fixed places: the code and the other tables refer to them.
INSTRUMENTS, INSTRUMENT_RECORDS, INSTRUMENT_COUNT = 0x08313d10, 0x0837a524, 101
MASKS, MASK_COUNT = 0x0837a9e0, 14
SCORES, SONG_RECORDS, SONG_COUNT = 0x0837a9ee, 0x084047ac, 44
SOUNDS, SOUND_RECORDS, SOUND_COUNT = 0x08404b1c, 0x084b8658, 64
SERVICES, SERVICES_END, MUSIC_ADDRESS = 0x087d561c, 0x087d5630, 0x087d61a8
PERIODS, EFFECTS, SLIDES = 0x087d61ac, 0x087d638c, 0x087d694c
ADDRESSES, SINE, SAVE_ADDRESSES = 0x087d6964, 0x087d6974, 0x087d6d74

NOTES = ['C-', 'C#', 'D-', 'D#', 'E-', 'F-', 'F#', 'G-', 'G#', 'A-', 'A#', 'B-']
FIELDS = (1, 2, 4, 8)  # note, instrument, volume, effect; the four high bits mean "same value"
MODES = {'once': 0, 'loop': 1, 'ping_pong': 3}


class Error(Exception):
    pass


# ---------------------------------------------------------------- Computed tables.

def rounded(x):
    return math.floor(x + .5)


def period_table():
    """Frequency ratio of each note on 14 bits. Note 60 plays the sample at its own rate."""
    return struct.pack('<120I', *(rounded(2 ** (14 + (n - 60) / 12)) for n in range(120)))


def rise_table(step, bits, count):
    return struct.pack(f'<{count}H', *(rounded(2 ** (bits + i / step)) for i in range(count)))


def fall_table(step, count):
    return struct.pack(f'<{count}H', *(min(65535, rounded(2 ** (16 - i / step))) for i in range(count)))


def vibrato_table():
    return struct.pack('<64b', *(rounded(64 * math.sin(i * math.pi / 32)) for i in range(64)))


def sine_table():
    return struct.pack('<256i', *(math.trunc(65536 * math.sin(i * math.pi / 128)) for i in range(256)))


COMPUTED = [(PERIODS, period_table, 'periods'),
            (0x087d640c, lambda: rise_table(768, 15, 64), 'fine_rise'),
            (0x087d648c, lambda: rise_table(192, 14, 256), 'rise'),
            (0x087d668c, lambda: fall_table(768, 64), 'fine_fall'),
            (0x087d670c, lambda: fall_table(192, 256), 'fall'),
            (0x087d690c, vibrato_table, 'vibrato'),
            (SINE, sine_table, 'sine')]


# ---------------------------------------------------------------- Cells.

def note_text(n):
    if n == 255:
        return '^^^'
    if n >= 120:
        raise Error(f'note {n} outside the frequency table')
    return f'{NOTES[n % 12]}{n // 12}'


def note_value(t):
    return 255 if t == '^^^' else NOTES.index(t[:2]) + 12 * int(t[2:])


def effect_text(e, p):
    if e == 27:
        return f'@{p:02X}'
    if not 1 <= e <= 26:
        raise Error(f'effect {e} unknown')
    return f'{chr(64 + e)}{p:02X}'


def effect_value(t):
    return 27 if t[0] == '@' else ord(t[0]) - 64, int(t[1:], 16)


def decode_pattern(data, a, masks):
    """Pattern at a: (rows of text cells (track, note, instrument, volume, effect), position after it)."""
    count, a = data[a], a + 1
    last, rows = {}, []
    for _ in range(count):
        row = []
        while data[a]:
            head, a = data[a], a + 1
            track, kind = head & 15, head >> 4
            if kind == 0:
                mask, a = data[a], a + 1
                last[track] = mask
            elif kind == 1:
                mask = last[track]
            else:
                mask = masks[kind - 2]
            fields = []
            for bit in FIELDS:
                if mask & bit and mask & bit << 4:
                    raise Error(f'mask {mask:02x}: field both read and repeated')
                if mask & bit << 4:
                    fields.append('=')
                elif not mask & bit:
                    fields.append('.')
                elif bit == 8:
                    fields.append(effect_text(data[a], data[a + 1]))
                    a += 2
                else:
                    fields.append(note_text(data[a]) if bit == 1 else f'{data[a]:02d}')
                    a += 1
            row.append((track, *fields))
        rows.append(row)
        a += 1
    return rows, a


def encode_pattern(rows, masks):
    """Rule of the original converter: common mask, else previous mask of the track, else explicit."""
    if not 1 <= len(rows) <= 255:
        raise Error(f'{len(rows)} rows in a pattern')
    out, last = bytearray([len(rows)]), {}
    for row in rows:
        for track, *fields in row:
            if not 1 <= track <= 15:
                raise Error(f'track {track}')
            mask, values = 0, bytearray()
            for bit, field in zip(FIELDS, fields):
                if field == '=':
                    mask |= bit << 4
                elif field != '.':
                    mask |= bit
                    if bit == 1:
                        values.append(note_value(field))
                    elif bit == 8:
                        values.extend(effect_value(field))
                    else:
                        values.append(int(field))
            if mask in masks:
                out.append(masks.index(mask) + 2 << 4 | track)
            elif last.get(track) == mask:
                out.append(0x10 | track)
            else:
                out += bytes([track, mask])
                last[track] = mask
            out += values
        out.append(0)
    return bytes(out)


def read_song(path):
    song, pattern = {'patterns': []}, None
    for number, row in enumerate(path.read_text().splitlines(), 1):
        words = row.split()
        if not words or row.startswith('#'):
            continue
        try:
            if words[0] in ('tempo', 'speed'):
                song[words[0]] = int(words[1])
            elif words[0] == 'orders':
                song['orders'] = [int(x) for x in words[1:]]
            elif words[0] == 'pattern':
                pattern = (int(words[1]), [])
                song['patterns'].append(pattern)
            else:
                cells = []
                for cell in ' '.join(words[1:]).split('|'):
                    fields = cell.split()
                    if fields:
                        if len(fields) != 5:
                            raise Error('expected five fields')
                        cells.append((int(fields[0]), *fields[1:]))
                pattern[1].append(cells)
        except (Error, ValueError, TypeError, IndexError) as e:
            raise Error(f'{path.name}, line {number}: {e}') from e
    return song


# ---------------------------------------------------------------- Files.

def write_csv(name, header, rows):
    DATA.mkdir(parents=True, exist_ok=True)
    with (DATA / name).open('w', newline='') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerow(header)
        w.writerows(rows)


def read_csv(name):
    with (DATA / name).open(newline='') as f:
        return list(csv.DictReader(f))


def write_wav(path, data, frequency):
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(1)
        w.setframerate(frequency)
        w.writeframes(bytes(b ^ 128 for b in data))  # 8-bit WAV is unsigned


def read_wav(path):
    with wave.open(str(path), 'rb') as w:
        if w.getnchannels() != 1 or w.getsampwidth() != 1:
            raise Error(f'{path.name}: expected an 8-bit mono WAV')
        return bytes(b ^ 128 for b in w.readframes(w.getnframes())), w.getframerate()


# ---------------------------------------------------------------- Extraction.

# Names from src/gameplay/sound.c and addresses of its functions (bit 0: Thumb).
FUNCTIONS = {
    'start_note': 0x080202d1, 'effect_speed': 0x08020361, 'effect_jump': 0x08020377,
    'effect_volume_slide': 0x080203f5, 'effect_slide_down': 0x08020497, 'effect_slide_up': 0x08020525,
    'effect_reach': 0x08020635, 'effect_vibrato': 0x080206f1, 'effect_vibrato_volume': 0x08020795,
    'effect_reach_volume': 0x08020859, 'effect_offset': 0x08020959, 'effect_retrigger': 0x080209b1,
    'effect_tempo': 0x08020a29, 'effect_fine_vibrato': 0x08020a47, 'effect_pan': 0x08020a93,
    'effect_delay': 0x080209fd, 'reach_down': 0x080205b1, 'reach_up': 0x080205f3,
    'reach_up_louder': 0x08020ab3, 'reach_down_louder': 0x08020b17,
    'reach_up_softer': 0x08020ba9, 'reach_down_softer': 0x08020c0d}
MEMORY = {'SAVE': 0x0300389c, 'INTERRUPTS': 0x03000e3c, 'JOYPAD': 0x0300229c,
          'SOUND': 0x030026bc, 'MUSIC': 0x030026c8}


def extract(rom):
    word = lambda a: struct.unpack_from('<I', rom, a - BASE)[0]
    read = lambda a, n: rom[a - BASE:a - BASE + n]
    names = {v: k for k, v in {**FUNCTIONS, **MEMORY}.items()}
    write_csv('symbols.csv', ['name', 'address'],
              [(k, f'{v:08x}') for k, v in {**FUNCTIONS, **MEMORY}.items()])

    for name, start, table, count in (('instruments', INSTRUMENTS, INSTRUMENT_RECORDS, INSTRUMENT_COUNT),
                                      ('sounds', SOUNDS, SOUND_RECORDS, SOUND_COUNT)):
        kinds = {v: k for k, v in MODES.items()}
        rows, a = [], start
        for i in range(count):
            data, mode, zero, loop, end, frequency = struct.unpack('<IBBHHH', read(table + 12 * i, 12))
            if data != a or zero:
                raise Error(f'{name} {i}: unexpected record')
            write_wav(ASSETS / name / f'{i:02d}.wav', read(data, end), frequency)
            rows.append((i, kinds[mode], loop, end, frequency))
            a += end
        if any(read(a, table - a)) or table - a > 3:
            raise Error(f'{name}: unknown bytes before the table')
        write_csv(f'{name}.csv', ['number', 'mode', 'loop_start', 'length', 'frequency'], rows)

    masks = read(MASKS, MASK_COUNT)
    DATA.mkdir(parents=True, exist_ok=True)
    (DATA / 'masks.txt').write_text(
        '# Masks of kinds 2 to 15: 1 note, 2 instrument, 4 volume, 8 effect; the same × 16: repeated value.\n'
        + ' '.join(f'{m:02x}' for m in masks) + '\n')

    a = SCORES
    (DATA / 'songs').mkdir(exist_ok=True)
    for k in range(SONG_COUNT):
        patterns, orders, records, current_masks, tempo, speed, zero = struct.unpack(
            '<4IBBH', read(SONG_RECORDS + 20 * k, 20))
        following = word(SONG_RECORDS + 20 * (k + 1) + 4) if k + 1 < SONG_COUNT else SONG_RECORDS
        if (orders, records, current_masks, zero) != (a, INSTRUMENT_RECORDS, MASKS, 0) or (following - patterns) % 4:
            raise Error(f'song {k}: unexpected record')
        a = rom.index(255, orders - BASE) + BASE
        sequence, a = list(read(orders, a - orders)), a + 1
        rows = [f'# Song {k:02d}. Cell: track note instrument volume effect; = repeated value, . absent.',
                f'tempo {tempo}', f'speed {speed}', 'orders ' + ' '.join(map(str, sequence)), '']
        for i in range((following - patterns) // 4):
            if word(patterns + 4 * i) != a:
                raise Error(f'song {k}, pattern {i}: unexpected place')
            pattern, end = decode_pattern(rom, a - BASE, masks)
            if encode_pattern(pattern, masks) != rom[a - BASE:end]:
                raise Error(f'song {k}, pattern {i}: different encoding')
            a = end + BASE
            rows.append(f'pattern {i}')
            rows += [f'{n:02d}  ' + ' | '.join(' '.join(map(str, c)) for c in l) if l else f'{n:02d}'
                     for n, l in enumerate(pattern)]
            rows.append('')
        if patterns - a > 3 or any(read(a, patterns - a)):
            raise Error(f'song {k}: unknown bytes before the pattern table')
        a = following
        (DATA / f'songs/{k:02d}.txt').write_text('\n'.join(rows))

    write_csv('effects.csv', ['effect', 'letter', 'function'],
              [(i, '' if not i or i > 27 else effect_text(i, 0)[0], names[word(EFFECTS + 4 * i)]) for i in range(32)])
    write_csv('slides.csv', ['goal', 'volume', 'function'],
              [(('above', 'below')[i // 3], ('fixed', 'rises', 'falls')[i % 3],
                names[word(SLIDES + 4 * i)]) for i in range(6)])
    write_csv('addresses.csv', ['place', 'name'],
              [(f'{a:08x}', names[word(a)]) for a in (*range(SERVICES, SERVICES_END, 4), MUSIC_ADDRESS,
                                                     *range(ADDRESSES, SINE, 4),
                                                     SAVE_ADDRESSES, SAVE_ADDRESSES + 4)])
    print(f'{SONG_COUNT} songs, {INSTRUMENT_COUNT} instruments, {SOUND_COUNT} sounds')


# ---------------------------------------------------------------- Build.

def zone(start, end, blocks, name):
    """Store blocks (data, name, alignment) one after another. Return their addresses and the zero-filled chunks."""
    a, addresses, out = start, [], []
    for data, title, step in blocks:
        empty = -a % step
        if empty:
            out.append((a, bytes(empty), f'{name}/alignment'))
            a += empty
        addresses.append(a)
        out.append((a, data(a, addresses) if callable(data) else data, title))
        a += len(out[-1][1])
    if a > end:
        raise Error(f'{name}: {a - end} extra bytes, zone {start:08x}-{end:08x} is full')
    if a < end:
        out.append((a, bytes(end - a), f'{name}/rest'))
    return addresses, out


def build():
    """All the sound data."""
    names = {l['name']: int(l['address'], 16) for l in read_csv('symbols.csv')}
    pointers = lambda entries: struct.pack(f'<{len(entries)}I', *(names[n] for n in entries))
    out = []

    for name, start, table, count in (('instruments', INSTRUMENTS, INSTRUMENT_RECORDS, INSTRUMENT_COUNT),
                                      ('sounds', SOUNDS, SOUND_RECORDS, SOUND_COUNT)):
        rows = read_csv(f'{name}.csv')
        if [int(l['number']) for l in rows] != list(range(count)):
            raise Error(f'{name}.csv: expected numbers 0 to {count - 1}')
        sounds = [read_wav(ASSETS / name / f'{i:02d}.wav') for i in range(count)]
        addresses, chunks = zone(start, table, [(d, f'{name}/{i:02d}', 1) for i, (d, _) in enumerate(sounds)], name)
        out += chunks
        records = bytearray()
        for i, (l, a, (data, frequency)) in enumerate(zip(rows, addresses, sounds)):
            loop = int(l['loop_start'])
            if not (loop < len(data) < 65536 and frequency < 65536):
                raise Error(f'{name}/{i:02d}.wav: {len(data)} samples at {frequency} Hz, loop at {loop}')
            records += struct.pack('<IBBHHH', a, MODES[l['mode']], 0, loop, len(data), frequency)
        out.append((table, bytes(records), f'{name}/records'))

    masks = bytes.fromhex((DATA / 'masks.txt').read_text().splitlines()[1])
    if len(masks) != MASK_COUNT:
        raise Error(f'masks.txt: expected {MASK_COUNT} masks')
    out.append((MASKS, masks, 'songs/masks'))

    blocks, markers, settings = [], [], []
    for k in range(SONG_COUNT):
        m = read_song(DATA / f'songs/{k:02d}.txt')
        count = len(m['patterns'])
        if [i for i, _ in m['patterns']] != list(range(count)):
            raise Error(f'song {k}: expected patterns 0 to {count - 1}, in order')
        if not m['orders'] or any(not 0 <= o < count for o in m['orders']):
            raise Error(f'song {k}: order without a pattern')
        title, first = f'songs/{k:02d}', len(blocks)
        blocks.append((bytes(m['orders'] + [255]), f'{title}/orders', 1))
        for i, rows in m['patterns']:
            for l in rows:
                for c in l:
                    if c[2] not in ('=', '.') and int(c[2]) >= INSTRUMENT_COUNT:
                        raise Error(f'song {k}, pattern {i}: instrument {c[2]}')
            blocks.append((encode_pattern(rows, masks), f'{title}/pattern {i:02d}', 1))
        table = lambda a, addresses, p=first + 1, n=count: struct.pack(f'<{n}I', *addresses[p:p + n])
        markers.append((len(blocks), first))
        blocks.append((table, f'{title}/patterns', 4))
        settings.append((m['tempo'], m['speed']))
    addresses, chunks = zone(SCORES, SONG_RECORDS, blocks, 'songs')
    out += chunks
    out.append((SONG_RECORDS, b''.join(
        struct.pack('<4IBBH', addresses[patterns], addresses[orders], INSTRUMENT_RECORDS, MASKS, *r, 0)
        for (patterns, orders), r in zip(markers, settings)), 'songs/records'))

    out += [(a, f(), f'tables/{name}') for a, f, name in COMPUTED]
    effects, slides = ([l['function'] for l in read_csv(f)] for f in ('effects.csv', 'slides.csv'))
    if len(effects) != 32 or len(slides) != 6:
        raise Error('expected 32 effects and 6 slides')
    out += [(EFFECTS, pointers(effects), 'tables/effects'), (SLIDES, pointers(slides), 'tables/slides')]
    out += [(int(l['place'], 16), pointers([l['name']]), f'addresses/{l["name"]}') for l in read_csv('addresses.csv')]

    out.sort()
    for (a, data, name), (b, _, other) in zip(out, out[1:]):
        if a + len(data) > b:
            raise Error(f'{name} overlaps {other}')
    return out


if __name__ == '__main__':
    extract(codec.read_rom())
