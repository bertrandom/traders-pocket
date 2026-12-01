# Verilator simulation of the SoC (SkyRoads' sky_soc.v) running the Traders
# firmware.
#
#   make            build obj/Vsky_soc
#   make run        the game for MS ms of simulated time (default 20000):
#                   frames in frames/, the firmware's output in run.log
#                   (progress every half second, profile samples: profile.py)
#   make core       the whole core (core_top.v, the APF bridge): the slots
#                   loaded over the bridge, the game run, the save read back
#
# The keys the simulation presses are in ../firmware/sim_keys.h. About 2.3
# MHz on an M-series Mac: 20 s of game take 7 minutes.
VENDOR := ../vendor
H := $(VENDOR)/Hazard3/hdl
J := $(VENDOR)/jtopl/hdl
HAZARD3 := $(addprefix $(H)/,$(shell sed -n 's/^file //p' $(H)/hazard3.f))
RTL := $(wildcard ../rtl/*.v) $(HAZARD3) $(wildcard $(J)/*.v)

VFLAGS := --cc --exe --build -O3 --x-assign fast --x-initial fast --noassert \
          -Wno-fatal -Wno-lint -Wno-style -Wno-MULTIDRIVEN -Wno-SYNCASYNCNET \
          -I$(H) -I$(J) -CFLAGS -O2 -j 8

OBJ ?= obj
MS ?= 20000

$(OBJ)/Vsky_soc: $(RTL) tb.cpp sdram_model.h
	verilator $(VFLAGS) $(VEXTRA) --top-module sky_soc --Mdir $(OBJ) $(RTL) tb.cpp -o Vsky_soc

../build/traders_fw_simb.bin:
	$(MAKE) -C ../firmware sim-buttons
../build/traders_fw_sim.bin:
	$(MAKE) -C .. build/traders_fw_sim.bin
../build/traders_data.bin:
	$(MAKE) -C .. build/traders_data.bin

run: $(OBJ)/Vsky_soc ../build/traders_fw_sim.bin ../build/traders_data.bin
	mkdir -p frames
	$(OBJ)/Vsky_soc --frames frames --every 35 --ms $(MS) 2>&1 | tee run.log | grep -v '^prof '

# the whole core, with stand-ins for the Altera PLL/DDIO/RAM primitives
T := $(VENDOR)/core-template/src/fpga
CORE_RTL := ../fpga/core_top.v $(T)/core/core_bridge_cmd.v $(T)/apf/common.v lint/altera_stubs.v $(RTL)
obj_core/Vcore_top: $(CORE_RTL) tb_core.cpp sdram_model.h
	verilator $(VFLAGS) --top-module core_top --pins-inout-enables --public-flat-rw \
		--Mdir obj_core $(CORE_RTL) tb_core.cpp -o Vcore_top

core: obj_core/Vcore_top ../build/traders_fw_sim.bin ../build/traders_data.bin
	obj_core/Vcore_top --ms 3000

# sleep and wake: a save state read out, the core powered off and woken
# with it (before Reset Exit, and with --wake-late into the running game)
# (the firmware without sim_keys.h's Return, which would start a game)
sleep: obj_core/Vcore_top ../build/traders_fw_simb.bin ../build/traders_data.bin
	obj_core/Vcore_top --fw ../build/traders_fw_simb.bin --sleep
	obj_core/Vcore_top --fw ../build/traders_fw_simb.bin --sleep --wake-late

.PHONY: run core sleep
