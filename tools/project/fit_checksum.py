"""Adjust the stack frame and the two modulo 65521 calls."""
from pathlib import Path
from struct import pack, unpack
from compact_commands import link_call

raw = Path("build/checksum_fit.raw").read_bytes()
ops = list(unpack("<46H", raw[:92]))
if (raw[92:] != pack("<I", 5552) or ops[:6] != [0xb5f0, 0xb083, 4, 0x4b15, 0x9300, 0x9101]
        or ops[10] != 0x9f01 or ops[14] != 0xab01 or ops[19] != 0x9701
        or ops[41:45] != [0xb003, 0xbcf0, 0xbc02, 0x4708]):
    raise ValueError("Incompatible GCC sequence for save_checksum")

# Push the length with r0 and reserve one word for the maximum.
# The length moves from sp+4 to sp+8. The frame size stays at 32 bytes.
ops[:2] = [0xb5f3, 0xb081]
ops[3:9] = [0x9902, 0x4b17, ops[6], ops[7], ops[8], ops[4]]
for i in (10, 14, 19):
    ops[i] += 1
ops[42:] = [0xbdf0]
for index in (30, 34):
    link_call(ops, index, 0x219ee, 0x283a0)
Path("build/checksum_fit.bin").write_bytes(pack("<43H", *ops))
