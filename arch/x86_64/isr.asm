; isr.asm — Kesme giriş noktaları (Interrupt Service Routine saplamaları).
;
; Bir kesme ya da istisna gelince CPU yığına SS, RSP, RFLAGS, CS, RIP koyar (bazı
; istisnalarda ek olarak bir hata kodu) ve IDT'deki adrese atlar. 256 vektörün her biri
; için küçük bir saplama yığını aynı biçime getirir (hata kodu yoksa sahte 0, sonra vektör
; numarası) ve tek bir ortak koda atlar. Ortak kod tüm genel yazmaçları kaydeder,
; C'deki interrupt_dispatch(struct regs *)'i çağırır, yazmaçları geri yükleyip iretq yapar.
; Yığın düzeni x86_64.h'deki struct regs ile birebir aynıdır.
; Kaynak: Intel SDM Cilt 3A, 6.12 ve 6.14; OSDev "Interrupt Service Routines".

bits 64
section .text
extern interrupt_dispatch

; Hata kodu iten istisnalar: #DF(8) #TS(10) #NP(11) #SS(12) #GP(13) #PF(14) #AC(17)
; #CP(21) #VC(29) #SX(30). Diğerleri için saplama sahte bir 0 iter.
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
    mov rdi, rsp                ; struct regs * = yığının tepesi
    cld                         ; C çağrı kuralı DF = 0 ister
    call interrupt_dispatch     ; (çerçeve 176 bayt: RSP 16 bayt hizalı kalır)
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
    add rsp, 16                 ; vektör + hata kodu
    iretq                       ; RIP, CS, RFLAGS, RSP, SS geri: kesilen yere (gerekirse halka 3'e) dön

; idt.c bu tablodan her vektörün saplama adresini alır.
section .rodata
global isr_table
isr_table:
%assign i 0
%rep 256
    dq isr_%+i
%assign i i+1
%endrep

section .note.GNU-stack noalloc noexec nowrite progbits
