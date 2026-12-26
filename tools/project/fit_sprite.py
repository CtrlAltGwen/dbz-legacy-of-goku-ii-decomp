"""Place the Thumb destructor shared by sprites in its 35 slots."""
from struct import pack, unpack_from

from compact_commands import link_call


def install_destructors(image, code, start, slots):
    """`slots`: {address: rank of the manager}"""
    # GCC 14.2.1 saves r4-r6 and LR, uses r3 for the constants and calls
    # two relays. Replace the relays with BL instructions to the engine.
    ops = unpack_from("<24H", code, start)
    assert ops[:11] == (0xb570, 0x4b0b, 0x000d, 0x6003, 0x8981, 0x4b0a, 0x0004,
                        0x4299, 0xd003, 0x4809, 0x4b09)
    assert ops[13:18] == (0x4b09, 0x6023, 0x2d00, 0xd003, 0x0020)
    assert ops[21:] == (0xbc70, 0xbc01, 0x4700)
    table, sentinel, manager, release_tile, final, free = unpack_from("<6I", code, start+48)
    assert (manager, release_tile, free) == (0x030013b0, 0x0801de75, 0x0801f5c1)
    for offset, slot in slots.items():
        # The module's local table holds the manager at +0, +4 or +8.
        pool = unpack_from("<4I", image, offset+44)
        assert (pool[0], pool[1], pool[3]) == (table, sentinel, final)
        # Realign the four literal LDRs and move up the copy of r0 to r4.
        body = [ops[0], ops[6], 0x4b09, *ops[2:5], 0x4b08, ops[7], ops[8],
                0x4808, 0x6800 + (slot << 6), 0xf7ff, 0xfffe, 0x4b07,
                ops[14], ops[15], 0xd002, ops[17], 0xf7ff, 0xfffe, 0xbd70]
        link_call(body, 11, offset, release_tile - 0x08000001)
        link_call(body, 18, offset, free - 0x08000001)
        image[offset:offset+42] = pack("<21H", *body)
