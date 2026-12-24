# Makefile — Builds the OS for one architecture, runs it in QEMU and tests it.
#
#   make                  x86_64 (PC, BIOS): build/x86_64/os.img + the user disk user.img
#   make ARCH=aarch64     Raspberry Pi 4:    build/aarch64/sd.img (SD card image) + kernel8.img
#   make run              runs ARCH in a QEMU window          make test   tests BOTH architectures
#
# This file holds what both architectures share: the kernel (kernel/ + arch/$(ARCH)/), the user
# programs and the FAT16 volumes. arch/$(ARCH)/arch.mk adds the rest: compiler flags, the boot
# image and the run/test scripts.
# Kernel   : *.c, *.asm (NASM, x86) or *.S (GNU as, aarch64) -> .o -> (ld + linker.ld) kernel.elf
#            -> (objcopy) flat binary
# Programs : user/x.c + user/ulib.c -> (ld + user.ld) x.elf -> (objcopy) build/<arch>/programs/x
# FAT volumes are made with the standard Linux tools mkfs.fat (dosfstools) and mcopy (mtools).
# .elf files are kept for GDB symbols only.
#
# Make basics used below: "target: prerequisites" followed by tab-indented shell commands (the
# recipe); a target is rebuilt when a prerequisite is newer. ":=" assigns once, "=" re-expands on
# every use, "?=" assigns only if the variable is not set yet (so "make ARCH=aarch64" wins).
# In a recipe: $@ = target, $< = first prerequisite, $^ = all prerequisites.
# "%" in a rule is a wildcard pattern (build/%.o: %.c matches build/kernel/main.o: kernel/main.c).
# (A comment must not follow a value on the same line: make would keep the spaces before it.)

ARCH ?= x86_64
# Each architecture builds into its own folder, so switching ARCH never mixes object files.
BUILD    := build/$(ARCH)
# The architecture folder: linker script, assembly files and architecture-specific C code.
ARCH_DIR := arch/$(ARCH)

# Sets CROSS, ARCH_COMMON_CFLAGS, ARCH_CFLAGS, FS_LBA, SYSTEM_KIB, USER_KIB, USER_LBA,
# ARCH_SYSTEM_FILES, IMAGE and the architecture's own rules.
include $(ARCH_DIR)/arch.mk

# The tools: the build machine's own for x86_64, a cross toolchain (CROSS = aarch64-linux-gnu-)
# for aarch64. A cross compiler runs on this PC but produces code for another CPU.
CC      := $(CROSS)gcc
LD      := $(CROSS)ld
OBJCOPY := $(CROSS)objcopy

# Every source file found is part of the kernel: adding a .c file needs no Makefile change.
# The object list mirrors the source tree under build/ (kernel/main.c -> build/x86_64/kernel/main.o);
# .asm and .S objects get ".asm.o"/".S.o" so that x.c and x.asm could never produce the same name.
KERNEL_C   := $(wildcard kernel/*.c kernel/lib/*.c $(ARCH_DIR)/*.c)
KERNEL_ASM := $(wildcard $(ARCH_DIR)/*.asm)
KERNEL_S   := $(wildcard $(ARCH_DIR)/*.S)
KERNEL_OBJ := $(KERNEL_C:%.c=$(BUILD)/%.o) $(KERNEL_ASM:%.asm=$(BUILD)/%.asm.o) \
              $(KERNEL_S:%.S=$(BUILD)/%.S.o)

# Programs are listed by hand: ulib.c is in user/ too but is a library, not a program.
PROGRAMS     := hello greet counter spin crash minish edit cc colors bigprog doom word
DOOM_WAD     := user/doom/doom1.wad
SYSTEM_FILES := $(PROGRAMS:%=$(BUILD)/programs/%) $(wildcard fs/system/*) $(ARCH_SYSTEM_FILES) \
                $(DOOM_WAD)
USER_FILES   := $(wildcard fs/user/*)

# Embedded fonts: unpacked from the console-setup-linux package into build/<arch>/fonts/ (kernel/font.c).
FONT_SRC_DIR := /usr/share/consolefonts
FONTS := Lat15-Terminus16 Lat15-Terminus24x12 Lat15-Terminus32x16 Lat15-VGA16 Lat15-VGA8
FONT_FILES := $(FONTS:%=$(BUILD)/fonts/%.psf)
# The word processor's fonts: five sizes (user/word/font.c)
WORD_FONT_FILES := $(foreach size,16 20x10 24x12 28x14 32x16,$(BUILD)/fonts/Lat15-Terminus$(size).psf)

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
# -mgeneral-regs-only     : no SSE/FPU (x86) or FP/SIMD (aarch64) registers; they are not saved
#                           on task switches
# -fno-tree-loop-distribute-patterns : do not turn the memset loop into a call to memset
COMMON_CFLAGS := -std=c11 -O2 -g -Wall -Wextra -MMD -MP \
          -nostdinc -isystem $(shell $(CC) -print-file-name=include) -Iinclude \
          -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables \
          -mgeneral-regs-only -fno-tree-loop-distribute-patterns $(ARCH_COMMON_CFLAGS)

# Kernel:
# -Ikernel/include       : arch.h, the interface between common and architecture code
# -Wmissing-prototypes   : warn about a non-static function with no prior declaration (header)
# -fno-pie -fno-pic      : linked at a fixed address (linker.ld)
CFLAGS := $(COMMON_CFLAGS) -Ikernel/include -Wmissing-prototypes -fno-pie -fno-pic $(ARCH_CFLAGS)
# Programs are linked at 512 GiB. With -fpie addresses are computed relative to the program
# counter (RIP / PC), so the code works at any address, also far above the first 2 GiB.
USER_CFLAGS := $(COMMON_CFLAGS) -Iuser -fpie

# Linker:
# -nostdlib -static          : no C library or start files (crt0); one self-contained image
# -z max-page-size=0x1000    : segments aligned to 4 KiB pages, fixed here instead of left to ld
# --build-id=none            : no extra note section, the flat binary starts with our code
# --no-warn-rwx-segments     : programs are one writable+executable segment on purpose
LDFLAGS := -nostdlib -static -z max-page-size=0x1000 --build-id=none --no-warn-rwx-segments

# .PHONY: these are command names, not files; they always run even if a file of that name exists.
.PHONY: all run test test-arch test-cc clean
.PRECIOUS: $(BUILD)/user/%.elf $(BUILD)/user/%.o  # Keep intermediates (.elf: GDB symbols)

# Plain "make" builds the architecture's boot image. (Without .DEFAULT_GOAL the first rule of
# arch.mk, included above, would be the default.)
.DEFAULT_GOAL := all
all: $(IMAGE)

# ---- Kernel ----
# Compile each source to an object file; "mkdir -p $(dir $@)" creates its folder under build/.
# NASM: "-f elf64" emits an object for ld; "-g -F dwarf": debug info for GDB.
# .S files are assembly too, but go through gcc (and its C preprocessor: #define, #include).
$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.asm.o: %.asm
	@mkdir -p $(dir $@)
	nasm -f elf64 -g -F dwarf $< -o $@

$(BUILD)/%.S.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# gzip -dc: decompress to standard output, leaving the system's .gz file untouched.
$(BUILD)/fonts/%.psf: $(FONT_SRC_DIR)/%.psf.gz
	@mkdir -p $(dir $@)
	gzip -dc $< > $@

# font.c pulls the fonts in with .incbin: they must exist first.
$(BUILD)/kernel/font.o: $(FONT_FILES)
# Target-specific variables: these -D defines are added only when compiling that one file.
$(BUILD)/kernel/font.o: CFLAGS += -DFONT_DIR='"$(BUILD)/fonts"'
$(BUILD)/kernel/fat.o: CFLAGS += -DFS_LBA=$(FS_LBA)

# Link: linker.ld places the kernel at its load address with _start first. The ELF keeps the
# symbols; objcopy -O binary strips all headers and leaves the raw bytes as they will lie in
# memory, which is what the loader (Stage 1 / the Pi firmware) copies: neither parses ELF.
$(BUILD)/kernel.elf: $(KERNEL_OBJ) $(ARCH_DIR)/linker.ld
	$(LD) $(LDFLAGS) -T $(ARCH_DIR)/linker.ld $(KERNEL_OBJ) -o $@

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	$(OBJCOPY) -O binary $< $@

# ---- User programs ----
# Same three steps as the kernel: compile, link with ulib.o (system calls, _start) using user.ld,
# then strip to a flat image. $(filter %.o,$^) passes only the objects to ld, not user.ld.
$(BUILD)/user/%.o: user/%.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

# _start (in ulib.c) must begin right after the 16-byte header (exe.h). gcc may align functions
# to more than that (aarch64: 32 bytes), which would put padding in between.
$(BUILD)/user/ulib.o: USER_CFLAGS += -falign-functions=4

$(BUILD)/user/%.elf: $(BUILD)/user/%.o $(BUILD)/user/ulib.o user/user.ld
	$(LD) $(LDFLAGS) -T user/user.ld $(filter %.o,$^) -o $@

# ---- The word processor ----
# user/word/*.c, plus the kernel's UTF-8 code compiled a second time as program code (-fpie).
WORD_OBJ := $(patsubst %.c,$(BUILD)/%.o,$(wildcard user/word/*.c)) $(BUILD)/user/word/utf8.o
$(BUILD)/user/word/utf8.o: kernel/lib/utf8.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Ikernel/include -c $< -o $@

$(BUILD)/user/word/font.o: $(WORD_FONT_FILES)
$(BUILD)/user/word/font.o: USER_CFLAGS += -DFONT_DIR='"$(BUILD)/fonts"'

$(BUILD)/user/word.elf: $(WORD_OBJ) $(BUILD)/user/ulib.o user/user.ld
	$(LD) $(LDFLAGS) -T user/user.ld $(filter %.o,$^) -o $@

# ---- DOOM ----
# DOOM (user/doom: the doomgeneric version of id Software's source, GPL) is a program made of
# many files, with its own small C library and platform code in user/doom/port (ours).
# -std=gnu99: DOOM's C dialect. Its own files are old C whose warnings are not ours to fix
# (-w); port/ keeps all warnings. 320x200 is DOOM's native screen; the kernel enlarges it.
DOOM_C   := $(wildcard user/doom/*.c user/doom/port/*.c)
DOOM_OBJ := $(DOOM_C:%.c=$(BUILD)/%.o)
$(DOOM_OBJ): USER_CFLAGS += -std=gnu99 -Iuser/doom -Iuser/doom/port/include \
                            -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200
$(filter-out $(BUILD)/user/doom/port/%,$(DOOM_OBJ)): USER_CFLAGS += -w

$(BUILD)/user/doom.elf: $(DOOM_OBJ) $(BUILD)/user/ulib.o user/user.ld
	$(LD) $(LDFLAGS) -T user/user.ld $(filter %.o,$^) -o $@

# The game data of the shareware DOOM 1.9 (free to share unchanged; not in git; DOOM_WAD is set
# above, next to PROGRAMS). Downloaded once (4 MiB) and checked against its MD5 checksum.
DOOM_WAD_URL := https://cdn.jsdelivr.net/gh/Akbar30Bill/DOOM_wads@master/doom1.wad
DOOM_WAD_MD5 := f0cefca49926d00903cf57551d901abe
$(DOOM_WAD):
	curl -fsSL -o $@.part $(DOOM_WAD_URL)
	echo "$(DOOM_WAD_MD5)  $@.part" | md5sum -c --quiet
	mv $@.part $@

$(BUILD)/programs/%: $(BUILD)/user/%.elf
	@mkdir -p $(dir $@)
	$(OBJCOPY) -O binary $< $@

# ---- FAT16 volumes ----
# mkfs.fat: -F 16 FAT16, -s 1 one sector per cluster, -n label, -i fixed volume id (same
# output on every build), -h sectors before the volume on its disk ("hidden sectors"; our
# kernel ignores it, other readers such as the Pi firmware may not), -C create an image file
# of the given size in KiB.
# MTOOLS_NO_VFAT=1: store only 8.3 names, no long-name entries (the kernel reads 8.3 names).
# make_volume is a recipe template called as $(call make_volume,file,label,KiB,files,hidden):
# $(1)..$(5) are those arguments; mcopy runs only when there are files to copy ("::" = root dir).
define make_volume
	rm -f $(1)
	mkfs.fat -F 16 -s 1 -n $(2) -i 0f5a0000 -h $(5) -C $(1) $(3) > /dev/null
	$(if $(4),MTOOLS_NO_VFAT=1 mcopy -i $(1) $(4) ::)
endef

$(BUILD)/system.fs: $(SYSTEM_FILES)
	$(call make_volume,$@,SYSTEM,$(SYSTEM_KIB),$(SYSTEM_FILES),$(FS_LBA))

$(BUILD)/user-empty.img: $(USER_FILES)
	@mkdir -p $(dir $@)
	$(call make_volume,$@,USER,$(USER_KIB),$(USER_FILES),$(USER_LBA))

# Header dependencies written by -MMD; "-" ignores them when missing (first build, after clean).
-include $(KERNEL_OBJ:.o=.d) $(wildcard $(BUILD)/user/*.d) $(DOOM_OBJ:.o=.d) \
         $(WORD_OBJ:.o=.d)

# ---- Commands ----
# "make test" tests both architectures one after the other: a change in the shared kernel
# code must not break either of them. $(MAKE) runs make again with another ARCH.
test: test-cc
	$(MAKE) ARCH=x86_64 test-arch
	$(MAKE) ARCH=aarch64 test-arch

# The compiler is tested on the build machine first (fast, precise errors), then the OS.
test-cc:
	./tests/run_cc_test.sh

clean:
	rm -rf build
