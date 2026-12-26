"""Link the calls to the EEPROM write and verify routines."""
from pathlib import Path
from struct import pack, unpack

from compact_commands import link_call

ops = list(unpack("<28H", Path("build/page_fit.raw").read_bytes()))
link_call(ops, 7, 0x22160, 0x2202c)
link_call(ops, 21, 0x22160, 0x22108)
Path("build/page_fit.bin").write_bytes(pack("<28H", *ops))
