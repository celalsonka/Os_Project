; stage1.asm — Boot sektörü (diskin ilk 512 bayt'ı). 16-bit real mode.
;
; BIOS bu sektörü 0x7C00'a yükler ve oraya atlar; DL = açılan sürücünün numarası.
; Tek işi: diskten iki parçayı belleğe okuyup 2. aşamaya atlamak.
;   1) Stage 2  (disk sektör 1 ..)   -> 0x7E00   (boot sektörünün hemen arkası)
;   2) Kernel   (stage 2'nin arkası) -> 0x10000  (real mode'da 1 MiB altı; 2. aşama
;                                                 onu protected mode'da 1 MiB'a taşır)
; Dosya sistemi yok: parçalar diskte art arda durur, boyutları derleme anında
; Makefile'dan -D ile verilir (STAGE2_SECTORS, KERNEL_SECTORS).

bits 16
org 0x7C00

KERNEL_SEG      equ 0x1000              ; 0x1000:0x0000 = fiziksel 0x10000
CHUNK_SECTORS   equ 64                  ; Tek okumada en çok 64 sektör (32 KiB).
                                        ; 32 KiB'lık parçalar 64 KiB sınırını geçmez.

start:
    cli
    xor ax, ax
    mov ds, ax                          ; Segmentleri 0'a ayarla: adres = offset
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00                      ; Yığın boot sektörünün altına doğru büyür
    sti
    cld
    mov [boot_drive], dl                ; BIOS'un verdiği sürücü numarasını sakla

    mov si, msg_boot
    call puts

    ; --- Stage 2'yi oku: LBA 1, STAGE2_SECTORS sektör, 0x0000:0x7E00 ---
    mov eax, 1
    mov cx, STAGE2_SECTORS
    mov bx, 0x7E0                       ; segment 0x07E0 : offset 0 = 0x7E00
    call read_sectors

    ; --- Kernel'i oku: stage 2'nin hemen arkası, 0x1000:0x0000 ---
    mov eax, 1 + STAGE2_SECTORS
    mov cx, KERNEL_SECTORS
    mov bx, KERNEL_SEG
    call read_sectors

    mov dl, [boot_drive]                ; Stage 2 de sürücü numarasını bilsin
    jmp 0x0000:0x7E00                   ; Stage 2'ye geç (geri dönüş yok)

; read_sectors — INT 13h AH=42h (LBA genişletilmiş okuma) ile diski okur.
;   EAX = ilk sektör (LBA), CX = sektör sayısı, BX = hedef segment (offset 0)
; Büyük okumaları CHUNK_SECTORS'lük parçalara böler.
read_sectors:
.loop:
    test cx, cx
    jz .done
    mov dx, cx
    cmp dx, CHUNK_SECTORS
    jbe .go
    mov dx, CHUNK_SECTORS
.go:
    mov [dap.count], dx
    mov [dap.segment], bx
    mov [dap.lba], eax
    push eax
    push cx
    push dx
    mov si, dap
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc disk_error                       ; CF=1: okuma başarısız
    pop dx
    pop cx
    pop eax
    movzx edx, dx
    add eax, edx                        ; Sonraki LBA
    sub cx, dx                          ; Kalan sektör
    shl dx, 5                           ; sektör * 512 / 16 = sektör * 32 (paragraf)
    add bx, dx                          ; Hedef segmenti ilerlet
    jmp .loop
.done:
    ret

disk_error:
    mov si, msg_disk
    call puts
.halt:
    hlt
    jmp .halt

; puts — SI'deki sıfır sonlu metni BIOS teletype (INT 10h AH=0Eh) ile yazar.
puts:
    lodsb
    test al, al
    jz .end
    mov ah, 0x0E
    xor bx, bx
    int 0x10
    jmp puts
.end:
    ret

boot_drive  db 0
msg_boot    db "S1 ", 0
msg_disk    db "Disk hatasi", 0

; INT 13h AH=42h için Disk Address Packet (16 bayt)
align 4
dap:
    db 0x10, 0                          ; paket boyutu, ayrılmış
.count:   dw 0                          ; okunacak sektör sayısı
.offset:  dw 0                          ; hedef offset
.segment: dw 0                          ; hedef segment
.lba:     dq 0                          ; 64-bit başlangıç sektörü

times 510 - ($ - $$) db 0               ; 510 bayta tamamla (taşarsa NASM hata verir)
dw 0xAA55                               ; Boot imzası: BIOS bunu görmeden sektörü başlatmaz
