/*
 * linker.ld — Kernel'in bellek yerleşimi.
 *
 * Kernel 1 MiB'a (0x100000) bağlanır; bootloader düz binary'yi oraya kopyalayıp
 * ilk bayta atlar. Bu yüzden giriş kodu (.text.entry) en başta durur.
 */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)

SECTIONS
{
    . = 0x100000;
    __kernel_start = .;

    .text   : { *(.text.entry) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data   : { *(.data .data.*) }

    /* Dosyada yer kaplamaz; entry.asm 8'er bayt sıfırlar, bu yüzden iki uç 8'e hizalı. */
    .bss : {
        . = ALIGN(8);
        __bss_start = .;
        *(.bss .bss.*) *(COMMON)
        . = ALIGN(8);
        __bss_end = .;
    }

    __kernel_end = .;

    /* Kernel'e gerekmeyen bölümler (.debug_* GDB için dosyada kalır) */
    /DISCARD/ : { *(.eh_frame*) *(.note .note.*) *(.comment) }
}
