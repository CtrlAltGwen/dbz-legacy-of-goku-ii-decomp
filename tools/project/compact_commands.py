"""Install the compact routines in an image."""
from pathlib import Path

ROUTINES = (("load", 0x8f40, 80), ("technique", 0x17170, 52),
            ("response", 0x1e61a, 90), ("checksum", 0x219ee, 86),
            ("storage", 0x21974, 122), ("page", 0x22160, 56),
            ("eeprom", 0x21d90, 0x3d0), ("modulo", 0x283a4, 32))


def install(image):
    for name, offset, size in ROUTINES:
        code = Path(f"build/{name}_fit.bin").read_bytes()
        if len(code) != size:
            raise ValueError(f"Incompatible size for {name}")
        image[offset:offset+size] = code


def link_call(ops, index, base, target):
    """Resolve an unlinked Thumb-1 BL from ROM offsets."""
    pc = base + 2*index + 4
    if ops[index:index+2] != [0xf7ff, 0xfffe]:
        raise ValueError(f"Expected an unlinked BL at {pc-4:#x}")
    delta = target - pc
    if delta % 2 or not -(1 << 22) <= delta < (1 << 22):
        raise ValueError(f"Unreachable Thumb target at {target:#x}")
    ops[index:index+2] = [0xf000 | ((delta >> 12) & 0x7ff),
                          0xf800 | ((delta >> 1) & 0x7ff)]
