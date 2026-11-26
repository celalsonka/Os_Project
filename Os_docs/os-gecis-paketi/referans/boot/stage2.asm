; stage2.asm — 2. aşama yükleyici. 0x7E00'a yüklenir, 16-bit real mode'da başlar.
;
; Stage 1 diskten bizi (0x7E00) ve kernel'i (0x10000) belleğe getirdi. Burada:
;   [real mode]       1) CPU 64-bit çalışabiliyor mu?
;                     2) A20 hattını aç (1 MiB üstü bellek için)
;                     3) Bellek haritasını al (BIOS INT 15h, E820)
;                     4) Grafik modunu aç, framebuffer adresini öğren (VBE, INT 10h)
;   [protected mode]  5) Kernel'i 0x10000'dan 1 MiB'a kopyala
;                     6) Sayfa tablolarını kur (ilk 4 GiB birebir eşlenik)
;   [long mode]       7) PAE + LME + PG aç, 64-bit koda atla, kernel'e geç
; BIOS çağrıları yalnızca real mode'da çalışır; bu yüzden bilgi toplama en başta.
;
; Sonuç: kernel, boot_info'yu (include/boot_info.h) 0x9000'da bulur.
; Aşağıdaki BI_* sabitleri o yapının bayt ofsetleridir; boot_info.h değişirse
; burası da değişmeli (kernel/main.c'deki _Static_assert'ler bunu denetler).

bits 16
org 0x7E00

; ---- Bellek yerleşimi (alt 1 MiB) ----
BOOT_INFO       equ 0x9000              ; boot_info yapısı (+ altında bellek haritası)
PML4            equ 0x1000              ; Sayfa tabloları 0x1000-0x6FFF (6 sayfa)
PDPT            equ 0x2000
PD0             equ 0x3000              ; 4 adet PD ardışık: 0x3000..0x6FFF
VBE_INFO        equ 0xA000              ; VBE denetleyici bilgisi (512 bayt, geçici)
VBE_MODE        equ 0xA200              ; VBE mod bilgisi (256 bayt, geçici)
KERNEL_TMP      equ 0x10000             ; Stage 1'in kernel'i yüklediği yer
KERNEL_BASE     equ 0x100000            ; Kernel'in çalışacağı yer (1 MiB)

; ---- boot_info bayt ofsetleri (include/boot_info.h ile aynı olmalı) ----
BI_MAGIC        equ 0
BI_VERSION      equ 8
BI_FB_BASE      equ 16
BI_FB_SIZE      equ 24
BI_FB_WIDTH     equ 32
BI_FB_HEIGHT    equ 36
BI_FB_PITCH     equ 40
BI_FB_BPP       equ 44
BI_FB_RED       equ 48                  ; shift, size   (sonra yeşil: 50, mavi: 52)
BI_MEM_COUNT    equ 56
BI_MEM_MAP      equ 64
MAX_MEM_ENTRIES equ 128                 ; 128 * 24 = 3072 bayt: 0x9040..0x9C40

; ---- İstenen ekran modu ----
VBE_WIDTH       equ 1024
VBE_HEIGHT      equ 768

stage2:
    mov si, msg_s2
    call puts

    ; boot_info'nun ilk 64 baytını sıfırla, sonra imza ve sürümü yaz.
    mov di, BOOT_INFO
    mov cx, BI_MEM_MAP
    xor al, al
    rep stosb
    mov dword [BOOT_INFO + BI_MAGIC],     0x544F4F42   ; "BOOT"
    mov dword [BOOT_INFO + BI_MAGIC + 4], 0x4F464E49   ; "INFO"
    mov dword [BOOT_INFO + BI_VERSION],   2

    call check_cpu
    call enable_a20
    call detect_memory
    call set_video_mode             ; En sonda: ekran artık grafik modunda, yazı görünmez

    ; ---- Protected mode'a geçiş ----
    cli                             ; Kesmeler kapalı kalacak (henüz IDT yok)
    lgdt [gdt_ptr]
    mov eax, cr0
    or eax, 1                       ; CR0.PE = 1
    mov cr0, eax
    jmp 0x08:protected_mode         ; Far jump: CS'yi 32-bit kod seçicisiyle yükler

; ===================== Real mode yardımcıları =====================

; CPU long mode destekliyor mu? CPUID 0x80000001, EDX bit 29 (LM).
check_cpu:
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001             ; Genişletilmiş CPUID yoksa 64-bit de yoktur
    jb .no64
    mov eax, 0x80000001
    cpuid
    test edx, 1 << 29
    jz .no64
    ret
.no64:
    mov si, msg_no64
    call puts
    jmp halt

; A20 açık mı? AX = 1 (açık) / 0 (kapalı).
; Yöntem: 0x000500 ve 0x100500 aynı baytsa A20 kapalıdır (adres 20. bitte sarar).
a20_enabled:
    push ds
    push es
    xor ax, ax
    mov ds, ax                      ; DS:SI = 0000:0500 -> 0x000500
    not ax
    mov es, ax                      ; ES:DI = FFFF:0510 -> 0x100500
    mov si, 0x0500
    mov di, 0x0510
    mov al, [ds:si]                 ; Eski değerleri sakla
    mov ah, [es:di]
    push ax
    mov byte [ds:si], 0x00
    mov byte [es:di], 0xFF
    cmp byte [ds:si], 0xFF          ; Aynı bayt görünüyorsa A20 kapalı
    pop ax
    mov [ds:si], al                 ; Eski değerleri geri yaz (mov bayrakları değiştirmez)
    mov [es:di], ah
    mov ax, 0
    je .done
    inc ax
.done:
    pop es
    pop ds
    ret

enable_a20:
    call a20_enabled
    test ax, ax
    jnz .ok
    mov ax, 0x2401                  ; 1. yöntem: BIOS "A20'yi aç"
    int 0x15
    call a20_enabled
    test ax, ax
    jnz .ok
    in al, 0x92                     ; 2. yöntem: Fast A20 (sistem kontrol portu)
    or al, 2                        ; bit 1 = A20 aç
    and al, 0xFE                    ; bit 0 = sistemi sıfırla! 0 kalmalı
    out 0x92, al
    call a20_enabled
    test ax, ax
    jnz .ok
    mov si, msg_a20
    call puts
    jmp halt
.ok:
    ret

; Bellek haritası: INT 15h EAX=E820. Her çağrı bir bölge döndürür (24 bayt),
; EBX bir sonrakini işaret eder; EBX=0 olunca liste biter.
; 24 baytlık girdi doğrudan boot_info.mem_map[] içine yazılır (struct mem_region
; ile aynı düzen: base, length, type, ek öznitelik) — dönüştürme gerekmez.
detect_memory:
    xor ebx, ebx
    xor bp, bp                      ; BP = bulunan girdi sayısı
    mov di, BOOT_INFO + BI_MEM_MAP
.next:
    mov eax, 0xE820
    mov edx, 0x534D4150             ; "SMAP" imzası
    mov ecx, 24
    mov dword [di + 20], 1          ; BIOS 20 bayt yazarsa ek öznitelik "geçerli" kalsın
    int 0x15
    jc .done                        ; CF=1: liste bitti (ya da E820 yok)
    cmp eax, 0x534D4150
    jne .fail
    mov eax, [di + 8]               ; Uzunluk (alt dword) | (üst dword)
    or eax, [di + 12]
    jz .skip                        ; Uzunluğu 0 olan girdiyi at
    inc bp
    add di, 24
    cmp bp, MAX_MEM_ENTRIES
    jae .done
.skip:
    test ebx, ebx
    jnz .next
.done:
    test bp, bp
    jz .fail
    mov [BOOT_INFO + BI_MEM_COUNT], bp   ; Üst baytlar başta sıfırlanmıştı
    ret
.fail:
    mov si, msg_e820
    call puts
    jmp halt

; VBE: İstenen çözünürlükte (VBE_WIDTH x VBE_HEIGHT, 32 bpp, doğrusal framebuffer)
; modu bulup açar ve framebuffer bilgisini boot_info'ya yazar.
; Mod bulunamazsa boot_info.fb sıfır kalır; kernel yalnızca seri portu kullanır.
set_video_mode:
    mov dword [VBE_INFO], 'VBE2'    ; İmza: VBE 2.0+ bilgisi iste
    mov di, VBE_INFO
    mov ax, 0x4F00                  ; Denetleyici bilgisi
    int 0x10
    cmp ax, 0x004F                  ; AX=004Fh: işlev desteklendi ve başarılı
    jne .none
    mov si, [VBE_INFO + 14]         ; VideoModePtr (far işaretçi): offset
    mov ax, [VBE_INFO + 16]         ;                              segment
    mov fs, ax                      ; FS:SI = mod numaraları listesi (0FFFFh ile biter)
.try:
    mov cx, [fs:si]
    add si, 2
    cmp cx, 0xFFFF
    je .none
    mov [mode_number], cx           ; INT 10h CX'i bozabilir: modu sakla
    push si
    mov ax, 0x4F01                  ; Mod bilgisi: CX = mod numarası, ES:DI = tampon
    mov di, VBE_MODE
    int 0x10
    pop si
    cmp ax, 0x004F
    jne .try
    mov ax, [VBE_MODE]              ; ModeAttributes: bit0 desteklenir, bit4 grafik,
    and ax, 0x91                    ;                 bit7 doğrusal framebuffer
    cmp ax, 0x91
    jne .try
    cmp word [VBE_MODE + 18], VBE_WIDTH
    jne .try
    cmp word [VBE_MODE + 20], VBE_HEIGHT
    jne .try
    cmp byte [VBE_MODE + 25], 32    ; piksel başına bit
    jne .try
    cmp byte [VBE_MODE + 27], 6     ; bellek modeli 6 = doğrudan renk (RGB)
    jne .try

    mov bx, [mode_number]
    or bx, 0x4000                   ; bit 14: doğrusal framebuffer kullan
    mov ax, 0x4F02                  ; Modu ayarla
    int 0x10
    cmp ax, 0x004F
    jne .none

    ; ModeInfoBlock -> boot_info.fb
    mov eax, [VBE_MODE + 40]        ; PhysBasePtr
    mov [BOOT_INFO + BI_FB_BASE], eax
    movzx eax, word [VBE_MODE + 16] ; BytesPerScanLine (pitch)
    mov [BOOT_INFO + BI_FB_PITCH], eax
    movzx edx, word [VBE_MODE + 20] ; Yükseklik
    mov [BOOT_INFO + BI_FB_HEIGHT], edx
    mul edx                         ; EDX:EAX = pitch * yükseklik
    mov [BOOT_INFO + BI_FB_SIZE], eax
    movzx eax, word [VBE_MODE + 18]
    mov [BOOT_INFO + BI_FB_WIDTH], eax
    movzx eax, byte [VBE_MODE + 25]
    mov [BOOT_INFO + BI_FB_BPP], eax
    ; VBE sırası: (size, position). boot_info sırası: (shift, size) -> xchg.
    mov ax, [VBE_MODE + 31]         ; kırmızı: size, position
    xchg al, ah
    mov [BOOT_INFO + BI_FB_RED], ax
    mov ax, [VBE_MODE + 33]         ; yeşil
    xchg al, ah
    mov [BOOT_INFO + BI_FB_RED + 2], ax
    mov ax, [VBE_MODE + 35]         ; mavi
    xchg al, ah
    mov [BOOT_INFO + BI_FB_RED + 4], ax
    ret
.none:
    mov si, msg_vbe
    call puts
    ret

; puts — SI'deki sıfır sonlu metni BIOS ile yazar (yalnızca real mode).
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

halt:
    cli
    hlt
    jmp halt

mode_number dw 0
msg_s2      db "S2 ", 0
msg_no64    db "CPU 64-bit degil", 0
msg_a20     db "A20 acilamadi", 0
msg_e820    db "E820 hatasi", 0
msg_vbe     db "VBE modu yok", 0

; ===================== GDT =====================
; Düz (flat) bellek modeli: taban 0, sınır 4 GiB. Long mode'da taban/sınır yok sayılır;
; önemli olan erişim baytı ve L biti.
align 8
gdt:
    dq 0                            ; 0x00: boş tanımlayıcı (zorunlu)
    dq 0x00CF9A000000FFFF           ; 0x08: 32-bit kod (G=1, D=1)
    dq 0x00CF92000000FFFF           ; 0x10: veri (okunur/yazılır)
    dq 0x00AF9A000000FFFF           ; 0x18: 64-bit kod (G=1, L=1, D=0)
gdt_end:
gdt_ptr:
    dw gdt_end - gdt - 1
    dd gdt

; ===================== Protected mode (32-bit) =====================
bits 32
protected_mode:
    mov ax, 0x10                    ; Veri seçicisi
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x7C00

    ; Kernel'i 1 MiB'a taşı (A20 açık, 32-bit adresleme).
    mov esi, KERNEL_TMP
    mov edi, KERNEL_BASE
    mov ecx, KERNEL_SECTORS * 512 / 4
    rep movsd

    ; Sayfa tabloları: 6 sayfayı sıfırla.
    mov edi, PML4
    xor eax, eax
    mov ecx, 6 * 4096 / 4
    rep stosd

    ; PML4[0] -> PDPT; PDPT[0..3] -> PD0..PD3 (her biri 1 GiB). 0x3 = Present | RW.
    mov dword [PML4], PDPT | 3
    mov dword [PDPT],      (PD0 + 0x0000) | 3
    mov dword [PDPT + 8],  (PD0 + 0x1000) | 3
    mov dword [PDPT + 16], (PD0 + 0x2000) | 3
    mov dword [PDPT + 24], (PD0 + 0x3000) | 3

    ; 2048 adet 2 MiB'lık sayfa = 4 GiB birebir eşleme (sanal adres = fiziksel adres).
    mov edi, PD0
    mov eax, 0x83                   ; Present | RW | PS (bit 7: 2 MiB sayfa)
    mov ecx, 2048
.fill_pd:
    mov [edi], eax
    add eax, 0x200000
    add edi, 8
    loop .fill_pd

    ; Long mode'a geçiş: PAE aç, CR3'e PML4'ü ver, EFER.LME aç, sayfalamayı aç.
    mov eax, cr4
    or eax, 1 << 5                  ; CR4.PAE
    mov cr4, eax
    mov eax, PML4
    mov cr3, eax
    mov ecx, 0xC0000080             ; IA32_EFER
    rdmsr
    or eax, 1 << 8                  ; EFER.LME
    wrmsr
    mov eax, cr0
    or eax, 1 << 31                 ; CR0.PG -> long mode (uyumluluk alt modu) etkin
    mov cr0, eax
    jmp 0x18:long_mode              ; 64-bit kod seçicisi: tam 64-bit moda geç

; ===================== Long mode (64-bit) =====================
bits 64
long_mode:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor ax, ax
    mov fs, ax
    mov gs, ax
    mov edi, BOOT_INFO              ; System V ABI: ilk argüman RDI = boot_info
    mov rax, KERNEL_BASE
    jmp rax                         ; Kernel'in _start'ı; geri dönüş yok

; Bölümü sektör sınırına tamamla. Stage 2 ayrılan alana sığmazsa NASM hata verir
; ("TIMES value is negative"); Makefile'daki STAGE2_SECTORS'u artır.
times STAGE2_SECTORS * 512 - ($ - $$) db 0
