; entry.asm — Kernel'in ilk çalışan kodu (x86_64).
;
; Stage 2 buraya şu durumda atlar: 64-bit long mode, ilk 4 GiB birebir eşlenmiş,
; kesmeler kapalı, RDI = struct boot_info *. Bootloader doğrudan 0x100000'a
; atladığı için _start imajın ilk baytı olmalı (.text.entry; linker.ld en başa koyar).
; Görevi: C'nin beklediği ortamı (sıfır .bss, kendi yığınımız) kurup kernel_main'i çağırmak.

bits 64

section .text.entry
global _start
global arch_halt
extern kernel_main
extern __bss_start, __bss_end

_start:
    cld                         ; C çağrı kuralı yön bayrağının 0 olmasını ister

    ; .bss: ilk değeri olmayan global değişkenler. C bunların 0 olduğunu varsayar ama
    ; düz binary dosyada .bss yer kaplamaz, belleği sıfırlamak bize kalır.
    ; Yığınımız da .bss içinde olduğundan bu iş yığın kullanmadan yapılır.
    mov r12, rdi                ; boot_info'yu sakla (rep stosq RDI'yı kullanır)
    mov rdi, __bss_start
    mov rcx, __bss_end
    sub rcx, rdi
    shr rcx, 3                  ; 8 baytlık sözcük sayısı (linker.ld 8'e hizalar)
    xor eax, eax
    rep stosq

    mov rsp, stack_top          ; Kendi yığınımıza geç (16 bayt hizalı: ABI şartı)
    xor ebp, ebp                ; Çerçeve zincirinin sonu (GDB backtrace burada durur)
    mov rdi, r12
    call kernel_main            ; Geri dönmez

; arch_halt — İşlemciyi kalıcı olarak durdurur (kernel/include/arch.h).
arch_halt:
    cli
    hlt
    jmp arch_halt

section .bss
align 16
    resb 16384                  ; 16 KiB yığın; aşağı doğru büyür
stack_top:

section .note.GNU-stack noalloc noexec nowrite progbits ; "çalıştırılabilir yığın yok" (ld uyarısı)
