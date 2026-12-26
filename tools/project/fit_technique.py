"""Place ready_2 and start_2 in the 52 bytes at 08017170."""
from pathlib import Path
from struct import pack, unpack
from compact_commands import link_call

raw = Path("build/technique_fit.raw").read_bytes()
ready = list(unpack("<14H", raw[:28]))
start = list(unpack("<14H", raw[32:]))
if ready[1] != 0x4b06 or ready[6] != 0x4770 or ready[13] != 0xe7f7:
    raise ValueError("Incompatible GCC sequence for ready_2")
if start[9:] != [0xf7ff, 0xfffe, 0xbc10, 0xbc01, 0x4700] or start[0] != 0xb510:
    raise ValueError("Incompatible GCC sequence for start_2")

# Reuse the constant at 08017384 and return directly if ki is missing.
ready[1] = 0x4b00 | ((0x17384 - 0x17174) // 4)
ready[13] = ready[6]
# The BL at 0801719E reaches the game's Thumb trampoline bx r2.
link_call(start, 9, 0x1718c, 0x221dc)
start[11:] = [0xbd10]
Path("build/technique_fit.bin").write_bytes(pack("<26H", *ready, *start))
