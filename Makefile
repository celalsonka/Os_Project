# Makefile — Disk imajlarını derler; QEMU'da çalıştırır ve sınar.
#
# Açılış diski build/os.img (sektör = 512 bayt), her derlemede yeniden üretilir:
#   0            stage1.bin   boot sektörü
#   1 ..         stage2.bin   STAGE2_SECTORS sektör
#   sonrası      kernel.bin   düz binary
#   FS_LBA ..    system.fs    "sistem" bölümü (salt okunur): programlar + fs/sistem/*
# Kullanıcı diski kullanici.img (proje kökünde): YALNIZCA yoksa oluşturulur; make clean onu
# silmez, yazdığın dosyalar kalıcıdır. "make disk-sifirla" ilk haline (fs/kullanici/*) döndürür.
# Kernel  : *.c, *.asm -> .o -> (ld + linker.ld) kernel.elf -> (objcopy) kernel.bin
# Program : user/x.c + user/ulib.c -> (ld + user.ld) x.elf -> (objcopy) build/programs/x
# Bölümler tools/fsutil (ana makine aracı) ile oluşturulur. .elf'ler GDB sembolleri içindir.

BUILD    := build
ARCH_DIR := arch/x86_64
STAGE2_SECTORS := 4
FS_LBA   := 2048                # Sistem bölümü 1 MiB'tan başlar (kernel en çok ~575 KiB)
SYSTEM_BLOCKS := 2048           # 1 MiB
USER_DISK     := kullanici.img
USER_BLOCKS   := 8192           # 4 MiB
FSUTIL        := $(BUILD)/fsutil

KERNEL_C   := $(wildcard kernel/*.c kernel/lib/*.c $(ARCH_DIR)/*.c)
KERNEL_ASM := $(wildcard $(ARCH_DIR)/*.asm)
KERNEL_OBJ := $(KERNEL_C:%.c=$(BUILD)/%.o) $(KERNEL_ASM:%.asm=$(BUILD)/%.asm.o)

PROGRAMS     := merhaba selam sayac sonsuz hata kabukcuk duzenle yorumla
SYSTEM_FILES := $(PROGRAMS:%=$(BUILD)/programs/%) $(wildcard fs/sistem/*)
USER_FILES   := $(wildcard fs/kullanici/*)

# Gömülü fontlar: console-setup-linux paketinden açılıp build/fonts/'a konur (kernel/font.c).
FONT_SRC_DIR := /usr/share/consolefonts
FONTS := Lat15-Terminus16 Lat15-Terminus24x12 Lat15-Terminus32x16 Lat15-VGA16 Lat15-VGA8
FONT_FILES := $(FONTS:%=$(BUILD)/fonts/%.psf)

# -nostdinc -isystem ...  : glibc başlıkları görünmez, yalnızca gcc'nin freestanding başlıkları
# -ffreestanding          : "libc yok" ortamı; derleyici standart kütüphane varsaymaz
# -fno-stack-protector    : Yığın koruması çalışma zamanı desteği ister; bizde yok
# -mgeneral-regs-only     : SSE/FPU kullanma; görev değişiminde bu yazmaçlar kaydedilmiyor
# -fcf-protection=none    : Dağıtımın varsayılan endbr64 eklemesini kapat
COMMON_CFLAGS := -std=c11 -O2 -g -Wall -Wextra -MMD -MP \
          -nostdinc -isystem $(shell gcc -print-file-name=include) -Iinclude \
          -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables \
          -mgeneral-regs-only -fcf-protection=none

# Kernel:
# -fno-pie -fno-pic       : Sabit adrese (0x100000) bağlanır
# -mno-red-zone           : Kesme, fonksiyonun yığın altındaki 128 baytını ezmesin
# -fno-tree-loop-distribute-patterns : memset döngüsünü memset çağrısına çevirme (string.c)
CFLAGS := $(COMMON_CFLAGS) -Ikernel/include -Wmissing-prototypes \
          -fno-pie -fno-pic -mno-red-zone -fno-tree-loop-distribute-patterns
# Programlar 512 GiB'a bağlanır; varsayılan kod modeli adresin ilk 2 GiB'ta olmasını
# ister. -fpie ile adresler RIP'e göre hesaplanır ve her yerde çalışır.
USER_CFLAGS := $(COMMON_CFLAGS) -Iuser -fpie -fno-tree-loop-distribute-patterns

LDFLAGS := -nostdlib -static -z max-page-size=0x1000 --build-id=none --no-warn-rwx-segments

.PHONY: all run test clean disk-sifirla
.PRECIOUS: $(BUILD)/user/%.elf $(BUILD)/user/%.o  # Ara dosyaları silme (.elf: GDB sembolleri)

all: $(BUILD)/os.img $(USER_DISK)

# ---- Kernel ----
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
$(BUILD)/kernel/fs.o: CFLAGS += -DFS_LBA=$(FS_LBA)

$(BUILD)/kernel.elf: $(KERNEL_OBJ) $(ARCH_DIR)/linker.ld
	ld $(LDFLAGS) -T $(ARCH_DIR)/linker.ld $(KERNEL_OBJ) -o $@

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	objcopy -O binary $< $@

# ---- Kullanıcı programları ve dosya sistemi ----
$(BUILD)/user/%.o: user/%.c
	@mkdir -p $(dir $@)
	gcc $(USER_CFLAGS) -c $< -o $@

$(BUILD)/user/%.elf: $(BUILD)/user/%.o $(BUILD)/user/ulib.o user/user.ld
	ld $(LDFLAGS) -T user/user.ld $(filter %.o,$^) -o $@

$(BUILD)/programs/%: $(BUILD)/user/%.elf
	@mkdir -p $(dir $@)
	objcopy -O binary $< $@

# Ana makine aracı: sistemin gcc'si ve libc'si ile derlenir, işletim sistemine girmez.
$(FSUTIL): tools/fsutil.c include/fs_format.h
	@mkdir -p $(dir $@)
	gcc -std=c11 -O2 -Wall -Wextra -Iinclude $< -o $@

$(BUILD)/system.fs: $(FSUTIL) $(SYSTEM_FILES)
	$(FSUTIL) olustur $@ $(SYSTEM_BLOCKS) $(SYSTEM_FILES)

$(BUILD)/user-empty.img: $(FSUTIL) $(USER_FILES)
	$(FSUTIL) olustur $@ $(USER_BLOCKS) $(USER_FILES)

# "|" (yalnızca sıra bağımlılığı): şablon değişse de var olan kullanıcı diskine dokunulmaz.
$(USER_DISK): | $(BUILD)/user-empty.img
	cp $(BUILD)/user-empty.img $@

disk-sifirla: $(BUILD)/user-empty.img
	cp $< $(USER_DISK)

# ---- Yükleyici ve disk imajı ----
# Yükleyiciye parça boyutları derleme anında verilir.
KERNEL_SECTORS = $(shell echo $$(( ($$(stat -c %s $(BUILD)/kernel.bin) + 511) / 512 )))

$(BUILD)/%.bin: boot/%.asm $(BUILD)/kernel.bin
	nasm -f bin -DSTAGE2_SECTORS=$(STAGE2_SECTORS) -DKERNEL_SECTORS=$(KERNEL_SECTORS) $< -o $@

# İmaj 1 MiB'ın katına tamamlanır: q35 makinesinde SeaBIOS çok küçük diski okuyamıyor.
$(BUILD)/os.img: $(BUILD)/stage1.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin $(BUILD)/system.fs
	cat $(filter %.bin,$^) > $@
	@test $$(stat -c %s $@) -le $$(( $(FS_LBA) * 512 )) || { echo "HATA: kernel sistem bölümüne taşıyor"; rm $@; exit 1; }
	truncate -s $$(( $(FS_LBA) * 512 )) $@
	cat $(BUILD)/system.fs >> $@

-include $(KERNEL_OBJ:.o=.d) $(wildcard $(BUILD)/user/*.d)

run: all
	./run.sh

test: all $(BUILD)/user-empty.img
	./run.sh --test

clean:
	rm -rf $(BUILD)
