/*
 * user.ld — Kullanıcı programlarının yerleşimi.
 *
 * Programlar USER_SPACE_BASE'e (512 GiB, kernel/include/arch.h) bağlanır ve düz binary
 * olarak diske konur. .bss de .data'nın içine alınır: böylece binary'de sıfır olarak bulunur
 * ve çekirdeğin programı yüklerken ayrıca .bss bilmesi gerekmez.
 */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)

SECTIONS
{
    . = 0x8000000000;
    .text   : { *(.text.entry) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data   : { *(.data .data.*) *(.bss .bss.*) *(COMMON) }
    /DISCARD/ : { *(.eh_frame*) *(.note .note.*) *(.comment) }
}
