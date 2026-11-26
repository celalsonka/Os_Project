; stage1.asm — Boot sektörü: diskin ilk 512 baytı (16-bit real mode).
;
; BIOS açılışta bu sektörü 0x7C00'e kopyalar ve buraya atlar (DL = açılan disk).
; 512 bayta bir disk okuyucu dışında pek bir şey sığmaz; bu yüzden tek işimiz:
;   Stage 2'yi (disk sektörü 1'den itibaren) 0x7E00'e,
;   kernel'i (Stage 2'nin arkasından) 0x10000'e okuyup Stage 2'ye atlamak.
; Dosya sistemi yok: parçalar diskte art arda durur; sektör sayılarını
; Makefile derleme anında -DSTAGE2_SECTORS / -DKERNEL_SECTORS ile verir.

bits 16
org 0x7C00                      ; BIOS bizi bu adrese koyar; etiket adresleri buna göre

STAGE2_SEG      equ 0x07E0      ; 0x07E0:0 = fiziksel 0x7E00 (segment * 16 + offset)
KERNEL_SEG      equ 0x1000      ; 0x1000:0 = fiziksel 0x10000
CHUNK           equ 64          ; Bir BIOS çağrısında en çok 64 sektör (32 KiB) oku:
                                ; bazı BIOS'lar 127'den fazlasını kabul etmez ve
                                ; 32 KiB'lık parçalar 64 KiB segment sınırını aşmaz.

start:
    ; BIOS segment yazmaçlarını rastgele bırakabilir; hepsini 0 yap ki
    ; "adres = offset" olsun. Yığın 0x7C00'ün altına doğru büyür.
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    cld
    mov [boot_drive], dl

    mov si, msg_hello
    call print

    mov eax, 1                  ; Stage 2: LBA 1'den başlar
    mov cx, STAGE2_SECTORS
    mov bx, STAGE2_SEG
    call read_disk

    mov eax, 1 + STAGE2_SECTORS ; Kernel: Stage 2'nin hemen arkası
    mov cx, KERNEL_SECTORS
    mov bx, KERNEL_SEG
    call read_disk

    mov dl, [boot_drive]        ; Stage 2 de disk numarasını alsın
    jmp 0:0x7E00

; read_disk — Diskten sektör okur (INT 13h AH=42h, LBA ile "genişletilmiş okuma").
;   Girdi: EAX = ilk sektör (LBA), CX = sektör sayısı, BX = hedef segment (offset 0)
;   Bozulan: EAX, BX, CX, DX, SI
; LBA (Logical Block Address): diskteki sektörlerin 0'dan başlayan sıra numarası;
; eski silindir/kafa/sektör (CHS) hesabından kurtarır.
read_disk:
    test cx, cx
    jz .done
    mov dx, cx                  ; DX = bu turda okunacak = min(CX, CHUNK)
    cmp dx, CHUNK
    jbe .read
    mov dx, CHUNK
.read:
    mov [dap.count], dx
    mov [dap.segment], bx
    mov [dap.lba], eax
    pushad                      ; BIOS çağrısı yazmaçları (32-bit halleri dahil) bozabilir
    mov si, dap                 ; DS:SI = Disk Address Packet
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc .error                   ; CF = 1: okuma hatası
    popad
    movzx edx, dx
    add eax, edx                ; Sonraki LBA
    sub cx, dx                  ; Kalan sektör
    shl dx, 5                   ; Sektör (512 B) = 32 paragraf (16 B) -> segment ilerlet
    add bx, dx
    jmp read_disk
.done:
    ret
.error:
    mov si, msg_disk_error
    call print
.halt:
    hlt
    jmp .halt

; print — DS:SI'deki sıfır sonlu metni BIOS teletype servisiyle (INT 10h AH=0Eh) yazar.
;   Bozulan: AX, BX, SI
print:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    xor bx, bx                  ; Sayfa 0
    int 0x10
    jmp print
.done:
    ret

boot_drive      db 0
msg_hello       db "S1 ", 0
msg_disk_error  db "Disk okunamadi", 0

; INT 13h AH=42h'nin beklediği 16 baytlık paket (alan sırası BIOS'ça belirlenmiş).
align 4
dap:            db 0x10, 0      ; Paket boyutu, ayrılmış
.count:         dw 0            ; Sektör sayısı
.offset:        dw 0            ; Hedef offset (önce offset, sonra segment)
.segment:       dw 0
.lba:           dq 0            ; Başlangıç sektörü

times 510 - ($ - $$) db 0       ; 510 bayta tamamla; kod büyürse NASM hata verir
dw 0xAA55                       ; Boot imzası: BIOS bu iki bayt olmadan sektörü başlatmaz
