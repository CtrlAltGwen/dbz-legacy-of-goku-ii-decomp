"""Adjust the stack frame and the Thumb references of first_response."""
from pathlib import Path
from struct import pack, unpack
from compact_commands import link_call

raw = Path("build/response_fit.raw").read_bytes()
ops = list(unpack("<50H", raw[:100]))
if (raw[100:] != pack("<I", 0x40c) or ops[:2] != [0xb5f0, 0xb083]
        or ops[5:11] != [0x1d03, 0x6844, 0x3c01, 0xd40f, 0x9301, 0x9a01]
        or ops[25] != 0x4b0c or ops[45:49] != [0xb003, 0xbcf0, 0xbc02, 0x4708]):
    raise ValueError("Incompatible GCC sequence for first_response")

# The saved word of r3 is used as a local variable. The return restores
# the Thumb PC directly, without the three words reserved by GCC.
ops[45:] = [0xbdf8]
ops[9:11] = [0x9300, 0x9a00]
# Compute the pointer only for a non-empty list.
ops[5:9] = [ops[6], ops[7], 0xd410, ops[5]]
ops[:2] = [0xb5f8]
# Read the counter on entry, before the register copies.
ops.insert(1, ops.pop(4))

# Shared constant at 0801E7F4 and method calls through bx r3.
base = 0x1e61a
ops[24] = 0x4b00 | ((0x1e7f4 - ((base + 48 + 4) & ~3)) // 4)
for index in (18, 37):
    link_call(ops, index, base, 0x221de)
Path("build/response_fit.bin").write_bytes(pack("<45H", *ops))
