# Makefile — gnu-efi ile BOOTX64.EFI (bootloader) üretir ve QEMU+OVMF'de çalıştırır.
#
# Derleme zinciri:  main.c --gcc--> bootx64.o --ld--> bootx64.so (ELF)
#                   --objcopy--> bootx64.efi (PE32+, UEFI'nin anladığı format)

ARCH        := x86_64
BOOT_DIR    := boot/uefi
BUILD_DIR   := build
ESP_DIR     := $(BUILD_DIR)/esp
# UEFI'nin çıkarılabilir medya için varsayılan önyükleme yolu (x86_64)
EFI_TARGET  := $(ESP_DIR)/EFI/BOOT/BOOTX64.EFI

# gnu-efi dosyalarının yolları (Ubuntu paketi)
EFI_INC     := /usr/include/efi
EFI_LIB     := /usr/lib
EFI_CRT0    := $(EFI_LIB)/crt0-efi-$(ARCH).o     # Gerçek giriş noktası (_start)
EFI_LDS     := $(EFI_LIB)/elf_$(ARCH)_efi.lds    # Bölüm yerleşimini tanımlayan linker script

CC          := gcc
LD          := ld
OBJCOPY     := objcopy

# -ffreestanding        : Hosted libc ortamı varsayma
# -fpic                 : Konumdan bağımsız kod; firmware bizi herhangi bir adrese yükleyebilir
# -fshort-wchar         : wchar_t 2 bayt olsun (UEFI CHAR16 = UTF-16)
# -mno-red-zone         : Kesmeler yığının "red zone"unu bozabilir; firmware/kernel kodunda kapalı olmalı
# -fno-stack-protector  : __stack_chk_fail gibi libc sembollerine ihtiyaç duyma
# -maccumulate-outgoing-args : uefi_call_wrapper / MS ABI çağrıları için gerekli yığın düzeni
CFLAGS      := -I$(EFI_INC) -I$(EFI_INC)/$(ARCH) \
               -std=c11 -O2 -Wall -Wextra \
               -ffreestanding -fpic -fshort-wchar -mno-red-zone \
               -fno-stack-protector -fno-stack-check -fno-strict-aliasing \
               -maccumulate-outgoing-args -DEFI_FUNCTION_WRAPPER

# -shared -Bsymbolic : Paylaşımlı nesne üret; relocation'ları crt0 çalışma anında düzeltir
# -nostdlib          : Sistem libc'sini bağlama
LDFLAGS     := -nostdlib -znocombreloc -shared -Bsymbolic \
               -T $(EFI_LDS) -L $(EFI_LIB)
LIBS        := -lgnuefi -lefi

# objcopy: ELF'ten yalnızca gereken bölümleri alıp PE32+ EFI uygulamasına çevir.
# -O pei-x86-64   = yalnızca ÇIKTI formatı PE32+ (girdi ELF otomatik tanınır).
#   Not: eski örneklerdeki "--target efi-app-x86_64" hem girdi hem çıktıyı
#   ayarlar ve binutils 2.46'da bu hedef adı yok; o yüzden kullanmıyoruz.
# --subsystem=10  = EFI_APPLICATION
OBJCOPY_FLAGS := -j .text -j .sdata -j .data -j .rodata -j .dynamic -j .dynsym \
                 -j .rel -j .rela -j .rel.* -j .rela.* -j .reloc \
                 -O pei-$(subst _,-,$(ARCH)) --subsystem=10

.PHONY: all run test clean

all: $(EFI_TARGET)

$(BUILD_DIR)/bootx64.o: $(BOOT_DIR)/main.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/bootx64.so: $(BUILD_DIR)/bootx64.o
	$(LD) $(LDFLAGS) $(EFI_CRT0) $< -o $@ $(LIBS)

$(BUILD_DIR)/bootx64.efi: $(BUILD_DIR)/bootx64.so
	$(OBJCOPY) $(OBJCOPY_FLAGS) $< $@

# ESP (EFI System Partition) dizin yapısını oluştur; QEMU bunu sanal FAT disk olarak sunar.
$(EFI_TARGET): $(BUILD_DIR)/bootx64.efi
	@mkdir -p $(dir $@)
	cp $< $@

run: all
	./run.sh

test: all
	./run.sh --test

clean:
	rm -rf $(BUILD_DIR)
