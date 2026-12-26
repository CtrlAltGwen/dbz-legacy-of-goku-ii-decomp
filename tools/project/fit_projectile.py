"""Adapt the short shot methods compiled with GCC Thumb 14.2.1."""
from struct import pack, unpack_from

from compact_commands import link_call


def install_shots(image, code, offsets):
    def read(name, count):
        return list(unpack_from(f"<{count}H", code, offsets[name]))

    def place(start, end, ops):
        assert len(ops)*2 == end-start
        image[start:end] = pack(f"<{len(ops)}H", *ops)

    # Direct Thumb call, with the same four-word frame.
    ops = read("ki_enter", 16)
    assert ops[:4] == [0xb570, 0x4b06, 0x0005, 0x000c]
    assert ops[10:13] == [0xbc70, 0xbc01, 0x4700] and ops[14:] == [0x1c0d, 0x0801]
    ops = [ops[0], *ops[2:4], 0xf7ff, 0xfffe, *ops[6:10], 0xbd70]
    link_call(ops, 3, 0x127a8, 0x11c0c)
    place(0x127a8, 0x127bc, ops)

    # Reuse table 0802CA1C and isolate the B bit before the branch.
    ops = read("ki_input", 10)
    assert ops[:4] == [0x4b03, 0x881b, 0x079b, 0xd501] and ops[8:] == [0x22b0, 0x0300]
    place(0x1284e, 0x12860, [0x4b5a, 0x681b, 0x8a9b, ops[2], 0x0fdb, 0xd001, *ops[4:7]])

    # Load the impact animation constant located at 08018220.
    ops = read("ki_impact", 8)
    assert ops[2] == 0x4b01 and ops[6:] == [0x8e14, 0x0830]
    ops[2] = 0x4b75
    place(0x18044, 0x1804e, ops[:5])

    # Leaf function. Save r5 instead of LR to return with BX LR.
    ops = read("shot_bounds", 24)
    assert ops[1] == 0xb510 and ops[21:] == [0xbc10, 0xbc01, 0x4700]
    ops[1] = 0xb430
    # Space out the ROM accesses (anchors, then sizes) as on ARM7.
    order = [1, 4, 0, 6, 3, 5, 7, 16, 8, 10, 2, 9, 11, 17, 12, 13, 14, 15, 19, 18, 20]
    place(0x1aea0, 0x1aece, [*(ops[i] for i in order), 0xbc30, 0x4770])

    # Keep the manager in r6 across the three direct calls.
    ops = read("ki_spawn", 28)
    assert ops[:5] == [0xb570, 0x4b0a, 0x0004, 0x480a, 0x000d]
    assert ops[7:12] == [0x28ff, 0xdd09, 0x0021, 0x002a, 0x2000]
    assert ops[24:26] == [0x13b0, 0x0300]
    bl = [0xf7ff, 0xfffe]
    spawn = [ops[0], 0x4e0c, ops[4], ops[2], 0x3e0c, 0x6870, *bl,
             0x21ff, 0x3101, 0x4288, 0xdb08, *ops[9:12], *bl,
             ops[15], 0x6870, *bl, 0xbd70]
    for index, dest in ((6, 0x1e580), (15, 0x17fb8), (19, 0x1e0c8)):
        link_call(spawn, index, 0x181e0, dest)
    place(0x181e0, 0x1820c, spawn)

    # Reuse the constants at 0801B0D4 and call the manager directly.
    ops = read("shot_init", 38)
    assert ops[:9] == [0xb570, 0x0004, 0x4b0d, 0x81c1, 0x6003, 0x4b0d, 0x6818, 0x4b0d, 0x0015]
    assert ops[11] == 0x4b0c and ops[14] == 0x81a0 and ops[18] == 0xd005
    assert ops[26:29] == [0xbc70, 0xbc02, 0x4708]
    assert ops[30:] == [0x3ecc, 0x0802, 0xda04, 0x0802, 0xdfbd, 0x0801, 0x53e8, 0x0802]
    # As on ARM7, read the side as a word after two additions to the base.
    # GCC's indexed byte read shifts seven audio blocks on the home screen.
    assert ops[19:25] == [0x7c2b, 0x7523, 0x23b6, 0x005b, 0x5ceb, 0x7563]
    init = [*ops[:2], 0x4b98, ops[8], ops[4], 0x4b98, ops[3], ops[6], *bl,
            ops[14], 0x4b96, *ops[12:14], *ops[15:20], 0x35ff, 0x3541,
            ops[20], 0x6aeb, *ops[24:26], 0xbd70]
    link_call(init, 8, 0x1ae6c, 0x1dfbc)
    place(0x1ae6c, 0x1aea0, init)
