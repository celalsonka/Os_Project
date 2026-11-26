# Makefile — Disk imajını (build/os.img) derler ve QEMU'da çalıştırır.
#
# İmaj düzeni (dosya sistemi yok, parçalar art arda):
#   sektör 0            : stage1.bin  (boot sektörü, 512 bayt)
#   sektör 1 ..         : stage2.bin  (STAGE2_SECTORS sektör, sabit)
#   sonrası             : kernel.bin  (düz binary, KERNEL_SECTORS sektör)
#
# Kernel zinciri : *.c --gcc--> .o, *.asm --nasm--> .o --ld + linker.ld--> kernel.elf
#                  kernel.elf --objcopy -O binary--> kernel.bin
# Mimariye özel ayarlar arch/<mimari>/config.mk dosyasındadır.

ARCH        ?= x86_64
ifeq ($(wildcard arch/$(ARCH)/config.mk),)
$(error ARCH=$(ARCH) henuz desteklenmiyor (arch/$(ARCH)/config.mk yok))
endif
include arch/$(ARCH)/config.mk

BUILD_DIR   := build/$(ARCH)
IMAGE       := $(BUILD_DIR)/os.img
KERNEL_ELF  := $(BUILD_DIR)/kernel.elf
KERNEL_BIN  := $(BUILD_DIR)/kernel.bin

CC          := gcc
LD          := ld
OBJCOPY     := objcopy

# Stage 2 için ayrılan sektör sayısı. Stage 2 sığmazsa NASM "TIMES value is negative"
# der; o zaman bunu artır (0x7E00'dan itibaren en çok 8 sektör = 4 KiB, 0x8DFF'e kadar).
STAGE2_SECTORS := 4

# ======================= Kernel (freestanding) =======================

# Ortak kernel kodu (kernel/, kernel/lib/) + seçilen mimarinin kodu (arch/<mimari>/)
KERNEL_SRC_C   := $(wildcard kernel/*.c kernel/lib/*.c arch/$(ARCH)/*.c)
KERNEL_SRC_ASM := $(wildcard arch/$(ARCH)/*.asm)
KERNEL_OBJ     := $(patsubst %.c,$(BUILD_DIR)/kernel/%.o,$(KERNEL_SRC_C)) \
                  $(patsubst %.asm,$(BUILD_DIR)/kernel/%.asm.o,$(KERNEL_SRC_ASM))
KERNEL_LDS     := arch/$(ARCH)/linker.ld

# gcc'nin kendi başlık klasörü: stdint.h, stddef.h, stdarg.h, stdbool.h gibi
# libc'ye ihtiyaç duymayan "freestanding" başlıklar burada.
GCC_INCLUDE    := $(shell $(CC) -print-file-name=include)

# -nostdinc -isystem $(GCC_INCLUDE) : Sistem başlıklarını (/usr/include = glibc) ARAMA,
#                          yalnızca gcc'nin freestanding başlıklarını kullan. Böylece
#                          kernel'e yanlışlıkla glibc girmesi derleme hatası olur.
# -Ikernel/include       : Kernel'in kendi başlıkları (string.h, kprintf.h, arch.h ...)
# -fno-pie -fno-pic      : Kernel sabit adrese bağlanır; Ubuntu gcc'si varsayılan PIE üretir
# -fno-asynchronous-unwind-tables : C++ istisnası/backtrace tabloları (.eh_frame) gereksiz
# -fno-tree-loop-distribute-patterns : Döngüleri memset/memcpy çağrısına çevirme (bkz. kernel/lib/string.c)
# -Wmissing-prototypes   : Başlıkta bildirilmemiş global fonksiyon = uyarı (static unutulmasın)
# -g                     : GDB için debug bilgisi (dosyada kalır, belleğe yüklenmez)
KERNEL_CFLAGS := -nostdinc -isystem $(GCC_INCLUDE) -Iinclude -Ikernel/include \
                 -std=c11 -O2 -g -Wall -Wextra -Wmissing-prototypes -Wstrict-prototypes \
                 -MMD -MP \
                 -ffreestanding -fno-pie -fno-pic -fno-stack-protector -fno-stack-check \
                 -fno-asynchronous-unwind-tables -fno-unwind-tables \
                 -fno-tree-loop-distribute-patterns \
                 $(KERNEL_ARCH_CFLAGS)

# Kernel'e gömülen konsol fontu (PSF1/PSF2). Sistemin console-setup-linux paketinden
# alınır, depoya kopyalanmaz. Lat15-Terminus16: 8x16, Türkçe harfler + kutu çizimi var.
# Terminus Font: SIL Open Font License 1.1, (c) Dimitar Toshkov Zhekov.
FONT_SRC       ?= /usr/share/consolefonts/Lat15-Terminus16.psf.gz
FONT_PSF       := $(BUILD_DIR)/font.psf
FONT_OBJ       := $(BUILD_DIR)/kernel/kernel/font_data.o

# -static -nostdlib        : Tek parça, hiçbir kütüphaneye bağlı olmayan ELF
# -z max-page-size=0x1000  : Segment hizası 4 KiB (varsayılan 2 MiB değil)
# --build-id=none          : Gereksiz .note bölümü üretme
KERNEL_LDFLAGS := -nostdlib -static -T $(KERNEL_LDS) -z max-page-size=0x1000 --build-id=none

# ======================= Kurallar =======================

.PHONY: all run test clean FORCE

all: $(IMAGE)

# --- Kernel ---
$(BUILD_DIR)/kernel/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/kernel/%.asm.o: %.asm
	@mkdir -p $(dir $@)
	$(KERNEL_AS) $(KERNEL_ASFLAGS) $< -o $@

# Font: .gz'yi aç. FONT_SRC değişince yeniden açılsın diye kullanılan yol
# bir damga dosyasına yazılır (yalnızca değer değişirse dosya güncellenir).
$(BUILD_DIR)/font.src: FORCE
	@mkdir -p $(dir $@)
	@echo '$(FONT_SRC)' | cmp -s - $@ || echo '$(FONT_SRC)' > $@

$(FONT_PSF): $(FONT_SRC) $(BUILD_DIR)/font.src
	gzip -dc $< > $@

# font_data.c dosyayı .incbin ile içeri alır: font değişince yeniden derlenmeli.
$(FONT_OBJ): $(FONT_PSF)
$(FONT_OBJ): KERNEL_CFLAGS += -DFONT_FILE='"$(FONT_PSF)"'

$(KERNEL_ELF): $(KERNEL_OBJ) $(KERNEL_LDS)
	$(LD) $(KERNEL_LDFLAGS) $(KERNEL_OBJ) -o $@

# ELF'ten düz binary: bootloader bunu olduğu gibi 0x100000'a kopyalar.
$(KERNEL_BIN): $(KERNEL_ELF)
	$(OBJCOPY) -O binary $< $@

# --- Bootloader ve disk imajı ---
# Stage 1 ve 2'ye kernel boyutu (sektör olarak) -D ile verilir; bu yüzden kernel.bin'e bağlıdır.
KERNEL_SECTORS = $(shell echo $$(( ($$(stat -c %s $(KERNEL_BIN)) + 511) / 512 )))
NASM_BOOT      = nasm -f bin -DSTAGE2_SECTORS=$(STAGE2_SECTORS) -DKERNEL_SECTORS=$(KERNEL_SECTORS)

$(BUILD_DIR)/stage1.bin: boot/stage1.asm $(KERNEL_BIN)
	$(NASM_BOOT) $< -o $@

$(BUILD_DIR)/stage2.bin: boot/stage2.asm $(KERNEL_BIN)
	$(NASM_BOOT) $< -o $@

# Imaj en az 1 MiB olur (1 MiB'ın katına tamamlanır): QEMU q35 makinesinde SeaBIOS,
# ~256-512 KiB'tan küçük disklerde "Boot failed: could not read the boot disk" der.
$(IMAGE): $(BUILD_DIR)/stage1.bin $(BUILD_DIR)/stage2.bin $(KERNEL_BIN)
	cat $^ > $@
	truncate -s %1M $@

# -MMD ile üretilen başlık bağımlılıkları (.h değişince ilgili .c yeniden derlenir)
-include $(KERNEL_OBJ:.o=.d)

run: all
	./run.sh

test: all
	./run.sh --test

clean:
	rm -rf build
