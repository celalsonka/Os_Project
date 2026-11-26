/*
 * linker.ld — x86_64 kernel'inin bellek yerleşimi.
 *
 * Kernel 1 MiB (0x100000) fiziksel adresine bağlanır. Bootloader imajı (düz binary)
 * oraya kopyalar ve doğrudan 0x100000'a atlar; bu yüzden giriş kodu (.text.entry)
 * imajın en başında durmalıdır. Düz binary'de program başlıkları (PHDRS) yoktur.
 * İleride kernel "higher half"e (ör. 0xFFFFFFFF80000000) taşınabilir.
 */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)

SECTIONS
{
    . = 0x100000;
    __kernel_start = .;

    /* Giriş kodu en başta: bootloader 0x100000'a atlar. */
    .text : { *(.text.entry) *(.text .text.*) }

    /* Her bölüm ayrı 4 KiB sayfada başlar; ileride sayfa bazında
     * izin verirken (kod salt okunur, veri çalıştırılamaz) gerekli olacak. */
    . = ALIGN(4K);
    .rodata : { *(.rodata .rodata.*) }

    . = ALIGN(4K);
    .data : { *(.data .data.*) }

    /* .bss dosyada yer kaplamaz; entry.asm onu __bss_start..__bss_end arasında
     * 8'er bayt sıfırlar, bu yüzden iki uç da 8 bayt hizalı. */
    .bss  : {
        . = ALIGN(8);
        __bss_start = .;
        *(COMMON) *(.bss .bss.*)
        . = ALIGN(8);
        __bss_end = .;
    }

    . = ALIGN(4K);
    __kernel_end = .;

    /* Kernel'e gerekmeyen bölümleri at. (.debug_* bölümleri yüklenmez ama
     * dosyada kalır; GDB onları kullanır.) */
    /DISCARD/ : { *(.eh_frame*) *(.note .note.*) *(.comment) }
}
