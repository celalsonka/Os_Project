; entry.asm — Kernel'in çalışan ilk kodu (x86_64)
;
; Bootloader (boot/stage2.asm) buraya şu durumda atlar:
;   - 64-bit long mode, sayfalama açık, ilk 4 GiB birebir eşlenmiş (identity map)
;   - RDI = struct boot_info * (System V ABI'de ilk argüman register'ı)
;   - Yığın bootloader'ın yığını (0x7C00 civarı). Kernel'in kendi yığınına hemen geçilir.
;   - GDT ve sayfa tabloları bootloader'ın (Aşama 5'te kendimizinkini kuracağız).
;   - Kernel imajı düz binary olarak 0x100000'a kopyalandı; bootloader doğrudan
;     0x100000'a atlar. Bu yüzden _start imajın İLK baytı olmalı (.text.entry,
;     linker.ld en başa koyar).
;
; Görevi: C kodunun beklediği ortamı hazırlamak (yığın, sıfırlanmış .bss,
; temiz flag'ler) ve mimariden bağımsız kernel_main'i çağırmak.

bits 64

section .text.entry
global _start
extern kernel_main
extern __bss_start, __bss_end

_start:
    cli                         ; Kesmeleri kapat: henüz kendi IDT'miz yok
    cld                         ; Yön bayrağı (DF) = 0: ABI bunu ister, rep stos ileri gider

    ; .bss'i sıfırla. C, ilk değeri verilmemiş globallerin 0 olduğunu varsayar.
    ; Düz binary dosyada .bss yer kaplamaz (yükleyici onu bilmez), bu yüzden
    ; sıfırlamak kernel'in işidir.
    ; Yığın da .bss içinde, bu yüzden bu iş yığına geçmeden yapılır
    ; (rep stosq yığın kullanmaz). RDI'yı (boot_info) R12'de saklıyoruz.
    mov r12, rdi
    mov rdi, __bss_start        ; Hedef
    mov rcx, __bss_end
    sub rcx, rdi
    shr rcx, 3                  ; 8 baytlık kelime sayısı (linker.ld 8 bayt hizalar)
    xor eax, eax                ; Yazılacak değer: 0
    rep stosq                   ; RCX kez [RDI] = RAX, RDI += 8
    mov rdi, r12                ; boot_info → kernel_main'in ilk argümanı

    mov rsp, stack_top          ; Kendi yığınımız (.bss içinde, aşağıda)
    xor rbp, rbp                ; Çerçeve zincirinin sonu; GDB backtrace burada durur
    ; ABI kuralı: call'dan önce RSP 16 bayt hizalı olmalı (stack_top öyle).
    call kernel_main

    ; kernel_main geri dönmez (_Noreturn); yine de dönerse işlemciyi durdur.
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
