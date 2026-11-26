; isr.asm — Interrupt entry points (Interrupt Service Routine stubs).
;
; When an interrupt or exception arrives, the CPU pushes SS, RSP, RFLAGS, CS, RIP (and an
; error code for some exceptions) and jumps to the address in the IDT. One small stub per
; vector (all 256) brings the stack into the same shape (a dummy 0 if there is no error
; code, then the vector number) and jumps to common code, which saves all general registers,
; calls interrupt_dispatch(struct regs *) in C, restores the registers and does iretq.
; The stack layout matches struct regs in x86_64.h exactly.
; Sources: Intel SDM vol. 3A, 6.12 and 6.14; OSDev "Interrupt Service Routines".

bits 64
section .text
extern interrupt_dispatch

; Exceptions that push an error code: #DF(8) #TS(10) #NP(11) #SS(12) #GP(13) #PF(14) #AC(17)
; #CP(21) #VC(29) #SX(30). For every other vector the stub pushes a dummy 0.
%assign i 0
%rep 256
isr_%+i:
%if !(i == 8 || (i >= 10 && i <= 14) || i == 17 || i == 21 || i == 29 || i == 30)
    push 0
%endif
    push i
    jmp isr_common
%assign i i+1
%endrep

isr_common:
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    mov rdi, rsp                ; struct regs * = top of the stack
    cld                         ; The C calling convention requires DF = 0
    call interrupt_dispatch     ; (the frame is 176 bytes: RSP stays 16-byte aligned)
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax
    add rsp, 16                 ; vector + error code
    iretq                       ; RIP, CS, RFLAGS, RSP, SS: back to the interrupted code (ring 3 too)

; idt.c takes the address of each vector's stub from this table.
section .rodata
global isr_table
isr_table:
%assign i 0
%rep 256
    dq isr_%+i
%assign i i+1
%endrep

section .note.GNU-stack noalloc noexec nowrite progbits
