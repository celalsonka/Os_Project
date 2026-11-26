# Makefile — Disk imajını (build/os.img) derler; QEMU'da çalıştırır ve sınar.
#
# İmaj düzeni (dosya sistemi yok, parçalar art arda):
#   sektör 0   stage1.bin  boot sektörü (512 bayt)
#   sektör 1-  stage2.bin  STAGE2_SECTORS sektör
#   sonrası    kernel.bin  düz binary, KERNEL_SECTORS sektör
# Kernel: *.c, *.asm -> .o -> (ld + linker.ld) kernel.elf -> (objcopy) kernel.bin
# kernel.elf yalnızca GDB'nin sembolleri için saklanır.

BUILD    := build
ARCH_DIR := arch/x86_64
STAGE2_SECTORS := 4

KERNEL_C   := $(wildcard kernel/*.c kernel/lib/*.c $(ARCH_DIR)/*.c)
KERNEL_ASM := $(wildcard $(ARCH_DIR)/*.asm)
KERNEL_OBJ := $(KERNEL_C:%.c=$(BUILD)/%.o) $(KERNEL_ASM:%.asm=$(BUILD)/%.asm.o)

# Gömülü fontlar: console-setup-linux paketinden açılıp build/fonts/'a konur (kernel/font.c).
FONT_SRC_DIR := /usr/share/consolefonts
FONTS := Lat15-Terminus16 Lat15-Terminus24x12 Lat15-Terminus32x16 Lat15-VGA16 Lat15-VGA8
FONT_FILES := $(FONTS:%=$(BUILD)/fonts/%.psf)

# -nostdinc -isystem ...  : glibc başlıkları görünmez, yalnızca gcc'nin freestanding başlıkları
# -ffreestanding          : "libc yok" ortamı; derleyici standart kütüphane varsaymaz
# -fno-pie -fno-pic       : Kernel sabit adrese (0x100000) bağlanır
# -fno-stack-protector    : Yığın koruması çalışma zamanı desteği ister; bizde yok
# -mno-red-zone           : İleride kesmeler fonksiyonun yığın altındaki 128 baytını ezmesin
# -mgeneral-regs-only     : SSE/FPU kullanma; kesmede bu yazmaçları kaydetmek gerekmesin
# -fcf-protection=none    : Dağıtımın varsayılan endbr64 eklemesini kapat
# -fno-tree-loop-distribute-patterns : memset döngüsünü memset çağrısına çevirme (string.c)
CFLAGS := -std=c11 -O2 -g -Wall -Wextra -Wmissing-prototypes -MMD -MP \
          -nostdinc -isystem $(shell gcc -print-file-name=include) \
          -Iinclude -Ikernel/include \
          -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
          -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns \
          -mno-red-zone -mgeneral-regs-only -fcf-protection=none

.PHONY: all run test clean

all: $(BUILD)/os.img

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	gcc $(CFLAGS) -c $< -o $@

$(BUILD)/%.asm.o: %.asm
	@mkdir -p $(dir $@)
	nasm -f elf64 -g -F dwarf $< -o $@

$(BUILD)/fonts/%.psf: $(FONT_SRC_DIR)/%.psf.gz
	@mkdir -p $(dir $@)
	gzip -dc $< > $@

# font.c fontları .incbin ile içeri alır: fontlar ondan önce hazır olmalı.
$(BUILD)/kernel/font.o: $(FONT_FILES)
$(BUILD)/kernel/font.o: CFLAGS += -DFONT_DIR='"$(BUILD)/fonts"'

# --no-warn-rwx-segments: kernel şimdilik tek bir okunur+yazılır+çalıştırılır bölge;
# sayfa bazında izinler kernel kendi sayfa tablolarını kurunca gelecek.
$(BUILD)/kernel.elf: $(KERNEL_OBJ) $(ARCH_DIR)/linker.ld
	ld -nostdlib -static -T $(ARCH_DIR)/linker.ld -z max-page-size=0x1000 \
	   --build-id=none --no-warn-rwx-segments $(KERNEL_OBJ) -o $@

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	objcopy -O binary $< $@

# Yükleyiciye parça boyutları derleme anında verilir (diskte dosya sistemi yok).
KERNEL_SECTORS = $(shell echo $$(( ($$(stat -c %s $(BUILD)/kernel.bin) + 511) / 512 )))

$(BUILD)/%.bin: boot/%.asm $(BUILD)/kernel.bin
	nasm -f bin -DSTAGE2_SECTORS=$(STAGE2_SECTORS) -DKERNEL_SECTORS=$(KERNEL_SECTORS) $< -o $@

# İmaj 1 MiB'ın katına tamamlanır: q35 makinesinde SeaBIOS çok küçük diski okuyamıyor.
$(BUILD)/os.img: $(BUILD)/stage1.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin
	cat $^ > $@
	truncate -s %1M $@

-include $(KERNEL_OBJ:.o=.d)

run: all
	./run.sh

test: all
	./run.sh --test

clean:
	rm -rf $(BUILD)
