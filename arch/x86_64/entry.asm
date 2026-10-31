; entry.asm — Kernel'in çalışan ilk kodu (x86_64)
;
; Bootloader buraya şu durumda atlar:
;   - 64-bit long mode, sayfalama açık, bellek birebir eşlenmiş (identity map)
;   - RDI = struct boot_info * (System V ABI'de ilk argüman register'ı)
;   - Yığın hâlâ firmware'in yığını (BootServicesData). Kernel o bölgeyi
;     ileride geri kazanacağı için hemen kendi yığınımıza geçiyoruz.
;   - GDT, IDT ve sayfa tabloları da firmware'in (Aşama 5'te kendimizinkini kuracağız).

bits 64

section .text
global _start
extern kernel_main

_start:
    cli                         ; Kesmeleri kapat: henüz kendi IDT'miz yok
    mov rsp, stack_top          ; Kendi yığınımız (.bss içinde, aşağıda)
    xor rbp, rbp                ; Çerçeve zincirinin sonu; GDB backtrace burada durur
    ; RDI'ya dokunmadık: boot_info adresi olduğu gibi kernel_main'e gider.
    ; ABI kuralı: call'dan önce RSP 16 bayt hizalı olmalı (stack_top öyle).
    call kernel_main

    ; kernel_main geri dönerse (dönmemeli) işlemciyi sonsuza dek durdur.
.halt:
    cli
    hlt
    jmp .halt

section .bss
align 16
stack_bottom:
    resb 16384                  ; 16 KiB yığın. Yığın aşağı doğru büyür.
stack_top:

; Linker'a "bu nesnenin çalıştırılabilir yığın istemediğini" bildirir (uyarıyı susturur).
section .note.GNU-stack noalloc noexec nowrite progbits
