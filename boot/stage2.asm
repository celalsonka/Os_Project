; stage2.asm — İkinci aşama yükleyici. 0x7E00'de, 16-bit real mode'da başlar.
;
; Görevi: bilgi topla, 64-bit moda geç, kernel'e devret.
;   [real mode]      CPU 64-bit mi? · A20'yi aç · bellek haritası (E820) · grafik modu (VBE)
;   [protected mode] kernel'i 0x10000'den 1 MiB'a taşı · sayfa tablolarını kur
;   [long mode]      RDI = boot_info, 0x100000'a atla
; BIOS servisleri (INT xx) yalnızca real mode'da çalışır; bu yüzden bilgi önce toplanır.
; Toplanan bilgi 0x9000'deki boot_info yapısına yazılır (include/boot_info.h).

bits 16
org 0x7E00

; ---- Bellek yerleşimi (alt 1 MiB, bkz. Sistem_Yapısı.md) ----
BOOT_INFO       equ 0x9000
PML4            equ 0x1000      ; Sayfa tabloları: PML4, PDPT ve 4 adet PD (0x1000-0x6FFF)
PDPT            equ 0x2000
PD              equ 0x3000
VBE_CTRL_INFO   equ 0xA000      ; VBE'nin dolduracağı geçici tamponlar
VBE_MODE_INFO   equ 0xA200
KERNEL_LOAD     equ 0x10000     ; Stage 1'in kernel'i okuduğu yer
KERNEL_ADDR     equ 0x100000    ; Kernel'in çalışacağı yer (1 MiB)

; ---- boot_info alan ofsetleri (include/boot_info.h ile aynı olmalı) ----
BI_MAGIC        equ 0
BI_VERSION      equ 8
BI_FB_BASE      equ 16
BI_FB_SIZE      equ 24
BI_FB_WIDTH     equ 32
BI_FB_HEIGHT    equ 36
BI_FB_PITCH     equ 40
BI_FB_BPP       equ 44
BI_FB_COLORS    equ 48          ; kırmızı/yeşil/mavi: (shift, size) çiftleri
BI_MEM_COUNT    equ 56
BI_MEM_MAP      equ 64
E820_ENTRY_SIZE equ 24
MAX_E820        equ 128         ; 128 * 24 bayt: 0x9040-0x9C3F

SCREEN_WIDTH    equ 1024        ; İstenen grafik modu: 1024x768, 32 bit/piksel
SCREEN_HEIGHT   equ 768
SCREEN_BPP      equ 32

; GDT seçicileri (aşağıdaki gdt tablosundaki bayt ofsetleri)
CODE32_SEL      equ 0x08
DATA_SEL        equ 0x10
CODE64_SEL      equ 0x18

stage2:
    mov si, msg_hello
    call print

    ; boot_info başlığını sıfırla, imza ve sürümü yaz.
    mov di, BOOT_INFO
    mov cx, BI_MEM_MAP
    xor al, al
    rep stosb
    mov dword [BOOT_INFO + BI_MAGIC], 'BOOT'     ; NASM 'BOOT'u bayt sırasıyla yazar
    mov dword [BOOT_INFO + BI_MAGIC + 4], 'INFO'
    mov dword [BOOT_INFO + BI_VERSION], 1

    call check_long_mode
    call enable_a20
    call read_memory_map
    call set_video_mode         ; En son: grafik moduna geçince BIOS yazısı görünmez

    ; ---- Protected mode'a geçiş ----
    ; GDT (Global Descriptor Table): bellek segmentlerini tarif eden tablo. Protected ve
    ; long mode'da segment yazmaçları adres değil, bu tablodaki bir girdinin numarasını
    ; (seçici) tutar. CR0.PE biti protected mode'u açar; ardından gelen far jump CS'yi
    ; yeni bir seçiciyle yükler ve işlemci 32-bit kod çalıştırmaya başlar.
    cli                         ; Kesmeler kernel kendi IDT'sini kurana kadar kapalı
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1                   ; CR0.PE
    mov cr0, eax
    jmp CODE32_SEL:protected_mode

; ======================= Real mode yordamları =======================

; check_long_mode — CPU 64-bit (long mode) destekliyor mu? Desteklemiyorsa durur.
; CPUID 0x80000001, EDX bit 29 = LM. Önce bu işlevin var olup olmadığına bakılır.
; Bozulan: EAX, EBX, ECX, EDX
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

; a20_on — A20 hattı açık mı? Çıktı: ZF = 0 açık, ZF = 1 kapalı. Bozulan: AX
; A20: 8086 uyumluluğu için adresin 20. biti kapalı gelebilir; o zaman 1 MiB üstü
; adresler başa "sarar" (0x100500 aslında 0x000500 olur). Test: iki adrese farklı
; değer yaz, biri diğerini değiştirdiyse sarma var demektir.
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
    mov al, [ds:si]             ; Eski değerleri sakla
    mov ah, [es:di]
    push ax
    mov byte [ds:si], 0x00
    mov byte [es:di], 0xFF
    cmp byte [ds:si], 0xFF      ; Eşitse sarma var -> A20 kapalı (ZF = 1)
    pop ax
    mov [ds:si], al             ; Geri yükle (mov bayrakları değiştirmez)
    mov [es:di], ah
    pop di
    pop si
    pop es
    pop ds
    ret

; enable_a20 — A20'yi açar; önce BIOS ile, olmazsa "Fast A20" portuyla dener.
; Kaynak: OSDev "A20 Line". (8042 klavye denetleyicisi yöntemi bilinçli olarak yok.)
enable_a20:
    call a20_on
    jnz .ok
    mov ax, 0x2401              ; BIOS: A20'yi aç
    int 0x15
    call a20_on
    jnz .ok
    in al, 0x92                 ; Fast A20: sistem kontrol portu
    or al, 0x02                 ; bit 1 = A20
    and al, 0xFE                ; bit 0 makineyi sıfırlar; 0 kalmalı
    out 0x92, al
    call a20_on
    jnz .ok
    mov si, msg_no_a20
    jmp fail
.ok:
    ret

; read_memory_map — BIOS'tan fiziksel bellek haritasını alır (INT 15h, EAX=E820).
; Her çağrı bir bölge (24 bayt) döndürür; EBX bir sonrakinin işaretidir, 0 ise bitti.
; Girdiler boot_info.mem_map[]'e olduğu gibi yazılır; sıralama/birleştirme kernel'in işi.
; Kaynak: OSDev "Detecting Memory (x86)". Bozulan: EAX, EBX, ECX, EDX, DI, BP
read_memory_map:
    mov di, BOOT_INFO + BI_MEM_MAP
    xor ebx, ebx
    xor bp, bp                  ; Girdi sayısı
.next:
    mov eax, 0xE820
    mov edx, 'PAMS'             ; "SMAP" imzası (EDX = 0x534D4150)
    mov ecx, E820_ENTRY_SIZE
    mov dword [di + 20], 1      ; BIOS yalnızca 20 bayt yazarsa ek öznitelik "geçerli" kalsın
    int 0x15
    jc .end                     ; CF = 1: liste bitti
    cmp eax, 'PAMS'
    jne .error
    mov eax, [di + 8]           ; Uzunluğu 0 olan girdiyi atla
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

; set_video_mode — VBE ile SCREEN_WIDTH x SCREEN_HEIGHT x 32 bit modunu bulup açar,
; framebuffer bilgisini boot_info.fb'ye yazar. Bulamazsa fb sıfır kalır (kernel yalnızca
; seri portu kullanır). VBE: BIOS'un grafik kartı arayüzü. 4F00h mod listesini, 4F01h bir
; modun ayrıntısını verir, 4F02h modu açar. Kaynak: OSDev "VESA Video Modes".
set_video_mode:
    mov dword [VBE_CTRL_INFO], 'VBE2'   ; VBE 2.0+ bilgisi istiyoruz
    mov di, VBE_CTRL_INFO
    mov ax, 0x4F00
    int 0x10
    cmp ax, 0x004F              ; 0x004F = "destekleniyor ve başarılı"
    jne .not_found
    mov si, [VBE_CTRL_INFO + 14] ; Mod listesi: far işaretçi (offset, segment);
    mov ax, [VBE_CTRL_INFO + 16] ; liste 0xFFFF ile biter
    mov fs, ax
.next_mode:
    mov cx, [fs:si]
    add si, 2
    cmp cx, 0xFFFF
    je .not_found
    mov [mode], cx
    push si
    mov ax, 0x4F01              ; CX = mod, ES:DI = 256 baytlık ModeInfoBlock
    mov di, VBE_MODE_INFO
    int 0x10
    pop si
    cmp ax, 0x004F
    jne .next_mode
    ; Öznitelik bitleri: 0 = destekleniyor, 4 = grafik, 7 = doğrusal framebuffer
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
    cmp byte [VBE_MODE_INFO + 27], 6    ; Bellek modeli 6 = doğrudan renk (RGB)
    jne .next_mode

    mov bx, [mode]
    or bx, 0x4000               ; bit 14: doğrusal framebuffer ile aç
    mov ax, 0x4F02
    int 0x10
    cmp ax, 0x004F
    jne .not_found

    ; ModeInfoBlock -> boot_info.fb
    mov eax, [VBE_MODE_INFO + 40]       ; Framebuffer fiziksel adresi
    mov [BOOT_INFO + BI_FB_BASE], eax
    movzx eax, word [VBE_MODE_INFO + 18]
    mov [BOOT_INFO + BI_FB_WIDTH], eax
    movzx eax, word [VBE_MODE_INFO + 20]
    mov [BOOT_INFO + BI_FB_HEIGHT], eax
    movzx edx, word [VBE_MODE_INFO + 16] ; Satır başına bayt (pitch)
    mov [BOOT_INFO + BI_FB_PITCH], edx
    mul edx                             ; EAX = yükseklik * pitch
    mov [BOOT_INFO + BI_FB_SIZE], eax
    mov dword [BOOT_INFO + BI_FB_BPP], SCREEN_BPP
    ; Renk konumları: VBE'de (boyut, konum) sırası var, boot_info'da (shift, size).
    mov ax, [VBE_MODE_INFO + 31]        ; kırmızı
    xchg al, ah
    mov [BOOT_INFO + BI_FB_COLORS], ax
    mov ax, [VBE_MODE_INFO + 33]        ; yeşil
    xchg al, ah
    mov [BOOT_INFO + BI_FB_COLORS + 2], ax
    mov ax, [VBE_MODE_INFO + 35]        ; mavi
    xchg al, ah
    mov [BOOT_INFO + BI_FB_COLORS + 4], ax
    ret
.not_found:
    mov si, msg_no_vbe
    call print
    ret

; print — DS:SI'deki sıfır sonlu metni BIOS ile yazar. Bozulan: AX, BX, SI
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

; fail — SI'deki hata mesajını yazar ve işlemciyi durdurur.
fail:
    call print
.halt:
    cli
    hlt
    jmp .halt

mode                dw 0
msg_hello           db "S2 ", 0
msg_no_long_mode    db "CPU 64-bit degil", 0
msg_no_a20          db "A20 acilamadi", 0
msg_no_e820         db "Bellek haritasi alinamadi", 0
msg_no_vbe          db "Grafik modu yok ", 0

; ======================= GDT =======================
; Düz bellek: her segment 0'dan başlar, 4 GiB uzunluğundadır. Long mode'da taban ve
; sınır zaten yok sayılır; önemli olan erişim baytı (9A = kod, 92 = veri) ve bayrak
; dörtlüsü (C = 32-bit, A = 64-bit: L biti 1, D biti 0). Kaynak: OSDev "GDT".
align 8
gdt:
    dq 0                        ; 0x00: boş girdi (işlemci şart koşar)
    dq 0x00CF9A000000FFFF       ; 0x08: 32-bit kod
    dq 0x00CF92000000FFFF       ; 0x10: veri
    dq 0x00AF9A000000FFFF       ; 0x18: 64-bit kod
gdt_descriptor:
    dw gdt_descriptor - gdt - 1 ; Tablo boyutu - 1
    dd gdt                      ; Tablo adresi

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

    ; Kernel'i 1 MiB'a taşı. Real mode'da 1 MiB üstüne erişilemediği, protected
    ; mode'da da BIOS ile disk okunamadığı için iki adımda yapılıyor.
    mov esi, KERNEL_LOAD
    mov edi, KERNEL_ADDR
    mov ecx, KERNEL_SECTORS * 512 / 4
    rep movsd

    ; ---- Sayfa tabloları: ilk 4 GiB birebir (sanal adres = fiziksel adres) ----
    ; Long mode sayfalama olmadan çalışmaz. 4 seviyeli yapının en alt seviyesini
    ; 2 MiB'lık "büyük sayfalar"la bitiriyoruz: PML4[0] -> PDPT[0..3] -> 4 PD x 512 girdi.
    ; Her tablo 4 KiB'dır (512 girdi x 8 bayt). Kaynak: OSDev "Setting Up Long Mode".
    mov edi, PML4               ; 6 tabloyu sıfırla
    xor eax, eax
    mov ecx, 6 * 4096 / 4
    rep stosd

    PAGE_PRESENT_RW equ 0x03    ; Girdi bayrakları: var (bit 0) + yazılabilir (bit 1)
    PAGE_HUGE       equ 0x80    ; PD girdisinde bit 7: 2 MiB sayfa
    mov dword [PML4], PDPT | PAGE_PRESENT_RW
    mov edi, PDPT               ; PDPT[i] -> PD + i * 4 KiB (her biri 1 GiB'ı kapsar)
    mov eax, PD | PAGE_PRESENT_RW
    mov ecx, 4
.fill_pdpt:
    mov [edi], eax
    add eax, 0x1000
    add edi, 8
    loop .fill_pdpt
    mov edi, PD                 ; 4 * 512 = 2048 girdi x 2 MiB = 4 GiB
    mov eax, PAGE_PRESENT_RW | PAGE_HUGE
    mov ecx, 2048
.fill_pd:
    mov [edi], eax
    add eax, 0x200000
    add edi, 8
    loop .fill_pd

    ; ---- Long mode'a geçiş (sıra önemli) ----
    mov eax, cr4
    or eax, 1 << 5              ; CR4.PAE: 64-bit sayfa tablosu biçimi
    mov cr4, eax
    mov eax, PML4
    mov cr3, eax                ; CR3: en üst sayfa tablosunun adresi
    mov ecx, 0xC0000080         ; IA32_EFER MSR'ı
    rdmsr
    or eax, 1 << 8              ; EFER.LME: long mode'u etkinleştir
    wrmsr
    mov eax, cr0
    or eax, 1 << 31             ; CR0.PG: sayfalama açılınca long mode devreye girer
    mov cr0, eax
    jmp CODE64_SEL:long_mode    ; 64-bit kod seçicisiyle tam 64-bit moda geç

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
    mov edi, BOOT_INFO          ; System V çağrı kuralı: ilk argüman RDI'da
    mov rax, KERNEL_ADDR
    jmp rax                     ; Kernel'in _start'ı; geri dönüş yok

; Ayrılan sektörlere tamamla; Stage 2 sığmazsa NASM hata verir (STAGE2_SECTORS'u artır).
times STAGE2_SECTORS * 512 - ($ - $$) db 0
