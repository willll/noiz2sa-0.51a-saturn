/* A kit module in the card firmware's module slot: the header, the code and its constants, the CRC
 * last, then the BSS, which the load clears, with the module's stack. All must fit the slot's
 * 16 KB. It is linked at the slot's start, or at module_base given with --defsym, which protocol 3
 * of the card firmware takes from the header's +28 and earlier ones refuse. */
ENTRY(module_start)
module_base = DEFINED(module_base) ? module_base : 0x0907c000;
SECTIONS
{
    .image module_base : {
        *(.header)
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.data .data.*)
        . = ALIGN(4);
        *(.crc)
        module_end = .;
    }
    .bss (NOLOAD) : {
        module_bss_start = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        module_bss_end = .;
    }
    /DISCARD/ : { *(.comment) *(.eh_frame) }
}
module_bytes = module_end - module_base;
module_link_word = (module_base == 0x0907c000) ? 0 : module_base;
module_bss_bytes = module_bss_end - module_bss_start;
ASSERT(module_bss_start == module_end, "the BSS must follow the image")
ASSERT(module_bss_end <= 0x09080000, "module image and BSS exceed the module slot")
ASSERT(module_base >= 0x0907c000 && (module_base & 3) == 0, "module_base outside the slot")
