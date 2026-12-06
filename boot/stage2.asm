; stage2.asm — The second-stage loader. Starts at 0x7E00 in 16-bit real mode.
;
; Its job: collect information, switch to 64-bit mode, hand over to the kernel.
;   [real mode]      64-bit CPU? · enable A20 · memory map (E820) · graphics mode (VBE)
;   [protected mode] move the kernel from 0x10000 to 1 MiB · build page tables
;   [long mode]      RDI = boot_info, jump to 0x100000
; BIOS services (INT xx) only work in real mode, so the information is collected first.
; It is written into the boot_info structure at 0x9000 (include/boot_info.h).

bits 16
org 0x7E00

; ---- Memory layout (low 1 MiB) ----
BOOT_INFO       equ 0x9000
PML4            equ 0x1000      ; Page tables: PML4, PDPT and 4 PDs (0x1000-0x6FFF)
PDPT            equ 0x2000
PD              equ 0x3000
VBE_CTRL_INFO   equ 0xA000      ; Temporary buffers filled in by VBE
VBE_MODE_INFO   equ 0xA200
KERNEL_LOAD     equ 0x10000     ; Where Stage 1 read the kernel to
KERNEL_ADDR     equ 0x100000    ; Where the kernel runs (1 MiB)

; ---- boot_info field offsets (must match include/boot_info.h) ----
BI_MAGIC        equ 0
BI_VERSION      equ 8
BI_FB_BASE      equ 16
BI_FB_SIZE      equ 24
BI_FB_WIDTH     equ 32
BI_FB_HEIGHT    equ 36
BI_FB_PITCH     equ 40
BI_FB_BPP       equ 44
BI_FB_COLORS    equ 48          ; red/green/blue: (shift, size) pairs
BI_MEM_COUNT    equ 56
BI_MEM_MAP      equ 64
E820_ENTRY_SIZE equ 24
MAX_E820        equ 128         ; 128 * 24 bytes: 0x9040-0x9C3F

SCREEN_WIDTH    equ 1024        ; The graphics mode we want: 1024x768, 32 bits/pixel
SCREEN_HEIGHT   equ 768
SCREEN_BPP      equ 32

; GDT selectors (byte offsets into the gdt table below)
CODE32_SEL      equ 0x08
DATA_SEL        equ 0x10
CODE64_SEL      equ 0x18

stage2:
    mov si, msg_hello
    call print

    ; Clear the boot_info header, write the signature and version.
    mov di, BOOT_INFO
    mov cx, BI_MEM_MAP
    xor al, al
    rep stosb
    mov dword [BOOT_INFO + BI_MAGIC], 'BOOT'     ; NASM stores 'BOOT' in byte order
    mov dword [BOOT_INFO + BI_MAGIC + 4], 'INFO'
    mov dword [BOOT_INFO + BI_VERSION], 1

    call check_long_mode
    call enable_a20
    call read_memory_map
    call set_video_mode         ; Last: once in graphics mode BIOS text is invisible

    ; ---- Switch to protected mode ----
    ; GDT (Global Descriptor Table): the table describing memory segments. In protected and
    ; long mode a segment register holds not an address but the number of an entry in this
    ; table (a selector). The CR0.PE bit enables protected mode; the far jump after it loads
    ; CS with a new selector and the CPU starts running 32-bit code.
    ; In real mode the CPU finds interrupt handlers in the BIOS's IVT (Interrupt Vector Table,
    ; at address 0). In protected/long mode it uses an IDT (Interrupt Descriptor Table)
    ; instead, and there is none yet: an interrupt now would crash the CPU. So interrupts
    ; stay off until the kernel has built its own IDT (arch/x86_64/idt.c).
    cli
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1                   ; CR0.PE
    mov cr0, eax
    jmp CODE32_SEL:protected_mode

; ======================= Real mode routines =======================

; check_long_mode — Does the CPU support 64-bit (long) mode? Halts if not.
; CPUID 0x80000001, EDX bit 29 = LM. First check that this function exists at all.
; Clobbers: EAX, EBX, ECX, EDX
check_long_mode:
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001
    jb .no
    mov eax, 0x80000001
    cpuid
    test edx, 1 << 29
    jz .no
    ret
.no:
    mov si, msg_no_long_mode
    jmp fail

; a20_on — Is the A20 line enabled? Out: ZF = 0 enabled, ZF = 1 disabled. Clobbers: AX
; A20: for 8086 compatibility address bit 20 may start disabled; then addresses above 1 MiB
; "wrap around" (0x100500 is really 0x000500). Test: write different values to the two
; addresses; if one changes the other, they wrap.
a20_on:
    push ds
    push es
    push si
    push di
    xor ax, ax
    mov ds, ax
    mov si, 0x0500              ; DS:SI = 0x000500
    not ax
    mov es, ax
    mov di, 0x0510              ; ES:DI = 0xFFFF:0x0510 = 0x100500
    mov al, [ds:si]             ; Keep the old values
    mov ah, [es:di]
    push ax
    mov byte [ds:si], 0x00
    mov byte [es:di], 0xFF
    cmp byte [ds:si], 0xFF      ; Equal: they wrap -> A20 disabled (ZF = 1)
    pop ax
    mov [ds:si], al             ; Restore (mov does not change the flags)
    mov [es:di], ah
    pop di
    pop si
    pop es
    pop ds
    ret

; enable_a20 — Enables A20; tries the BIOS first, then the "Fast A20" port.
; Source: OSDev "A20 Line". (The 8042 keyboard controller method is left out on purpose.)
enable_a20:
    call a20_on
    jnz .ok
    mov ax, 0x2401              ; BIOS: enable A20
    int 0x15
    call a20_on
    jnz .ok
    in al, 0x92                 ; Fast A20: the system control port
    or al, 0x02                 ; bit 1 = A20
    and al, 0xFE                ; bit 0 resets the machine; it must stay 0
    out 0x92, al
    call a20_on
    jnz .ok
    mov si, msg_no_a20
    jmp fail
.ok:
    ret

; read_memory_map — Gets the physical memory map from the BIOS (INT 15h, EAX=E820).
; Each call returns one region (24 bytes); EBX marks the next one, 0 means done.
; Entries are stored in boot_info.mem_map[] as they are; sorting/merging is the kernel's job.
; Source: OSDev "Detecting Memory (x86)". Clobbers: EAX, EBX, ECX, EDX, DI, BP
read_memory_map:
    mov di, BOOT_INFO + BI_MEM_MAP
    xor ebx, ebx
    xor bp, bp                  ; Number of entries
.next:
    mov eax, 0xE820
    mov edx, 'PAMS'             ; The "SMAP" signature (EDX = 0x534D4150)
    mov ecx, E820_ENTRY_SIZE
    mov dword [di + 20], 1      ; If the BIOS writes only 20 bytes, keep the attributes "valid"
    int 0x15
    jc .end                     ; CF = 1: end of the list
    cmp eax, 'PAMS'
    jne .error
    mov eax, [di + 8]           ; Skip entries of length 0
    or eax, [di + 12]
    jz .skip
    inc bp
    add di, E820_ENTRY_SIZE
    cmp bp, MAX_E820
    je .end
.skip:
    test ebx, ebx
    jnz .next
.end:
    test bp, bp
    jz .error
    mov [BOOT_INFO + BI_MEM_COUNT], bp
    ret
.error:
    mov si, msg_no_e820
    jmp fail

; set_video_mode — Finds and sets the SCREEN_WIDTH x SCREEN_HEIGHT x 32-bit mode with VBE
; and writes the framebuffer information into boot_info.fb. If there is none, fb stays zero
; (the kernel then uses the serial port only). VBE: the BIOS interface of the graphics card.
; 4F00h gives the list of modes, 4F01h the details of one mode, 4F02h sets a mode.
; Source: OSDev "VESA Video Modes".
set_video_mode:
    mov dword [VBE_CTRL_INFO], 'VBE2'   ; We want VBE 2.0+ information
    mov di, VBE_CTRL_INFO
    mov ax, 0x4F00
    int 0x10
    cmp ax, 0x004F              ; 0x004F = "supported and successful"
    jne .not_found
    mov si, [VBE_CTRL_INFO + 14] ; Mode list: a far pointer (offset, segment);
    mov ax, [VBE_CTRL_INFO + 16] ; the list ends with 0xFFFF
    mov fs, ax
.next_mode:
    mov cx, [fs:si]
    add si, 2
    cmp cx, 0xFFFF
    je .not_found
    mov [mode], cx
    push si
    mov ax, 0x4F01              ; CX = mode, ES:DI = 256-byte ModeInfoBlock
    mov di, VBE_MODE_INFO
    int 0x10
    pop si
    cmp ax, 0x004F
    jne .next_mode
    ; Attribute bits: 0 = supported, 4 = graphics, 7 = linear framebuffer
    mov ax, [VBE_MODE_INFO]
    and ax, 0x91
    cmp ax, 0x91
    jne .next_mode
    cmp word [VBE_MODE_INFO + 18], SCREEN_WIDTH
    jne .next_mode
    cmp word [VBE_MODE_INFO + 20], SCREEN_HEIGHT
    jne .next_mode
    cmp byte [VBE_MODE_INFO + 25], SCREEN_BPP
    jne .next_mode
    cmp byte [VBE_MODE_INFO + 27], 6    ; Memory model 6 = direct colour (RGB)
    jne .next_mode

    mov bx, [mode]
    or bx, 0x4000               ; bit 14: set the mode with the linear framebuffer
    mov ax, 0x4F02
    int 0x10
    cmp ax, 0x004F
    jne .not_found

    ; ModeInfoBlock -> boot_info.fb
    mov eax, [VBE_MODE_INFO + 40]       ; Physical address of the framebuffer
    mov [BOOT_INFO + BI_FB_BASE], eax
    movzx eax, word [VBE_MODE_INFO + 18]
    mov [BOOT_INFO + BI_FB_WIDTH], eax
    movzx eax, word [VBE_MODE_INFO + 20]
    mov [BOOT_INFO + BI_FB_HEIGHT], eax
    movzx edx, word [VBE_MODE_INFO + 16] ; Bytes per line (pitch)
    mov [BOOT_INFO + BI_FB_PITCH], edx
    mul edx                             ; EAX = height * pitch
    mov [BOOT_INFO + BI_FB_SIZE], eax
    mov dword [BOOT_INFO + BI_FB_BPP], SCREEN_BPP
    ; Colour positions: VBE stores (size, position), boot_info (shift, size).
    mov ax, [VBE_MODE_INFO + 31]        ; red
    xchg al, ah
    mov [BOOT_INFO + BI_FB_COLORS], ax
    mov ax, [VBE_MODE_INFO + 33]        ; green
    xchg al, ah
    mov [BOOT_INFO + BI_FB_COLORS + 2], ax
    mov ax, [VBE_MODE_INFO + 35]        ; blue
    xchg al, ah
    mov [BOOT_INFO + BI_FB_COLORS + 4], ax
    ret
.not_found:
    mov si, msg_no_vbe
    call print
    ret

; print — Prints the zero-terminated text at DS:SI with the BIOS. Clobbers: AX, BX, SI
print:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    xor bx, bx
    int 0x10
    jmp print
.done:
    ret

; fail — Prints the error message at SI and halts the CPU.
fail:
    call print
.halt:
    cli
    hlt
    jmp .halt

mode                dw 0
msg_hello           db "S2 ", 0
msg_no_long_mode    db "This CPU is not 64-bit", 0
msg_no_a20          db "Cannot enable A20", 0
msg_no_e820         db "No memory map", 0
msg_no_vbe          db "No graphics mode ", 0

; ======================= GDT =======================
; Flat memory: every segment starts at 0 and is 4 GiB long. In long mode base and limit
; are ignored anyway; what matters is the access byte (9A = code, 92 = data) and the flags
; nibble (C = 32-bit, A = 64-bit: L bit 1, D bit 0). Source: OSDev "GDT".
align 8
gdt:
    dq 0                        ; 0x00: null entry (required by the CPU)
    dq 0x00CF9A000000FFFF       ; 0x08: 32-bit code
    dq 0x00CF92000000FFFF       ; 0x10: data
    dq 0x00AF9A000000FFFF       ; 0x18: 64-bit code
gdt_descriptor:
    dw gdt_descriptor - gdt - 1 ; Table size - 1
    dd gdt                      ; Table address

; ======================= Protected mode (32-bit) =======================
bits 32
protected_mode:
    mov ax, DATA_SEL
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x7C00

    ; Move the kernel to 1 MiB. Done in two steps because real mode cannot reach above
    ; 1 MiB and protected mode cannot use the BIOS to read the disk.
    mov esi, KERNEL_LOAD
    mov edi, KERNEL_ADDR
    mov ecx, KERNEL_SECTORS * 512 / 4
    rep movsd

    ; ---- Page tables: the first 4 GiB identity mapped (virtual = physical) ----
    ; Long mode does not work without paging. The 4-level structure ends here at the third
    ; level with 2 MiB "large pages": PML4[0] -> PDPT[0..3] -> 4 PDs x 512 entries.
    ; Each table is 4 KiB (512 entries x 8 bytes). Source: OSDev "Setting Up Long Mode".
    mov edi, PML4               ; Clear the 6 tables
    xor eax, eax
    mov ecx, 6 * 4096 / 4
    rep stosd

    PAGE_PRESENT_RW equ 0x03    ; Entry flags: present (bit 0) + writable (bit 1)
    PAGE_HUGE       equ 0x80    ; Bit 7 in a PD entry: 2 MiB page
    mov dword [PML4], PDPT | PAGE_PRESENT_RW
    mov edi, PDPT               ; PDPT[i] -> PD + i * 4 KiB (each covers 1 GiB)
    mov eax, PD | PAGE_PRESENT_RW
    mov ecx, 4
.fill_pdpt:
    mov [edi], eax
    add eax, 0x1000
    add edi, 8
    loop .fill_pdpt
    mov edi, PD                 ; 4 * 512 = 2048 entries x 2 MiB = 4 GiB
    mov eax, PAGE_PRESENT_RW | PAGE_HUGE
    mov ecx, 2048
.fill_pd:
    mov [edi], eax
    add eax, 0x200000
    add edi, 8
    loop .fill_pd

    ; ---- Switch to long mode (the order matters) ----
    mov eax, cr4
    or eax, 1 << 5              ; CR4.PAE: 64-bit page table format
    mov cr4, eax
    mov eax, PML4
    mov cr3, eax                ; CR3: address of the top-level page table
    mov ecx, 0xC0000080         ; The IA32_EFER MSR
    rdmsr
    or eax, 1 << 8              ; EFER.LME: enable long mode
    wrmsr
    mov eax, cr0
    or eax, 1 << 31             ; CR0.PG: turning paging on activates long mode
    mov cr0, eax
    jmp CODE64_SEL:long_mode    ; A 64-bit code selector enters full 64-bit mode

; ======================= Long mode (64-bit) =======================
bits 64
long_mode:
    mov ax, DATA_SEL
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor ax, ax
    mov fs, ax
    mov gs, ax
    mov edi, BOOT_INFO          ; System V calling convention: first argument in RDI
    mov rax, KERNEL_ADDR
    jmp rax                     ; The kernel's _start; no way back

; Pad to the reserved sectors; NASM fails if Stage 2 does not fit (raise STAGE2_SECTORS).
times STAGE2_SECTORS * 512 - ($ - $$) db 0
