; switch.asm — Görev değiştirme ve kullanıcı moduna geçiş.

bits 64
section .text

USER_DS     equ 0x18 | 3        ; x86_64.h ile aynı
USER_CS     equ 0x20 | 3
RFLAGS_IF   equ 0x202           ; IF (bit 9) = kesmeler açık; bit 1 her zaman 1

; arch_context_switch(uint64_t *save_sp, uint64_t new_sp)
; Şu anki görevin yığınına callee-saved yazmaçları (rbx, rbp, r12-r15) iter, RSP'yi
; *save_sp'ye kaydeder, yeni görevin yığınına geçip onunkileri geri alır ve "ret" ile yeni
; görevin kaldığı yere döner. Diğer yazmaçları C çağrı kuralı gereği çağıran zaten saklamıştır;
; bu yüzden bağlam değiştirmek sadece bu 6 yazmaç + RSP'dir. Kaynak: xv6 swtch.S.
global arch_context_switch
arch_context_switch:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov [rdi], rsp
    mov rsp, rsi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

; arch_enter_user(uint64_t entry, uint64_t user_stack, uint64_t arg) — geri dönmez.
; Halka 3'e "kesmeden dönüyormuş gibi" geçilir: iretq yığından RIP, CS, RFLAGS, RSP, SS alır;
; CS'nin halka 3 seçicisi olması ayrıcalığı düşürür. Yazmaçlar sıfırlanır ki çekirdeğe ait
; değerler kullanıcı programına sızmasın; yalnızca RDI programın ilk argümanını taşır.
; Kaynak: OSDev "Getting to Ring 3".
global arch_enter_user
arch_enter_user:
    push USER_DS                ; SS
    push rsi                    ; RSP
    push RFLAGS_IF              ; RFLAGS
    push USER_CS                ; CS
    push rdi                    ; RIP
    mov rdi, rdx                ; main'in argümanı (System V: ilk argüman RDI)
    xor eax, eax
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor ebp, ebp
    xor r8d, r8d
    xor r9d, r9d
    xor r10d, r10d
    xor r11d, r11d
    xor r12d, r12d
    xor r13d, r13d
    xor r14d, r14d
    xor r15d, r15d
    iretq

section .note.GNU-stack noalloc noexec nowrite progbits
