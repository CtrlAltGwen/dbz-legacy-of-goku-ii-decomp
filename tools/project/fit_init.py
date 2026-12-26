"""Fit GCC's Thumb output into the 74-byte slot of the ROM."""
from pathlib import Path
from struct import pack, unpack

code = Path("build/init_fit.raw").read_bytes()
if len(code) != 76:
    raise ValueError("Unexpected size for init_record_fit")
ops = list(unpack("<28H", code[:56]))
pool = list(unpack("<5I", code[56:]))


def replace(index, before, after):
    if ops[index:index+len(before)] != before:
        raise ValueError(f"Incompatible GCC code at +{2*index:#x}")
    ops[index:index+len(before)] = after


# Leaf function. Save r4/r5 like the ROM and return with bx lr.
replace(2, [0xb510], [0xb430])
replace(25, [0xbc10, 0xbc01, 0x4700], [0xbc30, 0x4770])
# Program DMA3 before the increment of 119 and spend the two cycles
# saved by the return between the two fills.
replace(19, [0x3077, 0x609c], [0x609c, 0x3077, 0x46c0])
# Reuse the character pointer at 08008E44 (+0x27C).
# The last constant takes its place at +56.
if pool != [0x0802a868, 0x040000d4, 0x8400002a, 0x03003910, 0x81000019]:
    raise ValueError("Incompatible GCC constants")
replace(3, [0x4a0c], [0x4a00 | ((0x27c-8)//4)])
replace(14, [0x4c0a], [0x4c00 | ((56-32)//4)])
pool[0] = pool.pop()
Path("build/init_fit.bin").write_bytes(pack("<28H4I", *ops, *pool))
