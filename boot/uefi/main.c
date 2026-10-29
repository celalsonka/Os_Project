/*
 * main.c — UEFI bootloader (BOOTX64.EFI)
 *
 * Aşama 0: Firmware (OVMF) bu dosyadan üretilen BOOTX64.EFI'yi ESP'de bulur,
 * belleğe yükler ve efi_main() fonksiyonunu çağırır. Bu noktada işlemci
 * zaten 64-bit long mode'dadır, paging açıktır ve Boot Services kullanılabilir.
 *
 * Aşama 1: Kernel'in ihtiyaç duyacağı iki temel bilgiyi firmware'den alır:
 *   1) Memory map    : RAM'in hangi bölgeleri boş, hangileri firmware'e/donanıma ait
 *   2) GOP framebuffer: Ekran belleğinin adresi, çözünürlüğü ve piksel formatı
 * Bilgiler ekrana ve seri porta yazdırılır; framebuffer'a doğrudan renkli
 * kareler çizilerek adresin doğru olduğu görsel olarak da doğrulanır.
 *
 * Not: Ekrana giden metinler bilerek ASCII'dir (Türkçe harf yok); OVMF'nin
 * konsol fontu ASCII dışı karakterleri göstermeyebilir.
 */

#include <efi.h>     /* UEFI tipleri ve tablo tanımları (EFI_SYSTEM_TABLE vb.) */
#include <efilib.h>  /* gnu-efi yardımcı kütüphanesi (InitializeLib, Print, BS, ST) */

/* GetMemoryMap()'in döndürdüğü her şeyi bir arada tutan yapı. */
struct memory_map {
    EFI_MEMORY_DESCRIPTOR *buffer;  /* Tanımlayıcı (descriptor) dizisi */
    UINTN size;                     /* Dizinin bayt cinsinden toplam boyutu */
    UINTN key;                      /* Haritanın "sürümü"; ExitBootServices() bunu ister (Aşama 2) */
    UINTN desc_size;                /* TEK bir tanımlayıcının boyutu (dikkat: sizeof'tan büyük olabilir!) */
    UINT32 desc_version;            /* Tanımlayıcı yapısının sürümü */
};

/* UEFI bellek tiplerinin okunabilir adları (sabit genişlikte, tablo düzgün hizalansın). */
static const CHAR16 *memory_type_names[] = {
    [EfiReservedMemoryType]      = L"Reserved          ",
    [EfiLoaderCode]              = L"LoaderCode        ",
    [EfiLoaderData]              = L"LoaderData        ",
    [EfiBootServicesCode]        = L"BootServicesCode  ",
    [EfiBootServicesData]        = L"BootServicesData  ",
    [EfiRuntimeServicesCode]     = L"RuntimeSvcCode    ",
    [EfiRuntimeServicesData]     = L"RuntimeSvcData    ",
    [EfiConventionalMemory]      = L"Conventional      ",
    [EfiUnusableMemory]          = L"Unusable          ",
    [EfiACPIReclaimMemory]       = L"ACPIReclaim       ",
    [EfiACPIMemoryNVS]           = L"ACPI_NVS          ",
    [EfiMemoryMappedIO]          = L"MMIO              ",
    [EfiMemoryMappedIOPortSpace] = L"MMIOPortSpace     ",
    [EfiPalCode]                 = L"PalCode           ",
    [EfiPersistentMemory]        = L"Persistent        ",
    [EfiUnacceptedMemoryType]    = L"Unaccepted        ",
};

static const CHAR16 *memory_type_name(UINT32 type)
{
    if (type < EfiMaxMemoryType && memory_type_names[type] != NULL)
        return memory_type_names[type];
    return L"(bilinmeyen)      ";
}

/*
 * Bir bölge ExitBootServices()'ten sonra kernel tarafından serbestçe
 * kullanılabilir mi? Boot Services ve Loader bölgeleri firmware işini
 * bitirince boşa çıkar; Runtime, ACPI NVS, MMIO vb. ise asla dokunulmamalıdır.
 */
static BOOLEAN is_usable_after_exit(UINT32 type)
{
    switch (type) {
    case EfiConventionalMemory:
    case EfiLoaderCode:
    case EfiLoaderData:
    case EfiBootServicesCode:
    case EfiBootServicesData:
        return TRUE;
    default:
        return FALSE;
    }
}

/*
 * Memory map'i alır. Klasik iki adımlı UEFI kalıbı:
 *   1) Boş tamponla çağır → EFI_BUFFER_TOO_SMALL döner ve gereken boyutu söyler.
 *   2) O kadar yer ayır, tekrar çağır.
 * İnce nokta: AllocatePool() çağrısının kendisi de haritaya yeni bir girdi
 * ekleyebilir (harita büyür). Bu yüzden birkaç tanımlayıcı fazladan yer
 * ayırırız ve yine de yetmezse döngüyle baştan deneriz.
 */
static EFI_STATUS get_memory_map(struct memory_map *mm)
{
    EFI_STATUS status;

    mm->buffer = NULL;
    mm->size = 0;

    for (;;) {
        status = uefi_call_wrapper(BS->GetMemoryMap, 5, &mm->size, mm->buffer,
                                   &mm->key, &mm->desc_size, &mm->desc_version);
        if (status != EFI_BUFFER_TOO_SMALL)
            break;

        /* Tampon küçük (ya da hiç yok): eskisini bırak, payla birlikte yeniden ayır. */
        if (mm->buffer != NULL)
            uefi_call_wrapper(BS->FreePool, 1, mm->buffer);
        mm->size += 2 * mm->desc_size;
        status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData,
                                   mm->size, (void **)&mm->buffer);
        if (EFI_ERROR(status))
            return status;
    }
    return status;
}

/*
 * Memory map'i tablo olarak yazdırır ve özetler.
 * Tanımlayıcılar üzerinde dizi indeksiyle (buffer[i]) DEĞİL, desc_size
 * adımlarıyla ilerlenir: firmware, yapının sonuna alan ekleyebilir.
 */
static void print_memory_map(const struct memory_map *mm)
{
    UINTN count = mm->size / mm->desc_size;
    UINT64 usable_pages = 0;
    UINT64 conventional_pages = 0;
    UINT64 highest_addr = 0;

    Print(L"\r\n--- Memory map: %ld girdi (descriptor %ld bayt, surum %d) ---\r\n",
          (UINT64)count, (UINT64)mm->desc_size, mm->desc_version);
    Print(L"  #  Tip                 Fiziksel baslangic  Sayfa(4K)   Boyut\r\n");

    for (UINTN i = 0; i < count; i++) {
        EFI_MEMORY_DESCRIPTOR *d =
            (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)mm->buffer + i * mm->desc_size);
        UINT64 bytes = d->NumberOfPages * EFI_PAGE_SIZE; /* UEFI sayfası her zaman 4 KiB */

        /* Küçük bölgeleri KiB, büyükleri MiB olarak göster. */
        if (bytes >= 1024 * 1024)
            Print(L"%3ld  %s 0x%016lx  %8ld  %6ld MiB\r\n", (UINT64)i,
                  memory_type_name(d->Type), d->PhysicalStart, d->NumberOfPages,
                  bytes / (1024 * 1024));
        else
            Print(L"%3ld  %s 0x%016lx  %8ld  %6ld KiB\r\n", (UINT64)i,
                  memory_type_name(d->Type), d->PhysicalStart, d->NumberOfPages,
                  bytes / 1024);

        /* En yüksek adresi yalnızca kullanılabilir bölgelerden hesaplıyoruz:
         * Reserved/MMIO girdileri RAM değil, adres alanındaki deliklerdir
         * (ör. QEMU'da 0xE0000000'daki PCIe ECAM alanı) ve sonucu şişirir. */
        if (is_usable_after_exit(d->Type)) {
            usable_pages += d->NumberOfPages;
            if (d->PhysicalStart + bytes > highest_addr)
                highest_addr = d->PhysicalStart + bytes;
        }
        if (d->Type == EfiConventionalMemory)
            conventional_pages += d->NumberOfPages;
    }

    Print(L"Bos (Conventional)            : %ld MiB\r\n",
          conventional_pages * EFI_PAGE_SIZE / (1024 * 1024));
    Print(L"ExitBootServices sonrasi bos  : %ld MiB\r\n",
          usable_pages * EFI_PAGE_SIZE / (1024 * 1024));
    Print(L"Kullanilabilir RAM ust siniri : 0x%lx\r\n", highest_addr);
}

static const CHAR16 *pixel_format_name(EFI_GRAPHICS_PIXEL_FORMAT fmt)
{
    switch (fmt) {
    case PixelRedGreenBlueReserved8BitPerColor: return L"RGBX 8:8:8:8";
    case PixelBlueGreenRedReserved8BitPerColor: return L"BGRX 8:8:8:8";
    case PixelBitMask:                          return L"BitMask";
    case PixelBltOnly:                          return L"BltOnly (framebuffer yok)";
    default:                                    return L"(bilinmeyen)";
    }
}

/*
 * GOP (Graphics Output Protocol): UEFI'nin grafik ekran arayüzü.
 * Asıl değerli bilgi FrameBufferBase'tir: ExitBootServices()'ten sonra
 * GOP fonksiyonları kullanılamaz, ama bu fiziksel adrese yazmaya devam
 * ederek ekrana çizebiliriz. Kernel'in yazı yazması (Aşama 4) buna dayanır.
 */
static EFI_STATUS get_gop(EFI_GRAPHICS_OUTPUT_PROTOCOL **gop)
{
    /* LocateProtocol: Sistemde bu GUID'i sağlayan ilk protokol örneğini bul. */
    return uefi_call_wrapper(BS->LocateProtocol, 3, &GraphicsOutputProtocol,
                             NULL, (void **)gop);
}

static void print_gop(EFI_GRAPHICS_OUTPUT_PROTOCOL *gop)
{
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = gop->Mode->Info;

    Print(L"\r\n--- GOP framebuffer ---\r\n");
    Print(L"Mod                : %d / %d (toplam mod sayisi)\r\n",
          gop->Mode->Mode, gop->Mode->MaxMode);
    Print(L"Cozunurluk         : %d x %d\r\n",
          info->HorizontalResolution, info->VerticalResolution);
    /* Pitch: bir satırın bellekteki piksel sayısı. Görünür genişlikten BÜYÜK
     * olabilir (hizalama dolgusu); y. satırın adresi = base + y * pitch * 4. */
    Print(L"Satir basina piksel: %d (pitch = %d bayt)\r\n",
          info->PixelsPerScanLine, info->PixelsPerScanLine * 4);
    Print(L"Piksel formati     : %s\r\n", pixel_format_name(info->PixelFormat));
    Print(L"Framebuffer adresi : 0x%lx\r\n", gop->Mode->FrameBufferBase);
    Print(L"Framebuffer boyutu : %ld bayt (%ld KiB)\r\n",
          (UINT64)gop->Mode->FrameBufferSize, (UINT64)gop->Mode->FrameBufferSize / 1024);
}

/*
 * Framebuffer'a GOP fonksiyonlarını KULLANMADAN, doğrudan bellek yazarak
 * kırmızı-yeşil-mavi üç kare çizer. Kareler ekranda doğru renk ve konumda
 * görünürse adres, pitch ve piksel formatını doğru anlamışız demektir.
 */
static void draw_test_pattern(EFI_GRAPHICS_OUTPUT_PROTOCOL *gop)
{
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = gop->Mode->Info;
    UINT32 *fb = (UINT32 *)(UINTN)gop->Mode->FrameBufferBase;
    UINT32 pitch = info->PixelsPerScanLine;
    UINT32 colors[3];
    const UINT32 square = 40, gap = 10, margin = 10;

    /* Bellekte bayt sırası BGRX ise little-endian 32-bit değer 0x00RRGGBB olur;
     * RGBX ise 0x00BBGGRR. BitMask/BltOnly formatlarını bu aşamada desteklemiyoruz. */
    if (info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) {
        colors[0] = 0x00FF0000; colors[1] = 0x0000FF00; colors[2] = 0x000000FF;
    } else if (info->PixelFormat == PixelRedGreenBlueReserved8BitPerColor) {
        colors[0] = 0x000000FF; colors[1] = 0x0000FF00; colors[2] = 0x00FF0000;
    } else {
        Print(L"Test deseni atlandi: piksel formati desteklenmiyor.\r\n");
        return;
    }

    /* Kareleri sağ üst köşeye yerleştir. */
    UINT32 x0 = info->HorizontalResolution - margin - 3 * square - 2 * gap;
    for (UINT32 c = 0; c < 3; c++) {
        UINT32 left = x0 + c * (square + gap);
        for (UINT32 y = margin; y < margin + square; y++)
            for (UINT32 x = left; x < left + square; x++)
                fb[y * pitch + x] = colors[c];  /* Piksel adresi = satır * pitch + sütun */
    }
}

/*
 * efi_main: Uygulamanın giriş noktası.
 *   ImageHandle : Firmware'in bu uygulamaya verdiği "kimlik" (handle).
 *   SystemTable : Tüm UEFI servislerine (konsol, bellek, boot/runtime
 *                 servisleri) ulaştığımız ana tablo.
 *
 * EFIAPI makrosu, fonksiyonun Microsoft x64 çağrı kuralını kullanmasını
 * sağlar (UEFI bu kuralı ister; Linux'un System V ABI'sinden farklıdır).
 * Not: Asıl ELF giriş noktası gnu-efi'nin crt0'ıdır (_start); o, önce
 * relocation'ları düzeltir, sonra bizim efi_main'i çağırır.
 */
EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    struct memory_map mm;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = NULL;
    EFI_STATUS status;

    /* gnu-efi'nin global değişkenlerini (ST, BS, RT) doldurur.
     * Print() gibi yardımcılar bunlara ihtiyaç duyar. */
    InitializeLib(ImageHandle, SystemTable);

    /* Ekranı temizle. ConOut = "Console Output" protokolü (metin modu çıkışı).
     * uefi_call_wrapper, UEFI fonksiyon işaretçisini doğru ABI ile çağırır. */
    uefi_call_wrapper(SystemTable->ConOut->ClearScreen, 1, SystemTable->ConOut);

    /* Watchdog zamanlayıcısını kapat. UEFI, boot uygulamasını varsayılan
     * olarak 5 dakika sonra yeniden başlatır; sonsuz beklerken bunu istemeyiz. */
    uefi_call_wrapper(SystemTable->BootServices->SetWatchdogTimer, 4, 0, 0, 0, NULL);

    /* Hdr.Revision üst 16 bit = ana sürüm, alt 16 bit = alt sürüm (ör. 2.70 → 0x00020046). */
    Print(L"UEFI bootloader - Asama 1\r\n");
    Print(L"Firmware: %s (UEFI %d.%d)\r\n", SystemTable->FirmwareVendor,
          SystemTable->Hdr.Revision >> 16, SystemTable->Hdr.Revision & 0xFFFF);

    /* 1) Memory map */
    status = get_memory_map(&mm);
    if (EFI_ERROR(status)) {
        Print(L"HATA: GetMemoryMap basarisiz: %r\r\n", status);  /* %r = EFI_STATUS'u metne çevirir */
        goto halt;
    }
    print_memory_map(&mm);

    /* 2) GOP framebuffer */
    status = get_gop(&gop);
    if (EFI_ERROR(status)) {
        Print(L"HATA: GOP bulunamadi: %r\r\n", status);
        goto halt;
    }
    print_gop(gop);

    /* Test betiği (run.sh --test) seri port logunda bu satırı arar. */
    Print(L"\r\nAsama 1 tamamlandi\r\n");

    /* Deseni en son çiziyoruz: konsol kayarsa (scroll) ekranın üst kısmı
     * yukarı kopyalanır ve önceden çizilmiş kareler kaybolurdu. */
    draw_test_pattern(gop);

halt:
    /* Henüz yüklenecek bir kernel yok (Aşama 2): sonsuz döngüde bekle.
     * "hlt" işlemciyi bir sonraki kesmeye kadar uyutur (CPU'yu %100 yakmaz).
     * Kesme gelince uyanır, döngü sayesinde tekrar uyur. */
    for (;;) {
        __asm__ volatile ("hlt");
    }

    return EFI_SUCCESS; /* Buraya asla ulaşılmaz. */
}
