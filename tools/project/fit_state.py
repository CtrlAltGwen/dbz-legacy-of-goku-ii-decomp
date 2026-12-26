"""Fit two small state-effect methods into their original slots."""
def fit_state_effect(name, image, target, offset):
    """Adapt GCC's Thumb output for the method table at 0802606C."""
    from struct import pack, unpack_from
    from compact_commands import link_call

    # Both calls go through BX r3. Check the shape of the generated code before
    # reusing its instructions and linking the local relay.
    source = target - 0x08000000
    if name == "start_state_effect":
        ops = unpack_from("<12H", image, source)
        assert ops[:7] == (0x0002, 0xb510, 0x680b, 0x0008, 0x6a99, 0x185b, 0x6891)
        assert ops[9:] == (0xbc10, 0xbc01, 0x4700)
        # Save r3 and LR, then restore r3 and PC in one instruction.
        call = 7
        body = [0xb508, ops[0], *ops[2:7], 0xf7ff, 0xfffe, 0xbd08]
    else:
        assert name == "state_effect_done"
        ops = unpack_from("<17H", image, source)
        assert ops[:10] == (0xb510, 0x000a, 0x6881, 0x2001, 0x2900, 0xd007,
                            0x6813, 0x6ad8, 0x181b, 0x0010)
        assert ops[12:] == (0x4243, 0x4158, 0xbc10, 0xbc02, 0x4708)
        # Replace NEG/ADC with the two return paths of the original.
        # The null-state BEQ reaches MOVS r0,#1 at index 14.
        call = 10
        body = [0xb508, *ops[1:10], 0xf7ff, 0xfffe, 0x2800, 0xd101,
                ops[3], 0xbd08, 0x2000, 0xe7fc]
    assert ops[call] & 0xf800 == 0xf000 and ops[call + 1] & 0xf800 == 0xf800
    delta = ((ops[call] & 0x7ff) << 12) | ((ops[call + 1] & 0x7ff) << 1)
    if delta & 0x400000:
        delta -= 0x800000
    relay = source + 2 * call + 4 + delta
    assert unpack_from("<H", image, relay)[0] == 0x4718  # BX r3
    link_call(body, call, offset, 0x221de)
    return pack(f"<{len(body)}H", *body)
