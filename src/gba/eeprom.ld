/* Keep the original ROM entry points and resolve Thumb calls. */
SECTIONS
{
    .select 0x08021d90 : { *(.text.select_eeprom) }
    .tick   0x08021dd4 : { *(.text.timeout_tick) }
    .timer  0x08021df8 : { *(.text.select_timer) }
    .begin  0x08021e30 : { *(.text.begin_timeout) }
    .end    0x08021eb8 : { *(.text.end_timeout) }
    .dma    0x08021efc : { *(.text.serial_dma) }
    .read   0x08021f7c : { *(.text.read_page) }
    .write  0x0802202c : { *(.text.write_page) }
    .verify 0x08022108 : { *(.text.verify_page) }
    ASSERT(SIZEOF(.verify) <= 0x58, "verify_page overlaps program_page")

}
