"""Shared access to the game data: ROM reading (extraction only), decoding, encoding.

decode(data, at)   reads a compressed stream without header (pure Python or codec.c, same result)
encode(raw)        makes a stream that decode and the game can read, 5% shorter than the original
block(data, at)    reads a block with a header (format, size); encode_block(raw) writes it

codec.c is compiled on first use by the host compiler. Without a compiler, everything runs in
Python: same decoding, but simpler encoding, about 4% longer than the original.
"""
import ctypes
import hashlib
import os
import subprocess
import tempfile
from functools import lru_cache
from pathlib import Path
from struct import error as StructError, pack, unpack_from

BASE = 0x08000000
HERE = Path(__file__).resolve().parent
MAXIMUM = 0x3FE00


def read_rom():
    return Path("reference/eu.gba").read_bytes()


@lru_cache(None)
def _codec():
    """Library compiled from codec.c, or None. ALFP_CODEC=python forces the fallback."""
    if os.environ.get("ALFP_CODEC") == "python":
        return None
    source = HERE / "codec.c"
    try:
        name = "codec-" + hashlib.sha256(source.read_bytes()).hexdigest()[:12] + ".so"
        places = [HERE, Path(tempfile.gettempdir()) / f"alfp-codec-{os.getuid()}"]
        for place in places:
            if place == HERE or (place.is_dir() and place.stat().st_uid == os.getuid()):
                if (place / name).exists():
                    return _load(place / name)
        for place in places:
            try:
                place.mkdir(mode=0o700, exist_ok=True)
                if place.stat().st_uid != os.getuid():
                    continue
                fd, temporary = tempfile.mkstemp(suffix=".so", dir=place)
                os.close(fd)
            except OSError:
                continue
            try:
                subprocess.run([os.environ.get("HOSTCC", "gcc"), "-O2", "-shared", "-fPIC", str(source),
                                "-o", temporary], check=True, capture_output=True)
                os.replace(temporary, place / name)
            finally:
                if os.path.exists(temporary):
                    os.unlink(temporary)
            return _load(place / name)
    except (OSError, subprocess.CalledProcessError):
        pass
    return None


def _load(path):
    so = ctypes.CDLL(str(path))
    so.decode.restype = so.encode.restype = ctypes.c_long
    return so


# --- Decoding ---

def decode(data, at=0, maximum=MAXIMUM):
    """Stream without header: (decoded bytes, position after the stream), or None."""
    maximum, so = min(maximum, MAXIMUM), _codec()
    if not so:
        return _decode(data, at, maximum)
    data = bytes(data)
    out, end = ctypes.create_string_buffer(maximum + 1), ctypes.c_uint32()
    n = so.decode(data, ctypes.c_long(len(data)), ctypes.c_uint32(at), out, ctypes.c_long(maximum),
                  ctypes.byref(end))
    return None if n < 0 else (out.raw[:n], end.value)


def _decode(data, at, maximum):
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
                    piece = bytes(out[-d:len(out) - d + count] if count < d else out[-d:])
                    out += (piece * (count // d + 1))[:count]
            if len(out) > maximum:
                return None
    except (ValueError, IndexError, StructError):
        return None


def _bias(d):
    return 3 if d >= 0x10000 else 2 if d >= 0x37FF else 1 if d >= 0x27F else 4 if d <= 127 else 0


# --- Encoding ---

def encode(raw):
    """Stream without header, padded to a word. It is read back and compared before being returned."""
    raw = bytes(raw)
    if len(raw) > MAXIMUM:
        raise ValueError(f"{len(raw)} bytes to compress, at most {MAXIMUM}")
    so = _codec()
    if so:
        size = len(raw) * 2 + 64
        out = ctypes.create_string_buffer(size)
        n = so.encode(raw, ctypes.c_long(len(raw)), out, ctypes.c_long(size))
        if not 0 <= n <= size:
            raise MemoryError("encoding failed")
        stream = out.raw[:n]
    else:
        stream = _encode(raw)
    if decode(stream) != (raw, len(stream)):
        raise AssertionError("encoded stream reads back differently")
    return stream


def _encode(data):
    """Fallback: first profitable copy found, eight-bit bytes."""
    out = ["001000001"]  # eight bits per byte

    def gamma(v):
        digits = bin(v)[3:]
        return "".join(b + "1" for b in digits[:-1]) + digits[-1] + "0"

    p, last, seen, n = 0, 1, {}, len(data)
    while p < n:
        best, code, length = 0, "", 1
        for d in {last, *(p - q for q in seen.get(data[p:p + 3], ())[-32:])}:
            if d > p:
                continue
            l = 0
            while p + l < n and data[p + l] == data[p + l - d]:
                l += 1
            extra = _bias(d)
            if d == last and l >= 2:
                c = "0100" + gamma(l)
            elif l >= extra + 2:
                c = "01" + gamma((d >> 8) + 3) + f"{d & 255:08b}" + gamma(l - extra)
            elif d < 128 and 2 <= l <= 5:
                c = f"000{d:07b}{l - 2:02b}"
            else:
                continue
            if 8 * l - len(c) > best:
                best, code, length, kept = 8 * l - len(c), c, l, d
        if best:
            last = kept
        else:
            back = next((b for b in range(1, min(p, 14) + 1) if data[p - b] == data[p]), None)
            code = "0010001" if not data[p] else f"001{back + 1:04b}" if back else f"1{data[p]:08b}"
        out.append(code)
        for q in range(p, p + length):
            seen.setdefault(data[q:q + 3], []).append(q)
        p += length
    text = "".join(out) + "0" * 12
    text += "0" * (-len(text) % 32)
    return b"".join(pack("<I", int(text[i:i + 32], 2)) for i in range(0, len(text), 32))


# --- Blocks with a header ---

def block(data, at):
    """Block with a header (format, size): (bytes, position after the block), or None."""
    if at + 8 > len(data):
        return None
    kind, size = unpack_from("<iI", data, at)
    if kind == 0 and at + 8 + size <= len(data):
        return data[at + 8:at + 8 + size], at + 8 + size
    if kind in (1, 2) and 0 < size <= MAXIMUM:
        got = decode(data, at + 8, size)
        if got and len(got[0]) == size:
            return got
    return None


def encode_block(raw, format=1):
    """Block with a header. Format 0 holds raw bytes, any other a compressed stream."""
    return pack("<iI", format, len(raw)) + (encode(raw) if format else bytes(raw))
