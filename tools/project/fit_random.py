"""Place the two Thumb functions at 080218AC and 080218CC."""
from pathlib import Path
from struct import pack, unpack

raw = Path("build/random_fit.raw").read_bytes()
draw = list(unpack("<16H", raw[:32]))
pool = raw[32:44]
below = list(unpack("<11H", raw[44:66]))

# The three constants already exist at 080218F8, 44 bytes further.
if pool != pack("<3I", 0x03003890, 0x02cbbc71, 0x0632d80f):
    raise ValueError("Incompatible generator constants")
for i, load in ((0, 0x4a07), (2, 0x4907), (9, 0x4905)):
    if draw[i] != load:
        raise ValueError(f"Unexpected Thumb load at +{2*i:#x}")
    draw[i] += 44 // 4

# Removing the table brings the BL 12 bytes closer. The caller is Thumb
# as in the game, which allows returning with pop {r4, pc}.
if below[:4] != [0xb510, 0x0004, 0xf7ff, 0xffe6] or below[8:] != [0xbc10, 0xbc02, 0x4708]:
    raise ValueError("Incompatible GCC sequence for random_below")
below[3] += 12 // 2
below[8:] = [0xbd10]
Path("build/random_fit.bin").write_bytes(pack("<25H", *draw, *below))
