# Traders for the Analogue Pocket (openFPGA).  See README.md.
#
#   ./fetch-deps.sh     the CPU, the OPL2 and Analogue's template, in vendor/
#   make                firmware and data pack (build/)
#   make sim            Verilator: the SoC runs the game, frames in sim/frames
#   make project        the Quartus project in build/quartus
#   make package        the SD card tree in build/package (with the bitstream
#                       once build/quartus has been compiled)
#   make package-core   the core alone (Cores/, Platforms/), without the game
#
# The game code comes from traders-decomp: the submodule decomp/ (the commit
# this core is built against), once its lift has been run there; otherwise a
# sibling checkout ../traders-decomp, or DECOMP=... Run its
# tools/analyze_traders.py, tools/lift_traders.py (both targets) and
# tools/lift_showfilm.py first.
# The data pack is built from your copy of the game (GAME=..., FX=..., SF=...).
LIFTED  = src/recomp/gen/recomp_dispatch.c
DECOMP ?= $(if $(wildcard decomp/$(LIFTED)),decomp,../traders-decomp)
CHECK_LIFT = test -f $(DECOMP)/$(LIFTED) || { echo "no lifted code in $(DECOMP):"; \
	echo "  git submodule update --init --recursive, then run the lift in decomp/ (README, Building)"; exit 1; }

GAME   ?= $(DECOMP)/original/Traders
FX     ?= $(DECOMP)/work/unpacked/FXDRIVER.EXE
SF     ?= $(DECOMP)/work/unpacked/SHOWFILM.EXE
PKG  := build/package
CORE := $(PKG)/Cores/bertrandom.Traders
RBF  := build/quartus/output_files/ap_core.rbf

all: build/traders_fw.bin build/traders_data.bin

build/traders_fw.bin: FORCE
	@$(CHECK_LIFT)
	$(MAKE) -C firmware DECOMP=$(abspath $(DECOMP))
build/traders_fw_sim.bin: FORCE
	@$(CHECK_LIFT)
	$(MAKE) -C firmware sim DECOMP=$(abspath $(DECOMP))
build/traders_data.bin: tools/mkpack.py tools/pocket_text.txt
	@mkdir -p build
	python3 tools/mkpack.py $(GAME) $(FX) $(SF) $@ tools/pocket_text.txt

sim: build/traders_fw_sim.bin build/traders_data.bin
	$(MAKE) -C sim run

project:
	sh fpga/mkproject.sh

# the core alone (Cores/, Platforms/, with the platform image: the game's
# logo, dist/art/platform.png): no game code or data, so this is what CI
# builds and releases (.github/workflows/release.yml)
package-core:
	rm -rf $(PKG)
	mkdir -p $(CORE) $(PKG)/Platforms/_images
	cp dist/Cores/bertrandom.Traders/* $(CORE)/
	cp dist/Platforms/traders.json $(PKG)/Platforms/
	python3 tools/mkplatimage.py dist/art/platform.png $(PKG)/Platforms/_images/traders.bin
	@if [ -f $(RBF) ]; then python3 tools/reverse_rbf.py $(RBF) $(CORE)/traders.rbf_r; \
	 else echo "no bitstream yet ($(RBF)): compile build/quartus first"; fi

# the whole SD card tree: the core, and the firmware and data pack built from
# your copy of the game (Assets/)
package: all package-core
	mkdir -p $(PKG)/Assets/traders/common
	cp build/traders_fw.bin build/traders_data.bin $(PKG)/Assets/traders/common/
	@echo "copy the contents of $(PKG) to the root of the Pocket's SD card"

.PHONY: all sim project package package-core FORCE
