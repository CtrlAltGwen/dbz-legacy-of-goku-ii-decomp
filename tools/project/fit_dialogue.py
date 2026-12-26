"""Adapt the Thumb returns and direct calls of the text routines to the ROM."""
from pathlib import Path
from struct import pack, unpack

from compact_commands import link_call


def install_text(image):
    raw = Path("build/text_fit.raw").read_bytes()
    ops = list(unpack("<66H", raw))
    init, width, glyph, chars = ops[:28], ops[28:35], ops[35:48], ops[48:]

    # A single POP to PC, since every caller is Thumb. Restore the rectangle
    # and position accesses to their original bus order.
    assert init[15:] == [0xc608, 0x3c10, 0x2300, 0x60c5, 0x7003, 0x7043, 0xcc0c,
                         0x330c, 0x6042, 0x6083, 0xbc70, 0xbc02, 0x4708]
    init = [*init[:16], init[17], *init[18:21], init[16], init[21],
            init[23], init[22], init[24], 0xbd70]
    link_call(init, 6, 0x1fa3c, 0x1f53c)

    # The x,y pair is at SP+4 in the 16-byte frame. Avoid the three useless
    # writes of GCC's PUSH into the local variables.
    assert glyph[:8] == [0xb507, 0x6843, 0x9300, 0x6883, 0x3b0c, 0x9301, 0x466a, 0x6a03]
    assert glyph[10:] == [0xb003, 0xbc01, 0x4700]
    glyph = [0xb500, glyph[1], 0xb083, 0x9301, *glyph[3:5], 0x9302, glyph[7],
             0xaa01, *glyph[8:11], 0xbd00]
    link_call(glyph, 9, 0x1fc92, 0x221de)

    # Advance the string after LDRB. Decrement after the BL so that BNE
    # uses the SUBS flags directly, without a separate CMP.
    assert chars[5:10] == [0x7829, 0x003a, 0x0030, 0x6a33, 0x3c01]
    assert chars[12:] == [0x3501, 0x2c00, 0xd1f5, 0xbcf8, 0xbc01, 0x4700]
    chars = [*chars[:6], chars[12], *chars[6:9], *chars[10:12], chars[9], 0xd1f6, 0xbdf8]
    link_call(chars, 10, 0x1fac8, 0x221de)

    for offset, size, body in ((0x1fa3c, 52, init), (0x1faba, 14, width),
                               (0x1fac8, 30, chars), (0x1fc92, 26, glyph)):
        image[offset:offset+size] = pack(f"<{size//2}H", *body)

    # Do not overwrite draw_format, which sits between the two routines.
    lines = Path("build/text_lines.bin").read_bytes()
    for start, end in ((0x1fae6, 0x1fb88), (0x1fbb2, 0x1fc92)):
        body = lines[start-0x1fae6:end-0x1fae6]
        if len(body) != end-start:
            raise ValueError(f"Truncated Thumb body at {start:#x}")
        image[start:end] = body

    install_widths(image)
    # The constants at 87c4 and 87c8 are also used by the code in place.
    assert image[0x87c4:0x87cc] == pack("<II", 0x030010a0, 0x0802a4b4)
    image[0x872e:0x87be] = fit_script(Path("build/script_fit.raw").read_bytes())
    image[0x1fcac:0x1fd26] = fit_layout(Path("build/layout_fit.raw").read_bytes())
    assert image[0x8a1c:0x8a20] == pack("<I", 0x0802a4c8)
    image[0x890a:0x8934] = fit_speech(Path("build/speech_fit.raw").read_bytes())


def install_widths(image):
    # GCC 14.2.1 produces both loops without calls. They return directly
    # with BX LR and share the same font access through r2.
    ops = unpack("<41H", Path("build/widths.raw").read_bytes())
    counted, terminated = ops[:23], ops[23:]
    assert counted[:6] == (0xb510, 0x1e54, 0x2a00, 0xd010, 0x68c2, 0x2000)
    assert counted[14:19] == (0x0023, 0x3c01, 0x2b00, 0xd1f3, 0xbc10)
    assert terminated[:5] == (0x780b, 0x2b00, 0xd00c, 0x68c2, 0x2000)
    assert terminated[12:] == (0x780b, 0x2b00, 0xd1f5, 0x4770, 0x2000, 0xe7fc)
    assert counted[6:14] == (terminated[0], *terminated[5:12])

    # Copy n to r4 and the context to r2. SUBS followed by BCC/BCS also
    # handles n=0 without touching the string or the font.
    loop = [0xb410, 0x0014, 0x0002, counted[5], counted[15], 0xd30a, 0x68d2,
            *counted[6:14], counted[15], 0xd2f5, counted[18], 0x4770]
    image[0x1fa70:0x1fa96] = pack("<19H", *loop)

    # The zero-terminated string reads the letter again at the loop start.
    loop = [terminated[0], 0x0002, terminated[4], terminated[1], 0xd00b, 0x68d2,
            terminated[0], *terminated[5:14], 0xd1f4, terminated[15]]
    image[0x1fa96:0x1faba] = pack("<18H", *loop)


def fit_script(raw):
    op = unpack("<80H", raw)
    assert op[:5] == (0xb510, 0x0004, 0x69a3, 0x2b00, 0xd014)
    assert op[13:24] == op[60:71] and op[22:24] == (0x2300, 0x61a3)
    assert op[45:49] == (0x4a10, 0x009b, 0x189b, 0x681a)
    assert op[76:] == (0x10a0, 0x0300, 0xa4b8, 0x0802)
    # Load the factories into r5 first and reserve r6 for the zero used by
    # both destructors. Callers and returns are Thumb.
    body = [0xb570, 0x4d25, op[1], 0x3504, 0x2600,
            *op[2:4], 0xd013, *op[5:12], 0xd009, *op[13:22], 0x61a6,
            op[24], 0xbd70]
    # End of the script. The shared pool at 87c0 stays intact.
    body += [*op[26:31], 0xd10a, *op[32:34], 0x4b13, op[34], *op[36:38],
             0xd101, *op[39:41], op[72], 0xbd70]
    # Creation of the command and first method call.
    body += [*op[42:45], op[46], 0x58ea, *op[49:59], 0xd1c7,
             *op[60:69], 0x61a6, 0xe7d3]
    for index in (12, 57):
        link_call(body, index, 0x872e, 0x221da)
    for index in (23, 51, 68):
        link_call(body, index, 0x872e, 0x221dc)
    return pack("<72H", *body)


def fit_layout(raw):
    op = unpack("<62H", raw)
    assert op[0] == 0xb5f0 and op[59:] == (0xbcf0, 0xbc01, 0x4700)
    assert op[15:21] == (0x2700, 0x003d, 0x6019, 0x6059, 0x60df, 0x609f)
    assert op[53:55] == (0x605d, 0x609f)
    # Leaf function. Do not push lr. Initialize the fields before entering
    # the loop and move the return closer to the end test.
    body = [0xb4f0, *op[1:15], op[17], op[18], op[15], op[19], op[16],
            0x46c0, op[20], *op[21:24], 0xd103, op[25], op[26], op[59], 0x4770,
            *op[28:34], 0xd0f6, *op[35:39], 0xe7f1, *op[40:52], 0xd0e4,
            0x3304, 0xc3a0, 0xe7e1, op[56], op[57], 0xe7d8]
    return pack("<61H", *body)


def fit_speech(raw):
    op = unpack("<24H", raw)
    assert op[:6] == (0xb570, 0x0004, 0x6840, 0x0003, 0x33b4, 0x6819)
    assert op[9:13] == (0xd008, 0x4d05, 0x6861, 0x6828)
    assert op[15] == op[12] and op[18:] == (0x2001, 0xbc70, 0xbc02, 0x4708, 0xa4d0, 0x0802)
    # Load the method at +180 in two instructions. After reading the
    # window, r4 can hold the shared base instead of saving r5.
    body = [0xb510, op[1], op[2], 0x21b4, 0x5809, *op[6:9], 0xd009,
            op[11], 0x4c3f, 0x68a0, *op[13:15], 0x68a0, *op[16:19],
            0xbd10, 0x2000, 0xbd10]
    link_call(body, 5, 0x890a, 0x221da)
    link_call(body, 12, 0x890a, 0x1e0da)
    link_call(body, 15, 0x890a, 0x1e93e)
    return pack("<21H", *body)
