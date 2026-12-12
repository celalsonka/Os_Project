# arch.mk — x86_64 (PC, BIOS) part of the Makefile: flags, boot disk, user disk, run and test.
#
# Boot disk build/x86_64/os.img (sector = 512 bytes), rebuilt on every make:
#   0            stage1.bin   boot sector
#   1 ..         stage2.bin   STAGE2_SECTORS sectors
#   then         kernel.bin   flat binary
#   FS_LBA ..    system.fs    "system" FAT16 volume (read-only): programs + fs/system/*
# User disk user.img (project root), a FAT16 volume: created ONLY if missing; make clean does
# not delete it, so your files persist. "make reset-disk" restores it to fs/user/*.

# The build machine's own gcc/ld/objcopy already produce x86_64 code.
CROSS :=

STAGE2_SECTORS := 4
# The system volume starts at 1 MiB (the kernel must fit below)
FS_LBA     := 2048
# FAT16 needs at least 4085 clusters: 8 MiB of 512-byte clusters
SYSTEM_KIB := 8192
USER_KIB   := 16384
# The user volume is a disk of its own: it starts at sector 0
USER_LBA   := 0
USER_DISK  := user.img
IMAGE      := $(BUILD)/os.img $(USER_DISK)

# -fcf-protection=none : turn off the distribution's default endbr64 instructions
ARCH_COMMON_CFLAGS := -fcf-protection=none
# -mno-red-zone : an interrupt must not overwrite the 128 bytes below the stack pointer
ARCH_CFLAGS := -mno-red-zone

.PHONY: reset-disk

# "|" (order-only): a newer template never overwrites an existing user disk.
$(USER_DISK): | $(BUILD)/user-empty.img
	cp $(BUILD)/user-empty.img $@

reset-disk: $(BUILD)/user-empty.img
	cp $< $(USER_DISK)

# ---- Loader and boot disk ----
# The loader is told the sizes of its parts at build time.
# Kernel size in bytes rounded up to whole sectors. "=" (not ":=") so it is computed only when a
# recipe uses it, i.e. after kernel.bin exists. "$$" is a literal "$" for the shell.
KERNEL_SECTORS = $(shell echo $$(( ($$(stat -c %s $(BUILD)/kernel.bin) + 511) / 512 )))

# Builds stage1.bin and stage2.bin. "-f bin": raw machine code, no object format. They depend on
# kernel.bin because the kernel's size is baked into them with -D: a bigger kernel rebuilds them.
$(BUILD)/%.bin: boot/%.asm $(BUILD)/kernel.bin
	nasm -f bin -DSTAGE2_SECTORS=$(STAGE2_SECTORS) -DKERNEL_SECTORS=$(KERNEL_SECTORS) $< -o $@

# Assemble the boot disk: stage1 + stage2 + kernel back to back (in prerequisite order), check
# they fit below FS_LBA, pad with zeros up to FS_LBA (truncate), then append the system volume.
$(BUILD)/os.img: $(BUILD)/stage1.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin $(BUILD)/system.fs
	cat $(filter %.bin,$^) > $@
	@test $$(stat -c %s $@) -le $$(( $(FS_LBA) * 512 )) || { echo "ERROR: the kernel overlaps the system volume"; rm $@; exit 1; }
	truncate -s $$(( $(FS_LBA) * 512 )) $@
	cat $(BUILD)/system.fs >> $@

run: all
	$(ARCH_DIR)/run.sh

test-arch: all $(BUILD)/user-empty.img
	$(ARCH_DIR)/run.sh --test
