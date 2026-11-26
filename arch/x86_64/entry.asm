; entry.asm — The first kernel code that runs (x86_64).
;
; Stage 2 jumps here in this state: 64-bit long mode, the first 4 GiB identity mapped,
; interrupts off, RDI = struct boot_info *. The loader jumps straight to 0x100000, so
; _start must be the first byte of the image (.text.entry; linker.ld puts it first).
; Its job: set up what C expects (a zeroed .bss, our own stack) and call kernel_main.

bits 64

section .text.entry
global _start
global arch_halt
extern kernel_main
extern __bss_start, __bss_end

_start:
    cld                         ; The C calling convention requires the direction flag = 0

    ; .bss: global variables without an initial value. C assumes they are 0, but a flat
    ; binary does not store .bss, so clearing the memory is our job. Our stack is inside
    ; .bss too, so this is done without using the stack.
    mov r12, rdi                ; Keep boot_info (rep stosq uses RDI)
    mov rdi, __bss_start
    mov rcx, __bss_end
    sub rcx, rdi
    shr rcx, 3                  ; Number of 8-byte words (linker.ld aligns to 8)
    xor eax, eax
    rep stosq

    mov rsp, stack_top          ; Switch to our own stack (16-byte aligned: an ABI rule)
    xor ebp, ebp                ; End of the frame chain (GDB backtraces stop here)
    mov rdi, r12
    call kernel_main            ; Never returns

; arch_halt — Stops the CPU for good (kernel/include/arch.h).
arch_halt:
    cli
    hlt
    jmp arch_halt

section .bss
align 16
    resb 16384                  ; 16 KiB stack; grows downwards
stack_top:

section .note.GNU-stack noalloc noexec nowrite progbits ; "no executable stack" (ld warning)
