/*
 * linker.ld — Memory layout of the kernel.
 *
 * The kernel is linked at 1 MiB (0x100000); the loader copies the flat binary there and
 * jumps to its first byte, so the entry code (.text.entry) comes first.
 * Sections start on 4 KiB boundaries so that the page tables can give each its own
 * permissions (code: read+execute, read-only data: read, data: read+write); see paging.c.
 */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)

SECTIONS
{
    . = 0x100000;
    __kernel_start = .;

    __text_start = .;
    .text   : { *(.text.entry) *(.text .text.*) }
    . = ALIGN(4K);
    __text_end = .;

    .rodata : { *(.rodata .rodata.*) }
    . = ALIGN(4K);
    __rodata_end = .;

    .data   : { *(.data .data.*) }

    /* Takes no space in the file; entry.asm clears it 8 bytes at a time, so both ends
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
