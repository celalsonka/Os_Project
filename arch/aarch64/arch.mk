# arch.mk — aarch64 (Raspberry Pi 4) part of the Makefile: cross compiler, flags, images, run, test.
#
# QEMU (machine raspi4b) loads kernel8.img itself, like the Pi firmware does.

# The cross toolchain: aarch64-linux-gnu-gcc etc. (Ubuntu packages gcc-aarch64-linux-gnu,
# binutils-aarch64-linux-gnu). Only the compiler is used, not its Linux C library.
CROSS := aarch64-linux-gnu-

FS_LBA     := 2048
SYSTEM_KIB := 16384
USER_KIB   := 16384
IMAGE      := $(BUILD)/kernel8.img

# -mbranch-protection=none : turn off the distribution's default pointer authentication / BTI
#                            instructions (the counterpart of x86's endbr64)
ARCH_COMMON_CFLAGS := -mbranch-protection=none
# -mstrict-align : no unaligned memory accesses. Until the kernel turns the MMU on, all memory is
#                  "device" memory, where an unaligned access is a fault.
ARCH_CFLAGS := -mstrict-align

# kernel8.img: the file name the Pi firmware looks for when booting a 64-bit kernel.
$(BUILD)/kernel8.img: $(BUILD)/kernel.bin
	cp $< $@

run: all
	$(ARCH_DIR)/run.sh

test-arch: all
	$(ARCH_DIR)/run.sh --test
