/*
 * linker.ld — Memory layout of the kernel.
 *
 * The kernel is linked at 0x80000, where the Pi firmware (and QEMU) loads kernel8.img, and
 * the CPU starts at its first byte, so the entry code (.text.entry) comes first.
 * Sections start on 4 KiB boundaries so that the page tables can give each its own
 * permissions (code: read+execute, read-only data: read, data: read+write); see paging.c.
 */
OUTPUT_FORMAT(elf64-littleaarch64)
ENTRY(_start)

SECTIONS
{
    . = 0x80000;
    __kernel_start = .;

    __text_start = .;
    .text   : { *(.text.entry) *(.text .text.*) }
    . = ALIGN(4K);
    __text_end = .;

    .rodata : { *(.rodata .rodata.*) }
    . = ALIGN(4K);
    __rodata_end = .;

    .data   : { *(.data .data.*) }

    /* Takes no space in the file; entry.S clears it 8 bytes at a time, so both ends
     * are 8-byte aligned. */
    .bss : {
        . = ALIGN(8);
        __bss_start = .;
        *(.bss .bss.*) *(COMMON)
        . = ALIGN(8);
        __bss_end = .;
    }

    . = ALIGN(4K);
    __kernel_end = .;

    /* Sections the kernel does not need (.debug_* stay in the file for GDB) */
    /DISCARD/ : { *(.eh_frame*) *(.note .note.*) *(.comment) }
}
