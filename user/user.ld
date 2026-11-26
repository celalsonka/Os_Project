/*
 * user.ld — Kullanıcı programlarının yerleşimi.
 *
 * Programlar USER_SPACE_BASE'e (512 GiB, kernel/include/arch.h) bağlanır ve düz binary
 * olarak diske konur. .bss (ilk değersiz değişkenler) dosyaya girmez: çekirdek imajın
 * arkasına PROGRAM_BSS_MAX kadar sıfırlanmış bellek eşler (kernel/process.c).
 */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)

SECTIONS
{
    . = 0x8000000000;
    .text   : { *(.text.entry) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data   : { *(.data .data.*) *(.got .got.*) }
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) }
    ASSERT(SIZEOF(.bss) <= 256K, ".bss PROGRAM_BSS_MAX'i (include/syscall.h) asiyor")
    /DISCARD/ : { *(.eh_frame*) *(.note .note.*) *(.comment) }
}
