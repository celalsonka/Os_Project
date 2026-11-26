; switch.asm — Task switching and entering user mode.

bits 64
section .text

USER_DS     equ 0x18 | 3        ; same as x86_64.h
USER_CS     equ 0x20 | 3
RFLAGS_IF   equ 0x202           ; IF (bit 9) = interrupts on; bit 1 is always 1

; arch_context_switch(uint64_t *save_sp, uint64_t new_sp)
; Pushes the callee-saved registers (rbx, rbp, r12-r15) on the current task's stack, saves
; RSP in *save_sp, switches to the new task's stack, pops its registers and "ret"s to where
; the new task left off. The other registers were already saved by the caller, as the C
; calling convention requires, so a context switch is just these 6 registers + RSP.
; Source: xv6 swtch.S.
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

; arch_enter_user(uint64_t entry, uint64_t user_stack, uint64_t arg) — never returns.
; Ring 3 is entered "as if returning from an interrupt": iretq pops RIP, CS, RFLAGS, RSP, SS;
; a ring-3 CS selector lowers the privilege. Registers are cleared so that no kernel values
; leak into the program; only RDI carries the program's first argument.
; Source: OSDev "Getting to Ring 3".
global arch_enter_user
arch_enter_user:
    push USER_DS                ; SS
    push rsi                    ; RSP
    push RFLAGS_IF              ; RFLAGS
    push USER_CS                ; CS
    push rdi                    ; RIP
    mov rdi, rdx                ; the argument (System V: first argument in RDI)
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
