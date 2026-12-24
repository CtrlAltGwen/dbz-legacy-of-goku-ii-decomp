"""Export indexed graphics from the European ALFP revision 0 cartridge."""

import argparse
import csv
import hashlib
from pathlib import Path
from struct import error as StructError, unpack_from
from tempfile import TemporaryDirectory
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
BASE = 0x08000000
SHA256 = "a51382a23fbfba425074fc75821ac653b56134648c31ef80a26181e256a54925"


def _decoder(data, at, maximum):
    word, left, pos = 0, 0, at

    def bits(n):
        nonlocal word, left, pos
        while left < n:
            word = (word & (1 << left) - 1) << 32 | unpack_from("<I", data, pos)[0]
            pos, left = pos + 4, left + 32
        left -= n
        return word >> left & (1 << n) - 1

    def gamma():
        v = 1
        while True:
            pair = bits(2)
            v = v << 1 | pair >> 1
            if v >> 24:
                raise ValueError
            if not pair & 1:
                return v

    out, literal_bits, base, low, d = bytearray(), 0, 0, 8, 1
    try:
        while True:
            if bits(1):
                if not literal_bits:
                    return None
                out.append(bits(literal_bits) + base & 255)
            else:
                if bits(1):
                    high = gamma()
                    if high == 2:
                        count = gamma()
                    else:
                        d = (high - 3 << low) + bits(low)
                        count = gamma() + _bias(d)
                elif bits(1):
                    back = bits(4) - 1
                    if back > len(out):
                        return None
                    if back >= 0:
                        out.append(out[-back] if back else 0)
                    elif bits(1):
                        while True:
                            if len(out) + 256 > maximum:
                                return None
                            out += bytes(bits(8) for _ in range(256))
                            if not bits(1):
                                break
                    else:
                        literal_bits = 7 + bits(1)
                        base = bits(8) if literal_bits == 7 else 0
                    count = 0
                else:
                    near, count = bits(7), bits(2)
                    if near:
                        d, count = near, count + 2
                    elif count:
                        low, count = bits(count + 3), 0
                        if low > 24:
                            return None
                    else:
                        return bytes(out), pos
                if count:
                    if not 0 < d <= len(out) or len(out) + count > maximum:
                        return None
                    piece = bytes(
                        out[-d : len(out) - d + count] if count < d else out[-d:]
                    )
                    out += (piece * (count // d + 1))[:count]
            if len(out) > maximum:
                return None
    except (ValueError, IndexError, StructError):
        return None


def _bias(d):
    return (
        3
        if d >= 0x10000
        else 2
        if d >= 0x37FF
        else 1
        if d >= 0x27F
        else 4
        if d <= 127
        else 0
    )


def read_pixels(rom, row):
    start = int(row["address"], 16) - BASE
    size = int(row["size"])
    mode = row["encoding"]
    if mode == "block":
        kind, expected = unpack_from("<II", rom, start)
        if expected != size or kind not in (0, 1, 2):
            raise ValueError(f"Invalid block at {row['address']}")
        start += 8
        mode = "stream" if kind else "raw"
    if mode in ("buffer", "animation"):
        start += 4
    if mode in ("stream", "animation"):
        result = _decoder(rom, start, size)
        if not result or len(result[0]) != size:
            raise ValueError(f"Invalid stream at {row['address']}")
        return result[0]
    return rom[start : start + size]


def font(data):
    words = unpack_from(f"<{len(data) // 2}H", data)
    offsets = words[:256]
    stride = max(words[o] for o in offsets if o) + 1
    image = Image.new("1", (16 * stride, 256))
    for code, offset in enumerate(offsets):
        if not offset:
            continue
        for x in range(words[offset]):
            column = words[offset + 1 + x]
            for y in range(16):
                if column & 1 << y:
                    image.putpixel((code % 16 * stride + x, code // 16 * 16 + y), 255)
    return image


def palette(rom, row):
    start = int(row["palette"], 16) - BASE
    if start == 0x2A9E8:
        return rom[start : start + 768]
    sprite = row["group"] == "sprites"
    count = 5 if start == 0x7D619E else 256
    colors = unpack_from(f"<{count}H", rom, start)
    indices = range(count)
    if row["remap"]:
        pos = int(row["remap"], 16) - BASE
        indices = rom[pos : pos + 256]
    channels = ((colors[i] >> shift) & 31 for i in indices for shift in (0, 5, 10))
    return bytes(c * 255 // 31 if sprite else (c << 3) | (c >> 2) for c in channels)


def render(rom, row):
    raw = read_pixels(rom, row)
    if row["layout"] == "font":
        return font(raw)
    w, h, frames = (int(row[k]) for k in ("width", "height", "frames"))
    width = w * frames
    if row["layout"] == "tiles":
        # The last row of a map page may contain fewer than 16 tiles.
        pixels = bytearray(width * h)
        raw = raw.ljust(len(pixels), b"\0")
        at = 0
        for frame in range(frames):
            for y in range(0, h, 8):
                for x in range(frame * w, (frame + 1) * w, 8):
                    for line in range(8):
                        pos = (y + line) * width + x
                        pixels[pos : pos + 8] = raw[at : at + 8]
                        at += 8
        raw = bytes(pixels)
    image = Image.frombytes("P", (width, h), raw)
    image.putpalette(palette(rom, row))
    if row["group"] == "sprites":
        image.info["transparency"] = 0
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    args = parser.parse_args()
    output = ROOT / "assets"
    try:
        if output.exists():
            parser.error("Move the existing assets directory before extracting again.")
        rom = args.rom.read_bytes()
        if hashlib.sha256(rom).hexdigest() != SHA256:
            parser.error("Expected an unmodified European ALFP revision 0 ROM.")
        with TemporaryDirectory(prefix=".extract-", dir=ROOT) as temp:
            folder = Path(temp)
            with Path(__file__).with_name("graphics.csv").open() as source:
                for count, row in enumerate(csv.DictReader(source), 1):
                    path = folder / row["group"] / f"{row['address'].lower()}.png"
                    path.parent.mkdir(exist_ok=True)
                    render(rom, row).save(path)
            folder.rename(output)
    except (OSError, ValueError, StructError) as error:
        parser.error(str(error))
    print(f"Extracted {count} graphics to {output}")


if __name__ == "__main__":
    main()
