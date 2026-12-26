"""Thumb placement of the window routines.

type_glyph (0801BE2A) and write_window (0801BF4A) are compiled from
src/gba/window_fit.c, then reordered to reproduce the cycles of the ROM.
The shared constants at 0801BFE4 stay in place.
"""
from pathlib import Path
from struct import pack, unpack
from compact_commands import link_call


def fit_write(raw):
    op = unpack("<80H", raw)
    assert op[:6] == (0xb570, 0x4925, 0x680b, 0x8a9a, 0x2301, 0x0004)
    assert op[76:] == (0xdb30, 0x0802, 0xdb3c, 0x0802)
    assert op[62:68] == (0x3d01, 0x0020, 0xf7ff, 0xfffe, 0x2d00, 0xd1f6)
    # Keep the table in r6, from the shared constant at 1bfe8.
    # Separate the A, B and no-key paths. r2 = keys, r3 = boolean.
    body = [op[0], 0x4e26, op[5], 0x3e10, 0x6833, op[3], 0x07d3, 0xd102,
            0x0793, 0x0fdb, 0xd001, op[4], 0xe000, 0x2300, op[10]]
    # The explicit test of the direction bit keeps one shift cycle.
    for i in (11, 20):
        body += [0x6833, *op[i+1:i+3], 0x0fdb, 0xd004, *op[i+4:i+9]]
    # Initialize the step count before the fade. The division remainder
    # is returned in r1. A local return avoids a branch.
    body += [op[58], *op[29:32], 0x68f3, 0x781b, 0x2b03, 0xdc13,
             0x6ae1, 0x2900, 0xd111, op[42], 0x1ac0, *op[43:46], *op[47:50],
             0xd008, *op[51:57], op[71], 0xbd70, 0x1edd]
    # Decrement after the last BL to reuse the flags.
    body += [*op[59:62], *op[63:66], op[62], 0xd1f7, *op[68:72], 0xbd70]
    for i, target in ((37, 0x1bdc2), (51, 0x223e0), (56, 0x1bdc2),
                      (59, 0x1bd5a), (65, 0x1be2a), (68, 0x1bdc2), (73, 0x1bd5a)):
        link_call(body, i, 0x1bf4a, target)
    return pack("<77H", *body)


def fit_type(raw):
    op = unpack("<162H", raw)
    assert op[154:] == (0xdb34, 0x0802, 0x05c4, 0, 0x86a0, 0x084b, 0xbe1b, 0x0801)
    assert op[:6] == (0xb5f0, 0x69c3, 0x0004, 0xb087, 0x2b00, 0xd02a)
    # r4 = window, r5 = block at +64, r7 = canvas. Keep the maximum width
    # at SP and the four words of Line at SP+4.
    body = [op[0], op[2], op[54], op[131], op[1], 0x3540, 0x377c, op[4],
            0xb085, 0xd02b, op[6], op[7], 0xd06b]
    # Wait between two pages. Realign the four literal LDRs and compute
    # the sound channel address from the local data.
    body += [0x4b68, op[9], op[11], 0x3b10, 0x6858, 0x4b68, op[14],
             op[15], op[17], 0x4965, *op[18:21], 0x1d39, op[21], op[22], 0xd014]
    # Clear the ten glyphs, then reset the page. Both paths share the
    # epilogue right before the closing case.
    body += [0x2000, 0x0042, 0x1812, 0x1912, 0x3250, 0x3001, 0x280a, 0x7395,
             0xdbf7, 0x6a09, *op[39:42], *op[45:47], *op[42:45], op[47],
             0xb005, 0xbdf0, 0x4b58, 0x634b, 0xe7fa]
    # New line, x position and horizontal centering.
    body += [*op[49:52], 0xd13e, op[59], 0x9200, 0x6921, 0x9a00, 0x0038,
             0xab01, *op[61:63], 0x9b04, op[64], 0x9b01, op[66], 0x9b02, op[68],
             0x7a6b, op[71], 0x726b, *op[73:76], 0xd004, 0x9b03, 0x9a00,
             0x1ad3, *op[80:82], 0x722b, *op[87:89], 0xd017]
    # Count up to four lines. Multiply by seven with two fixed-duration
    # instructions instead of the data-dependent MUL.
    body += [0x2600, 0xe005, 0xab01, 0x0038, 0x9902, 0x9a00, *op[96:98],
             op[95], op[98], 0xda02, 0x9b04, op[103], 0xd0f3,
             *op[105:108], 0xd004, op[109], op[111], 0x00d3, 0x1a9b,
             op[113], 0x726b, *op[117:129], 0xd0b3]
    # Insert the letter at rank 8. The x and y coordinates are contiguous.
    body += [op[133], 0x2276, op[132], 0x5511, 0x2148, 0x5b09, 0x3040, 0x8681,
             op[141], 0x0038, *op[142:144], 0x7a2b, op[145], 0x722b,
             *op[147:150], 0xe7a0]
    for i, target in ((23, 0x2014c), (41, 0x1f844), (64, 0x1fcac),
                      (94, 0x1fcac), (135, 0x1faba)):
        link_call(body, i, 0x1be2a, target)
    return pack("<144H", *body)


# Cost classes of the two original bodies, rank by rank: the placement
# makes the same accesses (width and memory zone) in the same order.
BL = [0xf7ff, 0xfffe]


def fit_blit(raw):
    """blit_window (0801BD5A, 52 halfwords) from GCC's .blit section."""
    op = unpack("<56H", raw)
    assert op[:5] == (0xb5f0, 0x2540, 0x2600, 0x0007, 0xb085)
    assert op[9:17] == (0x8981, 0x4b13, 0x377c, 0x0149, 0x0004, 0x466a, 0x0038, 0x18c9)
    assert op[19:30] == (0x2380, 0x9500, 0x9302, 0x9601, 0x9503, 0x89a1, 0x4a0d,
                         0x0149, 0x0038, 0x1889, 0x466a)
    assert op[32:44] == (0x2380, 0x9300, 0x3320, 0x9302, 0x9601, 0x9503, 0x89a1,
                         0x4b07, 0x0149, 0x466a, 0x0038, 0x18c9)
    assert op[46] == 0xb005 and op[50:] == (0, 0x0601, 0x1000, 0x0601, 0x2000, 0x0601)
    # First block. r4 = window, r5 = 64, r6 = 0, r7 = canvas. A single
    # literal (06010000 at 0801BFE4), read again before each block as in the
    # ROM; 64 << 6 and 64 << 7 replace GCC's two other literals.
    body = [op[0], op[13], op[9], op[4], 0x4ba0, op[12], op[16], op[2],
            op[1], op[3], op[11], op[15], *op[5:9], op[14], *BL]
    # Second block: left 64, right 128.
    body += [op[24], 0x4b98, op[20], op[26], op[16], 0x01ab, op[16], op[19],
             op[21], op[27], op[22], op[23], op[29], *BL]
    # Third block: left 128, right 160.
    body += [op[38], 0x4b90, op[36], op[40], op[43], 0x01eb, op[43], op[32],
             op[33], 0x23a0, op[35], op[42], op[37], op[41], *BL, op[46], 0xbdf0]
    for i in (17, 32, 48):
        link_call(body, i, 0x1bd5a, 0x23b7c)
    return pack("<52H", *body)


def fit_fade(raw):
    """fade_glyphs (0801BDC2, 44 halfwords) from GCC's .fade section."""
    op = unpack("<54H", raw)
    assert op[:7] == (0xb5f8, 0x0004, 0x2500, 0x2703, 0x003b, 0x436b, 0x001e)
    assert op[8] == 0x001a and op[11] == 0x365c and op[13] == 0x2900
    assert op[16:20] == (0x5ca8, 0x0022, 0x32a5, 0x7010)
    assert op[37:47] == (0x78f1, 0x325c, 0x7011, 0x7931, 0x7051, 0x7972,
                         0x335e, 0x3501, 0x701a, 0x2d09)
    assert op[52:] == (0xdb40, 0x0802)
    # r4 = window, r5 = i, r7 = canvas; the tint address stays at SP.
    body = [op[0], op[1], op[2], 0x0007, 0x377c, 0x0002, op[18], 0x9200]
    # Loop start: 3i + window by shift and addition (same duration as GCC's
    # MULS, whose multiplier stays small), then the glyph.
    body += [0x006b, 0x195b, 0x191b, op[6], op[11], 0x78b1, op[13], 0xd00b]
    # Glyph present: tint (literal 0801BFE8), position, drawing.
    body += [0x4a81, op[16], 0x9a00, op[19], 0x7830, 0x7873, 0x6078, 0x60bb,
             0x78b1, 0x0038, *BL]
    # Advance the queue by one rank, like GCC's code after the call.
    body += [0x006b, 0x195b, op[37], 0x191b, 0x7031, op[8], op[40], op[38],
             op[41], op[43], 0x7971, op[44], op[46], 0x7019, 0xd1dc, 0xbdf8]
    link_call(body, 26, 0x1bdc2, 0x1fc92)
    return pack("<44H", *body)


def fit_close(raw):
    """close_window (0801BE1A, 8 halfwords). GCC computes --open == 0 without
    a branch (NEGS, ADCS), with a different duration. The ROM branches to two
    returns, one giving 1 and the other 0."""
    op = unpack("<7H", raw)
    assert op == (0x0003, 0x6b00, 0x3801, 0x6318, 0x4243, 0x4158, 0x4770)
    # r3 = open - 1, without GCC's copy of r0.
    return pack("<8H", 0x6b03, 0x3b01, 0x6303, 0xd101, 0x2001, op[6], 0x2000, op[6])


def fit_open(raw):
    """open_window (0801BFF8, 24 halfwords) from GCC's .open section."""
    op = unpack("<26H", raw)
    assert op[:6] == (0x6b03, 0x3301, 0x6303, 0x2b07, 0xdd10, 0x6a03)
    assert op[10] == 0x6903 and op[14] == 0x3301 and op[16] == 0x6103
    assert op[18:] == (0x6143, 0x4b02, 0x30b4, 0x6003, 0x2000, 0x4770, 0xbf4b, 0x0801)
    # The 1 used for centering is loaded before the portrait test on both
    # paths, then reused for "^" (no SUBS r2, #93). The cursor is read again
    # before being copied to end, as in the ROM. The literal 0801BF4B is the
    # one in the ROM, at 0801C304.
    body = [*op[:6], 0x2201, op[6], 0xd100, 0x6242,
            op[10], 0x7819, 0x295e, 0xd102, op[14], op[16], 0x6242,
            op[10], op[18], 0x4bb9, *op[20:24]]
    return pack("<24H", *body)


def install_window(image):
    """Place the two writing steps in their original slots."""
    image[0x1be2a:0x1bf4a] = fit_type(Path("build/type_fit.raw").read_bytes())
    image[0x1bf4a:0x1bfe4] = fit_write(Path("build/write_fit.raw").read_bytes())


def install_drawing(image):
    """Place blit_window and fade_glyphs in their original slots."""
    image[0x1bd5a:0x1bdc2] = fit_blit(Path("build/blit_fit.raw").read_bytes())
    image[0x1bdc2:0x1be1a] = fit_fade(Path("build/fade_fit.raw").read_bytes())


def install_opening(image):
    """Place close_window and open_window in their original slots."""
    image[0x1be1a:0x1be2a] = fit_close(Path("build/close_fit.raw").read_bytes())
    image[0x1bff8:0x1c028] = fit_open(Path("build/open_fit.raw").read_bytes())
