/*
 * user.ld — Layout of user programs built with the host gcc.
 *
 * Programs are linked at USER_SPACE_BASE (512 GiB) and stored as flat images that start
 * with the executable header of include/exe.h; the kernel jumps to the byte right after it.
 * The header is placed inside .text, directly before _start: as separate sections the
 * alignment of .text (gcc may ask for 64 bytes) could insert padding between them.
 * .bss is not stored in the file: the header tells the kernel how much memory to map, and
 * fresh pages are zero.
 * The same script serves both architectures: each linker writes its own CPU's format.
 */
ENTRY(_start)

SECTIONS
{
    . = 0x8000000000;
    .text : {
        LONG(0x31455845)                        /* EXE_MAGIC "EXE1" */
        LONG(0)
        QUAD(__memory_end - 0x8000000000)       /* memory_size */
        *(.text.entry)                          /* _start, at offset 16 */
        *(.text .text.*)
    }
    .rodata : { *(.rodata .rodata.*) }
    .data   : { *(.data .data.*) *(.got .got.*) }
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) }
    __memory_end = .;
    /DISCARD/ : { *(.eh_frame*) *(.note .note.*) *(.comment) }
}
