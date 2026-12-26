"""Place the record loader at 08008F40."""
from pathlib import Path
from struct import pack, unpack
from compact_commands import link_call

raw = Path("build/load_fit.raw").read_bytes()
ops = list(unpack("<42H", raw[:84]))
if (raw[84:] != bytes(4) or ops[12] != 0x4b0e or ops[27] != 0xd105
        or ops[33] != 0xe002 or ops[37:41] != [0xb05c, 0xbc70, 0xbc01, 0x4700]):
    raise ValueError("Incompatible GCC sequence for load_record")

# Reuse the constant at 08009104. Load the service right before the BL.
ops[12] = 0x4800 | ((0x9104 - 0x8f5c) // 4)
if ops[13] != 0x6818:
    raise ValueError("Unexpected storage table read")
ops.pop(13)
ops.insert(16, 0x6800)  # ldr r0, [r0]; r3 now holds the length.
# Put the Thumb return on the valid path, as in the ROM.
ops[27] = 0xd106
ops[33:] = [ops[37], 0xbd70, *ops[34:37], 0xe7f9]
ops.insert(25, 0x46c0)  # Two cycles between the Adler return and the comparison.
for index, target in ((6, 0x8bc8), (17, 0x219d6), (23, 0x219ee),
                      (32, 0x22358), (37, 0x8bc8)):
    link_call(ops, index, 0x8f40, target)
Path("build/load_fit.bin").write_bytes(pack("<40H", *ops))
