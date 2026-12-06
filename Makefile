# Makefile — Builds the disk images, runs them in QEMU and tests them.
#
# Boot disk build/os.img (sector = 512 bytes), rebuilt on every make:
#   0            stage1.bin   boot sector
#   1 ..         stage2.bin   STAGE2_SECTORS sectors
#   then         kernel.bin   flat binary
#   FS_LBA ..    system.fs    "system" FAT16 volume (read-only): programs + fs/system/*
# User disk user.img (project root), a FAT16 volume: created ONLY if missing; make clean does
# not delete it, so your files persist. "make reset-disk" restores it to fs/user/*.
# Kernel   : *.c, *.asm -> .o -> (ld + linker.ld) kernel.elf -> (objcopy) kernel.bin
# Programs : user/x.c + user/ulib.c -> (ld + user.ld) x.elf -> (objcopy) build/programs/x
# FAT volumes are made with the standard Linux tools mkfs.fat (dosfstools) and mcopy (mtools).
# .elf files are kept for GDB symbols only.
#
# Make basics used below: "target: prerequisites" followed by tab-indented shell commands (the
# recipe); a target is rebuilt when a prerequisite is newer. ":=" assigns once, "=" re-expands on
# every use. In a recipe: $@ = target, $< = first prerequisite, $^ = all prerequisites.
# "%" in a rule is a wildcard pattern (build/%.o: %.c matches build/kernel/main.o: kernel/main.c).

BUILD    := build
# The architecture folder: linker script, assembly files and architecture-specific C code.
# (A comment must not follow a value on the same line: make would keep the spaces before it.)
ARCH_DIR := arch/x86_64
STAGE2_SECTORS := 4
FS_LBA     := 2048              # The system volume starts at 1 MiB (the kernel must fit below)
SYSTEM_KIB := 8192              # FAT16 needs at least 4085 clusters: 8 MiB of 512-byte clusters
USER_KIB   := 16384
USER_DISK  := user.img

# Every source file found is part of the kernel: adding a .c file needs no Makefile change.
# The object list mirrors the source tree under build/ (kernel/main.c -> build/kernel/main.o);
# .asm objects get ".asm.o" so that x.c and x.asm could never produce the same object name.
KERNEL_C   := $(wildcard kernel/*.c kernel/lib/*.c $(ARCH_DIR)/*.c)
KERNEL_ASM := $(wildcard $(ARCH_DIR)/*.asm)
KERNEL_OBJ := $(KERNEL_C:%.c=$(BUILD)/%.o) $(KERNEL_ASM:%.asm=$(BUILD)/%.asm.o)

# Programs are listed by hand: ulib.c is in user/ too but is a library, not a program.
PROGRAMS     := hello greet counter spin crash minish edit cc
SYSTEM_FILES := $(PROGRAMS:%=$(BUILD)/programs/%) $(wildcard fs/system/*)
USER_FILES   := $(wildcard fs/user/*)

# Embedded fonts: unpacked from the console-setup-linux package into build/fonts/ (kernel/font.c).
FONT_SRC_DIR := /usr/share/consolefonts
FONTS := Lat15-Terminus16 Lat15-Terminus24x12 Lat15-Terminus32x16 Lat15-VGA16 Lat15-VGA8
FONT_FILES := $(FONTS:%=$(BUILD)/fonts/%.psf)

# Flags shared by the kernel and the programs:
# -std=c11 -O2 -g         : C11, optimised, with debug info (for GDB)
# -Wall -Wextra           : most warnings on
# -MMD -MP                : also write a .d file listing the headers each .c uses (read by -include
#                           at the end), so changing a header rebuilds the files that use it
# -nostdinc -isystem ...  : glibc headers are invisible, only gcc's freestanding headers
# -Iinclude               : the shared contracts (boot_info.h, syscall.h, exe.h)
# -ffreestanding          : no C library; the compiler assumes no standard library
# -fno-stack-protector    : stack protection needs run-time support we do not have
# -fno-asynchronous-unwind-tables : no .eh_frame tables (only C++ exceptions/backtraces need them)
# -mgeneral-regs-only     : no SSE/FPU; these registers are not saved on task switches
# -fcf-protection=none    : turn off the distribution's default endbr64 instructions
# -fno-tree-loop-distribute-patterns : do not turn the memset loop into a call to memset
COMMON_CFLAGS := -std=c11 -O2 -g -Wall -Wextra -MMD -MP \
          -nostdinc -isystem $(shell gcc -print-file-name=include) -Iinclude \
          -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables \
          -mgeneral-regs-only -fcf-protection=none -fno-tree-loop-distribute-patterns

# Kernel:
# -Ikernel/include       : arch.h, the interface between common and x86_64 code
# -Wmissing-prototypes   : warn about a non-static function with no prior declaration (header)
# -fno-pie -fno-pic : linked at a fixed address (0x100000)
# -mno-red-zone     : an interrupt must not overwrite the 128 bytes below the stack pointer
CFLAGS := $(COMMON_CFLAGS) -Ikernel/include -Wmissing-prototypes -fno-pie -fno-pic -mno-red-zone
# Programs are linked at 512 GiB; the default code model wants addresses below 2 GiB.
# With -fpie addresses are computed relative to RIP and work anywhere.
USER_CFLAGS := $(COMMON_CFLAGS) -Iuser -fpie

# Linker:
# -nostdlib -static          : no C library or start files (crt0); one self-contained image
# -z max-page-size=0x1000    : segments aligned to 4 KiB pages, fixed here instead of left to ld
# --build-id=none            : no extra note section, the flat binary starts with our code
# --no-warn-rwx-segments     : programs are one writable+executable segment on purpose
LDFLAGS := -nostdlib -static -z max-page-size=0x1000 --build-id=none --no-warn-rwx-segments

# .PHONY: these are command names, not files; they always run even if a file of that name exists.
.PHONY: all run test test-cc clean reset-disk
.PRECIOUS: $(BUILD)/user/%.elf $(BUILD)/user/%.o  # Keep intermediates (.elf: GDB symbols)

# The first target is the default: plain "make" builds the boot disk and, if missing, the user disk.
all: $(BUILD)/os.img $(USER_DISK)

# ---- Kernel ----
# Compile each source to an object file; "mkdir -p $(dir $@)" creates its folder under build/.
# "-f elf64": NASM emits an object for ld; "-g -F dwarf": debug info for GDB.
$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	gcc $(CFLAGS) -c $< -o $@

$(BUILD)/%.asm.o: %.asm
	@mkdir -p $(dir $@)
	nasm -f elf64 -g -F dwarf $< -o $@

# gzip -dc: decompress to standard output, leaving the system's .gz file untouched.
$(BUILD)/fonts/%.psf: $(FONT_SRC_DIR)/%.psf.gz
	@mkdir -p $(dir $@)
	gzip -dc $< > $@

# font.c pulls the fonts in with .incbin: they must exist first.
$(BUILD)/kernel/font.o: $(FONT_FILES)
# Target-specific variables: these -D defines are added only when compiling that one file.
$(BUILD)/kernel/font.o: CFLAGS += -DFONT_DIR='"$(BUILD)/fonts"'
$(BUILD)/kernel/fat.o: CFLAGS += -DFS_LBA=$(FS_LBA)

# Link: linker.ld places the kernel at 0x100000 with _start first. The ELF keeps the symbols;
# objcopy -O binary strips all headers and leaves the raw bytes as they will lie in memory,
# which is what the loader copies (it cannot parse ELF).
$(BUILD)/kernel.elf: $(KERNEL_OBJ) $(ARCH_DIR)/linker.ld
	ld $(LDFLAGS) -T $(ARCH_DIR)/linker.ld $(KERNEL_OBJ) -o $@

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	objcopy -O binary $< $@

# ---- User programs ----
# Same three steps as the kernel: compile, link with ulib.o (system calls, _start) using user.ld,
# then strip to a flat image. $(filter %.o,$^) passes only the objects to ld, not user.ld.
$(BUILD)/user/%.o: user/%.c
	@mkdir -p $(dir $@)
	gcc $(USER_CFLAGS) -c $< -o $@

$(BUILD)/user/%.elf: $(BUILD)/user/%.o $(BUILD)/user/ulib.o user/user.ld
	ld $(LDFLAGS) -T user/user.ld $(filter %.o,$^) -o $@

$(BUILD)/programs/%: $(BUILD)/user/%.elf
	@mkdir -p $(dir $@)
	objcopy -O binary $< $@

# ---- FAT16 volumes ----
# mkfs.fat: -F 16 FAT16, -s 1 one sector per cluster, -n label, -i fixed volume id (same
# output on every build), -C create an image file of the given size in KiB.
# MTOOLS_NO_VFAT=1: store only 8.3 names, no long-name entries (the kernel reads 8.3 names).
# make_volume is a recipe template called as $(call make_volume,file,label,KiB,files):
# $(1)..$(4) are those arguments; mcopy runs only when there are files to copy ("::" = root dir).
define make_volume
	rm -f $(1)
	mkfs.fat -F 16 -s 1 -n $(2) -i 0f5a0000 -C $(1) $(3) > /dev/null
	$(if $(4),MTOOLS_NO_VFAT=1 mcopy -i $(1) $(4) ::)
endef

$(BUILD)/system.fs: $(SYSTEM_FILES)
	$(call make_volume,$@,SYSTEM,$(SYSTEM_KIB),$(SYSTEM_FILES))

$(BUILD)/user-empty.img: $(USER_FILES)
	@mkdir -p $(dir $@)
	$(call make_volume,$@,USER,$(USER_KIB),$(USER_FILES))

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

# Header dependencies written by -MMD; "-" ignores them when missing (first build, after clean).
-include $(KERNEL_OBJ:.o=.d) $(wildcard $(BUILD)/user/*.d)

# ---- Commands ----
run: all
	./run.sh

# The compiler is tested on the build machine first (fast, precise errors), then the OS.
test-cc:
	./tests/run_cc_test.sh

test: all $(BUILD)/user-empty.img test-cc
	./run.sh --test

clean:
	rm -rf $(BUILD)
