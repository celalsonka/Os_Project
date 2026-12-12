; stage1.asm — The boot sector: the first 512 bytes of the disk (16-bit real mode).
;
; At power-on the BIOS copies this sector to 0x7C00 and jumps here (DL = the boot drive).
; Little more than a disk reader fits into 512 bytes, so our only job is:
;   read Stage 2 (from disk sector 1) to 0x7E00 and the kernel (right after Stage 2) to
;   0x10000, then jump to Stage 2.
; There is no file system: the parts follow each other on the disk; their sizes in sectors
; are given by the Makefile at build time (-DSTAGE2_SECTORS / -DKERNEL_SECTORS).

bits 16
org 0x7C00                      ; The BIOS puts us here; label addresses are relative to it

STAGE2_SEG      equ 0x07E0      ; 0x07E0:0 = physical 0x7E00 (segment * 16 + offset)
KERNEL_SEG      equ 0x1000      ; 0x1000:0 = physical 0x10000
CHUNK           equ 64          ; At most 64 sectors (32 KiB) per BIOS call: some BIOSes
                                ; refuse more than 127, and 32 KiB chunks never cross a
                                ; 64 KiB segment boundary.

start:
    ; The BIOS may leave the segment registers at any value; set them all to 0 so that
    ; "address = offset". The stack grows down from 0x7C00.
    cli                         ; No interrupts while SS:SP is half set up
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti                         ; The stack is valid again
    cld                         ; Direction flag = 0: string instructions (lodsb in print)
                                ; step SI/DI forwards
    mov [boot_drive], dl

    mov si, msg_hello
    call print

    mov eax, 1                  ; Stage 2 starts at LBA 1
    mov cx, STAGE2_SECTORS
    mov bx, STAGE2_SEG
    call read_disk

    mov eax, 1 + STAGE2_SECTORS ; The kernel follows Stage 2
    mov cx, KERNEL_SECTORS
    mov bx, KERNEL_SEG
    call read_disk

    mov dl, [boot_drive]        ; Stage 2 gets the drive number too
    jmp 0:0x7E00

; read_disk — Reads sectors from the disk (INT 13h AH=42h, "extended read" with LBA).
;   In: EAX = first sector (LBA), CX = number of sectors, BX = target segment (offset 0)
;   Clobbers: EAX, BX, CX, DX, SI
; LBA (Logical Block Address): the sector number counted from 0; it spares us the old
; cylinder/head/sector (CHS) arithmetic.
read_disk:
    test cx, cx
    jz .done
    mov dx, cx                  ; DX = sectors this round = min(CX, CHUNK)
    cmp dx, CHUNK
    jbe .read                   ; DX <= CHUNK: keep it (unsigned compare)
    mov dx, CHUNK
.read:
    mov [dap.count], dx
    mov [dap.segment], bx
    mov [dap.lba], eax
    pushad                      ; The BIOS call may clobber registers (also their 32-bit halves)
    mov si, dap                 ; DS:SI = Disk Address Packet
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc .error                   ; CF = 1: read error
    popad
    movzx edx, dx
    add eax, edx                ; Next LBA
    sub cx, dx                  ; Sectors left
    shl dx, 5                   ; A sector (512 B) = 32 paragraphs (16 B): advance the segment
    add bx, dx
    jmp read_disk
.done:
    ret                         ; Pops the return address pushed by "call" and jumps there
.error:
    mov si, msg_disk_error
    call print
.halt:
    hlt
    jmp .halt

; print — Prints the zero-terminated text at DS:SI with the BIOS teletype service (INT 10h AH=0Eh).
;   In: DS:SI = the text
;   Clobbers: AX, BX, SI
print:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    xor bx, bx                  ; Page 0
    int 0x10
    jmp print
.done:
    ret

boot_drive      db 0
msg_hello       db "S1 ", 0
msg_disk_error  db "Disk read error", 0

; The 16-byte packet INT 13h AH=42h expects (field order fixed by the BIOS).
align 4
dap:            db 0x10, 0      ; Packet size, reserved
.count:         dw 0            ; Number of sectors
.offset:        dw 0            ; Target offset (offset first, then segment)
.segment:       dw 0
.lba:           dq 0            ; First sector

times 510 - ($ - $$) db 0       ; Pad to 510 bytes; NASM fails if the code grows too large
dw 0xAA55                       ; Boot signature: without these two bytes the BIOS will not boot
