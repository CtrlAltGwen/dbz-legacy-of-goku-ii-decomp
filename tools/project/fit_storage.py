"""Place the two mirror accesses and link the ROM services."""
from pathlib import Path
from struct import pack, unpack

from compact_commands import link_call

raw = Path("build/storage_fit.raw").read_bytes()
write = list(unpack("<54H", raw[:108]))
read = list(unpack("<12H", raw[128:152]))
if (raw[108:128] != pack("<5I", 0, 0x040000d4, 0, 0x04000200, 0)
        or raw[152:] != pack("<2I", 0, 0x040000d4)
        or write[:2] != [0xb5f0, 0xb083] or write[25] != 0x9301
        or write[42] != 0x9a01 or write[49:53] != [0xb003, 0xbcf0, 0xbc01, 0x4700]):
    raise ValueError("Incompatible GCC sequence for write_storage")

# The saved word of r3 holds IE. Direct return to Thumb code.
write[25], write[42] = 0x9300, 0x9a00
write[49:] = [0xbdf8]
write[:2] = [0xb5f8]


def literal(ops, base, index, expected, target):
    pc = (base + index*2 + 4) & ~3
    if ops[index] != expected or not 0 <= target-pc <= 1020 or (target-pc) % 4:
        raise ValueError(f"Incompatible literal load at {base+index*2:#x}")
    ops[index] = (expected & 0xff00) | ((target-pc) // 4)


for index, expected, target in ((7, 0x4b16, 0x21a48), (10, 0x4b16, 0x21a50),
                                (18, 0x4b13, 0x21a44), (22, 0x4a12, 0x21a4c),
                                (42, 0x4b08, 0x21a4c), (44, 0x4b08, 0x21a44)):
    literal(write, 0x21974, index, expected, target)
for index, target in ((20, 0x2106a), (36, 0x22160), (46, 0x21080)):
    link_call(write, index, 0x21974, target)
literal(read, 0x219d6, 0, 0x4805, 0x21a48)
literal(read, 0x219d6, 3, 0x4805, 0x21a50)
Path("build/storage_fit.bin").write_bytes(pack("<61H", *write, *read))
