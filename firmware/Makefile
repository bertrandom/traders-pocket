# Traders firmware for the Pocket SoC (RV32IMAC + Zba/Zbb/Zbs, bare metal).
#
#   make            ../build/traders_fw.bin (data slot 0) and the ELF
#   make sim        ../build/traders_fw_sim.bin: for the Verilator testbench
#                   (POCKET_SIM: progress on the debug port, sim_keys.h)
#   make sim-buttons  the same without scripted keys (the testbench's --keys)
#
# The game code is traders-decomp's (../decomp, the submodule, once lifted;
# otherwise ../../traders-decomp; the top Makefile passes DECOMP): the
# lifted T.EXE, FXDRIVER.EXE and SHOWFILM.EXE (src/recomp/gen, gen_fx, gen_sf: run its tools/lift_traders.py
# and tools/lift_showfilm.py first), pcrecomp's
# DOS (src/recomp) and the Traders host's machine (src/host: dos_host.c,
# vga.c, crt_native.c). This directory has the Pocket front end (pocket.c,
# pocket_audio.c), what replaces SDL and floating point (pocket_timer.c), and
# the little C library (libc/).
#
# Needs clang with the RISC-V target (Homebrew llvm) and ld.lld (Homebrew lld).
DECOMP ?= $(if $(wildcard ../decomp/src/recomp/gen/recomp_dispatch.c),../decomp,../../traders-decomp)
SRC   := $(DECOMP)/src
BUILD := ../build
LLVM  ?= /opt/homebrew/opt/llvm@22/bin
LLD   ?= /opt/homebrew/opt/lld/bin/ld.lld
CC_RV := $(LLVM)/clang
OBJCOPY := $(LLVM)/llvm-objcopy

ARCH   := --target=riscv32-unknown-elf -march=rv32imac_zba_zbb_zbs -mabi=ilp32
WARN   := -w
COMMON := -std=gnu11 -DRECOMP_IRQ -DRECOMP_MEM_HOOK -I. -I$(SRC) -I$(SRC)/recomp -I$(SRC)/host \
          -fno-strict-aliasing -fwrapv $(WARN)
RV_CFLAGS := $(ARCH) -O2 -ffreestanding -nostdlib -ffunction-sections -fdata-sections \
             -isystem libc/include -mcmodel=medany -fno-pic $(COMMON)

GEN    := $(wildcard $(SRC)/recomp/gen/recomp_*.c)
GEN_FX := $(wildcard $(SRC)/recomp/gen_fx/recomp_*.c)
GEN_SF := $(wildcard $(SRC)/recomp/gen_sf/recomp_*.c)
SHARED := $(SRC)/recomp/dos_compat.c $(SRC)/recomp/cpu.c $(SRC)/recomp/hal/input.c \
          $(SRC)/recomp/hal/video.c $(SRC)/host/dos_host.c $(SRC)/host/vga.c $(SRC)/host/crt_native.c \
          $(SRC)/host/sf_native.c $(SRC)/host/gamefont.c
LOCAL  := pocket.c pocket_audio.c pocket_timer.c savestate.c libc/libc.c libc/vfs.c

objs = $(patsubst $(SRC)/recomp/gen/%.c,$(1)/gen/%.o,$(GEN)) \
       $(patsubst $(SRC)/recomp/gen_fx/%.c,$(1)/gen_fx/%.o,$(GEN_FX)) \
       $(patsubst $(SRC)/recomp/gen_sf/%.c,$(1)/gen_sf/%.o,$(GEN_SF)) \
       $(patsubst %.c,$(1)/shared/%.o,$(notdir $(SHARED))) \
       $(patsubst %.c,$(1)/%.o,$(notdir $(LOCAL))) $(1)/crt0.o
RV_OBJS     := $(call objs,$(BUILD)/rv)
RV_SIM_OBJS := $(call objs,$(BUILD)/rv_sim)
RV_SIMB_OBJS := $(call objs,$(BUILD)/rv_simb)

all: $(BUILD)/traders_fw.bin
sim: $(BUILD)/traders_fw_sim.bin
# the same with no scripted keys: the testbench presses the buttons (--keys)
sim-buttons: $(BUILD)/traders_fw_simb.bin

HDRS := pocket_hw.h $(SRC)/host/host.h $(SRC)/recomp/cpu.h $(SRC)/recomp/dos_compat.h

# the lifted code: each generated directory has its own recomp_all.h
define rules
$(1)/gen/%.o: $(SRC)/recomp/gen/%.c $(HDRS)
	@mkdir -p $$(@D)
	$(CC_RV) $(RV_CFLAGS) $(2) -I$(SRC)/recomp/gen -c $$< -o $$@
$(1)/gen_fx/%.o: $(SRC)/recomp/gen_fx/%.c $(HDRS)
	@mkdir -p $$(@D)
	$(CC_RV) $(RV_CFLAGS) $(2) -I$(SRC)/recomp/gen_fx -c $$< -o $$@
$(1)/gen_sf/%.o: $(SRC)/recomp/gen_sf/%.c $(HDRS)
	@mkdir -p $$(@D)
	$(CC_RV) $(RV_CFLAGS) $(2) -I$(SRC)/recomp/gen_sf -c $$< -o $$@
$(1)/shared/%.o: $(SRC)/recomp/%.c $(HDRS)
	@mkdir -p $$(@D)
	$(CC_RV) $(RV_CFLAGS) $(2) -I$(SRC)/recomp/gen -c $$< -o $$@
$(1)/shared/%.o: $(SRC)/recomp/hal/%.c $(HDRS)
	@mkdir -p $$(@D)
	$(CC_RV) $(RV_CFLAGS) $(2) -I$(SRC)/recomp/gen -c $$< -o $$@
$(1)/shared/%.o: $(SRC)/host/%.c $(HDRS)
	@mkdir -p $$(@D)
	$(CC_RV) $(RV_CFLAGS) $(2) -I$(SRC)/recomp/gen -c $$< -o $$@
$(1)/%.o: %.c $(HDRS) sim_keys.h
	@mkdir -p $$(@D)
	$(CC_RV) $(RV_CFLAGS) $(2) -I$(SRC)/recomp/gen -c $$< -o $$@
$(1)/%.o: libc/%.c libc/file.h libc/vfs.h
	@mkdir -p $$(@D)
	$(CC_RV) $(RV_CFLAGS) $(2) -fno-builtin -c $$< -o $$@
$(1)/crt0.o: crt0.S
	@mkdir -p $$(@D)
	$(CC_RV) $(ARCH) -c $$< -o $$@
endef
$(eval $(call rules,$(BUILD)/rv,))
$(eval $(call rules,$(BUILD)/rv_sim,-DPOCKET_SIM))
$(eval $(call rules,$(BUILD)/rv_simb,-DPOCKET_SIM -DSIM_BUTTONS))

LDFLAGS := -T link.ld --gc-sections -Map

$(BUILD)/traders_fw.elf: $(RV_OBJS) link.ld
	$(LLD) $(LDFLAGS) $(BUILD)/traders_fw.map $(RV_OBJS) -o $@
$(BUILD)/traders_fw_sim.elf: $(RV_SIM_OBJS) link.ld
	$(LLD) $(LDFLAGS) $(BUILD)/traders_fw_sim.map $(RV_SIM_OBJS) -o $@
$(BUILD)/traders_fw_simb.elf: $(RV_SIMB_OBJS) link.ld
	$(LLD) $(LDFLAGS) $(BUILD)/traders_fw_simb.map $(RV_SIMB_OBJS) -o $@
$(BUILD)/%.bin: $(BUILD)/%.elf
	$(OBJCOPY) -O binary $< $@
	@ls -l $@ | awk '{print $$5, "bytes:", $$9}'

clean:
	rm -rf $(BUILD)/rv $(BUILD)/rv_sim $(BUILD)/traders_fw*

.PHONY: all sim sim-buttons clean

# libc/vfs.c on this Mac, against the firmware's headers (names prefixed vfs_)
VFS_NAMES := fopen fclose fread fwrite fseek ftell remove fscanf opendir readdir closedir \
             stat fnmatch time localtime fputc malloc
VFS_RENAME := $(foreach n,$(VFS_NAMES),-D$(n)=vfs_$(n)) \
              $(foreach n,memcpy memset memcmp strchr strncpy strcmp,-D$(n)=__builtin_$(n))
$(BUILD)/vfs_test: libc/vfs.c libc/vfs.h libc/file.h test/vfs_test.c test/vfs_glue.c
	@mkdir -p $(BUILD)
	cc -c -w -nostdinc -isystem $$(cc -print-resource-dir)/include -isystem libc/include $(VFS_RENAME) libc/vfs.c -o $(BUILD)/vfs_host.o
	cc -w -o $@ test/vfs_test.c test/vfs_glue.c $(BUILD)/vfs_host.o
test-vfs: $(BUILD)/vfs_test
	$(BUILD)/vfs_test
.PHONY: test-vfs
