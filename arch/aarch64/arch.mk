# arch.mk — aarch64 (Raspberry Pi 4) part of the Makefile: cross compiler, flags, images, run, test.
#
# SD card image (sector = 512 bytes), with an MBR partition table:
#   0            MBR (partition table)
#   FS_LBA ..    partition 1: "system" FAT16 volume = the Pi's boot partition. Holds kernel8.img
#                and config.txt for the firmware, and the programs + fs/system/* for our kernel
#   USER_LBA ..  partition 2: "user" FAT16 volume (writable), first content fs/user/*
#   build/aarch64/sd.img      for QEMU (machine raspi4b), which loads kernel8.img by itself
#   build/aarch64/sdcard.img  "make ARCH=aarch64 sdcard": the same + the Pi firmware files, for a
#                             real Pi 4 (you write it to a card yourself, see README.md)
# The SD image is rebuilt whenever the system volume changes, so files written to the user
# volume in QEMU last until the next rebuild. On a real card they stay.

# The cross toolchain: aarch64-linux-gnu-gcc etc. (Ubuntu packages gcc-aarch64-linux-gnu,
# binutils-aarch64-linux-gnu). Only the compiler is used, not its Linux C library.
CROSS := aarch64-linux-gnu-

FS_LBA     := 2048
SYSTEM_KIB := 16384
USER_KIB   := 16384
# Partition 2 follows partition 1 (1 KiB = 2 sectors)
USER_LBA   := $(shell echo $$(( $(FS_LBA) + $(SYSTEM_KIB) * 2 )))
# QEMU accepts only SD card images whose size is a power of two
SD_MIB     := 64
ARCH_SYSTEM_FILES := $(BUILD)/kernel8.img $(BUILD)/loader.img $(ARCH_DIR)/config.txt
# The UART chain loader (loader/) is linked at the address it copies itself to
LOADER_ADDRESS := 0x2000000
# The serial port of "make ARCH=aarch64 send" (WSL2: pass the USB adapter in with usbipd-win)
DEV ?= /dev/ttyUSB0
IMAGE      := $(BUILD)/kernel8.img $(BUILD)/loader.img $(BUILD)/sd.img

# -mbranch-protection=none : turn off the distribution's default pointer authentication / BTI
#                            instructions (the counterpart of x86's endbr64)
ARCH_COMMON_CFLAGS := -mbranch-protection=none
# -mstrict-align : no unaligned memory accesses. Until the kernel turns the MMU on, all memory is
#                  "device" memory, where an unaligned access is a fault.
ARCH_CFLAGS := -mstrict-align

# The firmware the GPU runs at power-on (closed source, decision K19): start4.elf + fixup4.dat,
# and the device tree of the Pi 4 board, which the firmware expects. Downloaded, never in git.
FIRMWARE_URL := https://raw.githubusercontent.com/raspberrypi/firmware/master/boot
FIRMWARE := $(addprefix $(BUILD)/firmware/,start4.elf fixup4.dat bcm2711-rpi-4-b.dtb)

.PHONY: sdcard send

# kernel8.img: the file name the Pi firmware looks for when booting a 64-bit kernel.
$(BUILD)/kernel8.img: $(BUILD)/kernel.bin
	cp $< $@

# The loader is a program of its own (not part of the kernel): one assembly file, linked at
# LOADER_ADDRESS, only its .text section kept (-j .text: no notes or other sections).
$(BUILD)/loader.img: $(ARCH_DIR)/loader/loader.S
	@mkdir -p $(BUILD)/loader
	$(CC) -c $< -o $(BUILD)/loader/loader.o
	$(LD) -Ttext=$(LOADER_ADDRESS) -e _start --build-id=none $(BUILD)/loader/loader.o -o $(BUILD)/loader/loader.elf
	$(OBJCOPY) -O binary -j .text $(BUILD)/loader/loader.elf $@

# make_sd_image (output, system volume): an empty image, the partition table written by sfdisk
# (type e = FAT16 with LBA addressing, 6 = FAT16), then each volume copied to its partition
# (dd: seek = target sector, conv=notrunc = keep the rest of the file).
define make_sd_image
	rm -f $(1)
	truncate -s $(SD_MIB)M $(1)
	printf 'label: dos\nstart=$(FS_LBA), size=$(SYSTEM_KIB)KiB, type=e\nstart=$(USER_LBA), size=$(USER_KIB)KiB, type=6\n' | sfdisk -q $(1)
	dd if=$(2) of=$(1) bs=512 seek=$(FS_LBA) conv=notrunc status=none
	dd if=$(BUILD)/user-empty.img of=$(1) bs=512 seek=$(USER_LBA) conv=notrunc status=none
endef

$(BUILD)/sd.img: $(BUILD)/system.fs $(BUILD)/user-empty.img
	$(call make_sd_image,$@,$<)

$(BUILD)/firmware/%:
	@mkdir -p $(dir $@)
	curl -fsSL -o $@ $(FIRMWARE_URL)/$*

# The same files as system.fs, plus the firmware. (Prerequisites are read when make reads this
# line, before the Makefile sets SYSTEM_FILES: system.fs stands in for them.)
# The firmware looks for the device tree by its long name, so that one file is copied with a
# long-name (VFAT) entry; our kernel skips long names and sees its 8.3 alias, BCM271~1.DTB.
$(BUILD)/system-pi.fs: $(BUILD)/system.fs $(FIRMWARE)
	$(call make_volume,$@,SYSTEM,$(SYSTEM_KIB),$(SYSTEM_FILES) $(filter-out %.dtb,$(FIRMWARE)),$(FS_LBA))
	mcopy -i $@ $(filter %.dtb,$(FIRMWARE)) ::

$(BUILD)/sdcard.img: $(BUILD)/system-pi.fs $(BUILD)/user-empty.img
	$(call make_sd_image,$@,$<)

sdcard: $(BUILD)/sdcard.img

# Sends the kernel to a Pi running loader.img (config.txt: kernel=loader.img)
send: $(BUILD)/kernel8.img
	$(ARCH_DIR)/loader/send-kernel.sh $< $(DEV)

run: all
	$(ARCH_DIR)/run.sh

test-arch: all
	$(ARCH_DIR)/run.sh --test
