RTL := rtl/top_pipe.sv rtl/mmu.sv rtl/ctrl.sv rtl/imm32.sv rtl/alu.sv rtl/mdiu_fast.sv rtl/cache32.sv rtl/regs32.sv rtl/btb.sv rtl/ldext.sv rtl/branch.sv rtl/store.sv rtl/fwd.sv rtl/ldst.sv rtl/bpif.sv rtl/ifdec.sv rtl/csrs_pipe.sv rtl/fetch_pred.sv rtl/csrs.sv rtl/clint_dev.sv
CACHE_LAT ?= 1
RTL_SINGLE := rtl/top_single.sv rtl/ctrl.sv rtl/imm32.sv rtl/alu.sv rtl/mem32.sv rtl/regs32.sv
TB  := tb/run_hex.sv
# MEM=wb swaps the behavioural cache32 for the real memory system in rtl/mem/
# (I/D caches, write buffer, Wishbone arbiter, RAM slave). Use its own B=.
MEM ?= sim
MEM_WB_RTL := rtl/mem/cache32_wb.sv rtl/mem/icache.sv rtl/mem/dcache.sv rtl/mem/wb_arb2.sv
ifeq ($(MEM),wb)
RTL := $(filter-out rtl/cache32.sv,$(RTL)) $(MEM_WB_RTL)
endif
# CPU=watch simulates the watch build (machine-mode CSRs, GW5A MDU, MEM=wb
# memory) with the --binary testbenches (test, ui/um, regress). The model
# class is named after rtl/watch_defs.sv, so C++ harnesses (Doom, CoreMark)
# do not build in this mode. Use its own B=.
CPU ?= linux
# CPU=v2: the 7-stage watch core (rtl/v2) behind top_pipe's ports, with its
# own caches and a simulation RAM/CLINT (rtl/v2/top_pipe_v2.sv).
V2_RTL := rtl/v2/top_pipe_v2.sv rtl/v2/w1_core.sv rtl/v2/w1_fetch.sv rtl/ctrl.sv rtl/imm32.sv \
  rtl/v2/w1_alu.sv rtl/v2/w1_bmu.sv rtl/v2/w1_dist.sv rtl/mdiu_gw5a.sv rtl/csrs_m.sv rtl/mem/wb_arb2.sv
ifeq ($(CPU),v2)
RTL := rtl/watch_defs.sv $(V2_RTL)
endif
ifeq ($(CPU),watch)
RTL := rtl/watch_defs.sv $(filter-out rtl/cache32.sv rtl/csrs.sv rtl/mdiu_fast.sv $(MEM_WB_RTL),$(RTL)) rtl/csrs_m.sv rtl/mdiu_gw5a.sv $(MEM_WB_RTL)
endif
TESTS := t01_basic t02_memory t03_control t04_edge t05_jumps t06_fence t07_m t08_bp t09_csr t10_ecall t11_ebreak t12_illegal t13_timer t14_ldst_stall t15_ld_ld_br t16_mret t17_csr_fwd t18_wfi t19_amo t20_amo_illegal t21_fpga_subw t22_fpga_control t24_fpga_csr_writes t24_priv_trap_m t25_priv_mret_umode t39_irq_gate t40_sv32_midentity t41_mprv_satp t42_sv32_amo t43_sv32_mprv_umxr t44_sip t45_sv32_sfence_remap t46_sys_hints t47_sys_hints_priv t48_vendor_csr t99_branchloop t100_csr_branch_fwd t101_linux_csrrw_clear t102_csr_dest_fwd t103_csr_dest_nop t105_csr_undef t107_stdata_fwd t109_time_fwd
N ?= 200
CC := riscv64-unknown-elf-gcc
CCFLAGS := -march=rv32im_zicsr -mabi=ilp32
VDEFS ?=                      # extra Verilator defines for the bench build (experiments)
UI_CCFLAGS := -march=rv32i_zicsr_zifencei -mabi=ilp32
OC := riscv64-unknown-elf-objcopy
SPIKE ?= spike
# Spike golden model pinned like the sail 0.16 below: the exact installed binary matters - a
# drifted spec-confirmator would move the pins silently. Installed externally (see PROGRESS.md
# L7 notes): riscv-isa-sim "1.1.1-dev" from https://github.com/riscv-software-src/riscv-isa-sim/
# (any build of that revision), installed at ~/.local/bin/spike -> ~/.local/spike/bin/spike.
SPIKE_SHA256 ?= 63628ab4d913c5c35586bcb9ac0afdedc5bf520d79d0e1fca1c4f2225cadcb0b
SPIKE_URL := https://github.com/riscv-software-src/riscv-isa-sim/
spike_pin_check:
	@p=$$(command -v $(SPIKE)); \
	 if [ -z "$$p" ]; then echo "SPIKE PIN FAIL: $(SPIKE) not on PATH - install riscv-isa-sim 1.1.1-dev from $(SPIKE_URL) first"; exit 1; fi; \
	 s=$$(sha256sum "$$p" | cut -f1 -d" "); \
	 [ "$$s" = "$(SPIKE_SHA256)" ] || { echo "SPIKE PIN FAIL: binary sha256 $$s != pinned $(SPIKE_SHA256) - golden model drift, do not trust this run (URL $(SPIKE_URL), 1.1.1-dev)"; exit 1; }

# External inputs (not in the repo). `make deps` clones the two public ones into deps/ at pinned
# revisions; the DOOM shareware WAD you copy to deps/doom1.wad yourself. Any of them can also be
# given on the command line (RVTEST_DIR=..., COREMARK_DIR=..., WAD_SRC=...).
RISCV_TESTS_URL ?= https://github.com/riscv-software-src/riscv-tests.git
RISCV_TESTS_REV ?= 3df703cd52d5f0d8224e3c50bf03c6cb70efff98
COREMARK_URL ?= https://github.com/eembc/coremark.git
COREMARK_REV ?= 1f483d5b8316753a742cbf5590caf5bd0a4e4777
# Watch 1's own GBC core: per-instruction CPU tests (MIT), fetched by gbc_deps
SM83_URL ?= https://github.com/SingleStepTests/sm83.git
SM83_REV ?= f9c3021
SM83_DIR ?= deps/sm83/v1
BLARGG_URL ?= https://github.com/retrio/gb-test-roms.git
BLARGG_REV ?= c240dd7
CGBACID_URL ?= https://github.com/mattcurrie/cgb-acid2
CGBACID_RAW ?= https://raw.githubusercontent.com/mattcurrie/cgb-acid2/master
DMGACID_URL ?= https://github.com/mattcurrie/dmg-acid2
DMGACID_RAW ?= https://raw.githubusercontent.com/mattcurrie/dmg-acid2/master
MTS_BUILD ?= mts-20240926-1737-443f6e1
MTS_URL ?= https://gekkio.fi/files/mooneye-test-suite/$(MTS_BUILD)/$(MTS_BUILD).tar.gz
MTS_SHA256 ?= e5b1ed3d928d879263f5b852e4ba20514550d5bc7559775b140e8df4ab4dd4b3
FREERTOS_URL ?= https://github.com/FreeRTOS/FreeRTOS-Kernel.git
ARCHTEST_URL ?= https://github.com/riscv/riscv-arch-test.git
ARCHTEST_REV ?= eb66181dd27ff7847e2c3a010705b13490b0bf75
# Optional offline fallback: ../../downloads/riscv-arch-test only if it sits exactly at
# the pinned ARCHTEST_REV (rev guard; a mismatched tree is never used).
AT_OFFLINE_OK := $(if $(filter $(ARCHTEST_REV),$(shell git -C ../../downloads/riscv-arch-test rev-parse HEAD 2>/dev/null)),../../downloads/riscv-arch-test,)
ARCHTEST_DIR ?= $(firstword $(if $(wildcard deps/riscv-arch-test-3.9.1/riscv-test-suite),deps/riscv-arch-test-3.9.1) $(AT_OFFLINE_OK) deps/riscv-arch-test-3.9.1)
SAIL_URL ?= https://github.com/riscv/sail-riscv/releases/download/0.16/sail-riscv-Linux-x86_64.tar.gz
SAIL_SHA256 ?= f9bb8a32b8f3eddbdf69b3a29d96dff4ba1e77f45877165e0478418367da6bee
FREERTOS_TAG ?= V11.2.0
WAD_SHA1 := 5b2e249b9c5133ec987b3ea77596381dc0d6bc1d
B ?= build
RVTEST_DIR ?= $(firstword $(wildcard deps/riscv-tests/isa ../../downloads/riscv-tests/isa) deps/riscv-tests/isa)
COREMARK_DIR ?= $(firstword $(wildcard deps/coremark ../../downloads/coremark) deps/coremark)
FREERTOS_DIR ?= $(firstword $(wildcard deps/FreeRTOS-Kernel ../../downloads/FreeRTOS-Kernel) deps/FreeRTOS-Kernel)
WAD_SRC ?= $(firstword $(wildcard deps/doom1.wad ../../downloads/doomwad/doom1.wad) deps/doom1.wad)
FPGA_FREQ ?= 12.5
FPGA_SEED ?= 6
# Extra defines for the FPGA simulation gates, e.g. "-DGOWIN -Wno-MULTITOP"
FPGA_SIM_DEFS ?=
# Pinned netlist baseline (review: pass via tool args, not parsed from PROGRESS.md)
FPGA_NETLIST_LUT4 ?= 3360
FPGA_NETLIST_FLOPS ?= 1259
# Pinned netlist for the documented fpga_csrtrap ROM (smaller, but it exercises
# trap CSRs dynamically; see fpga_csrtrap_netlist target below).
FPGA_CSRTRAP_NETLIST_LUT4 ?= 2176
FPGA_CSRTRAP_NETLIST_FLOPS ?= 1020
UI_DIR := $(RVTEST_DIR)/rv32ui
UI_MACROS := $(RVTEST_DIR)/macros/scalar
UM_DIR := $(RVTEST_DIR)/rv32um
UM_MACROS := $(RVTEST_DIR)/macros/scalar
UI_NAMES := $(basename $(notdir $(shell ls $(UI_DIR)/*.S 2>/dev/null)))
UI_HEXES := $(foreach n,$(UI_NAMES),$(B)/ui/$(n).hex)
UI_BINS := $(foreach n,$(UI_NAMES),$(B)/ui/$(n).bin)
UI_LOGS := $(foreach n,$(UI_NAMES),$(B)/ui/logs/$(n).rtl.log $(B)/ui/logs/$(n).iss.log)

UM_CCFLAGS := -march=rv32im_zicsr_zifencei -mabi=ilp32
UM_NAMES := $(basename $(notdir $(shell ls $(UM_DIR)/*.S 2>/dev/null)))
UM_HEXES := $(foreach n,$(UM_NAMES),$(B)/um/$(n).hex)
UM_BINS := $(foreach n,$(UM_NAMES),$(B)/um/$(n).bin)
UM_LOGS := $(foreach n,$(UM_NAMES),$(B)/um/logs/$(n).rtl.log $(B)/um/logs/$(n).iss.log)

MI_DIR := $(RVTEST_DIR)/rv32mi
MI_CCFLAGS := -march=rv32im_zicsr_zifencei -mabi=ilp32
MI_MACROS := $(RVTEST_DIR)/macros/scalar
MI_NAMES := breakpoint csr illegal instret_overflow lh-misaligned lw-misaligned ma_addr ma_fetch mcsr sbreak scall sh-misaligned shamt sw-misaligned zicntr
MI_HEXES := $(foreach n,$(MI_NAMES),$(B)/mi/$(n).hex)
MI_BINS := $(foreach n,$(MI_NAMES),$(B)/mi/$(n).bin)
MI_LOGS := $(foreach n,$(MI_NAMES),$(B)/mi/logs/$(n).rtl.log $(B)/mi/logs/$(n).iss.log)
# rv32si (L5): official supervisor-mode sources run with -D__MACHINE_MODE (the
# test bodies map stvec/sepc/sret/... to their machine-mode equivalents, which
# this M+U CPU implements).  dirty.S is skipped: it is SV39-paging (needs the
# Sv32 MMU built at L6) and cannot even assemble for a 32-bit base.
SI_DIR := $(RVTEST_DIR)/rv32si
SI_CCFLAGS := -march=rv32im_zicsr_zifencei -mabi=ilp32 -D__MACHINE_MODE
SI_MACROS := $(RVTEST_DIR)/macros/scalar
SI_NAMES := csr ma_fetch sbreak scall wfi
SI_HEXES := $(foreach n,$(SI_NAMES),$(B)/si/$(n).hex)
SI_BINS := $(foreach n,$(SI_NAMES),$(B)/si/$(n).bin)
SI_LOGS := $(foreach n,$(SI_NAMES),$(B)/si/logs/$(n).rtl.log $(B)/si/logs/$(n).iss.log)
UA_DIR := $(RVTEST_DIR)/rv32ua
UA_CCFLAGS := -march=rv32im_a_zicsr_zifencei -mabi=ilp32
UA_MACROS := $(RVTEST_DIR)/macros/scalar
UA_NAMES := amoadd_w amoand_w amomaxu_w amomax_w amominu_w amomin_w amoor_w amoswap_w amoxor_w lrsc
UA_HEXES := $(foreach n,$(UA_NAMES),$(B)/ua/$(n).hex)
UA_BINS := $(foreach n,$(UA_NAMES),$(B)/ua/$(n).bin)

.PHONY: deps need_rvtests need_coremark need_wad need_freertos freertos coremark test regress lint clean synth riscof ui um mi mdiu_tb lat1 lat5 lat20 m7 fpga fpga_test fpga_toy fpga_toy_test fpga_mgate fpga_subw_gate fpga_control_gate fpga_csr_gate all_tests fpga_csrtrap_netlist mpp_ret_gate play play_test doom_mem doom_probe doom_elf fpga_full ua si linux linux_sim linux_shell linux_sim_dbg linux_dbg_initrd linux_trace_check linux_ckpt_hash linux_ckpt_save linux_ckpt_restore linux_ckpt_equiv linux_dbg_ckpt $(B)/vlt/run_hex $(B)/vlt/run_mmio $(B)/vlt_mmu/run_mmu $(B)/vlt_mmu5/run_mmu5 mmu mmu5 spike_pin_check spike_tests linux_mmu_spike linux_mmu_spike_log linux_spike_cmp
.PRECIOUS: $(B)/%.o $(B)/%.elf $(B)/%.bin $(B)/ui/%.rvo $(B)/ui/%.o $(B)/ui/%.elf $(B)/ui/%.bin $(B)/mi/%.rvo $(B)/mi/%.o $(B)/mi/%.elf $(B)/mi/%.bin
.SECONDARY: $(B)/%.o $(B)/%.elf $(B)/%.bin $(B)/ui/%.rvo $(B)/ui/%.o $(B)/ui/%.elf $(B)/ui/%.bin $(B)/um/%.rvo $(B)/um/%.o $(B)/um/%.elf $(B)/um/%.bin $(B)/mi/%.rvo $(B)/mi/%.o $(B)/mi/%.elf $(B)/mi/%.bin

$(B):
	@mkdir -p $(B)

# --- external inputs ---
deps:
	@mkdir -p deps
	@if [ ! -d deps/riscv-tests ]; then git clone -q $(RISCV_TESTS_URL) deps/riscv-tests && git -C deps/riscv-tests checkout -q $(RISCV_TESTS_REV) && git -C deps/riscv-tests submodule -q update --init env; fi
	@if [ ! -d deps/coremark ]; then git clone -q $(COREMARK_URL) deps/coremark && git -C deps/coremark checkout -q $(COREMARK_REV); fi
	@if [ ! -d deps/FreeRTOS-Kernel ]; then git -c advice.detachedHead=false clone -q --depth 1 --branch $(FREERTOS_TAG) $(FREERTOS_URL) deps/FreeRTOS-Kernel; fi
	@if [ ! -f deps/sail-riscv-0.16-Linux-x86_64.tar.gz ]; then curl -sL -o deps/sail-riscv-0.16-Linux-x86_64.tar.gz $(SAIL_URL); fi
	@if [ -f deps/sail-riscv-0.16-Linux-x86_64.tar.gz ]; then sh=$$(sha256sum deps/sail-riscv-0.16-Linux-x86_64.tar.gz | cut -d' ' -f1); [ "$$sh" = "$(SAIL_SHA256)" ] || { echo "SAIL_SHA256 mismatch: bad fetch"; exit 1; }; fi
	@if [ ! -d deps/sail-riscv-0.16/sail-riscv-Linux-x86_64 ]; then mkdir -p deps/sail-riscv-0.16 && tar -xzf deps/sail-riscv-0.16-Linux-x86_64.tar.gz -C deps/sail-riscv-0.16 && chmod +x deps/sail-riscv-0.16/sail-riscv-Linux-x86_64/bin/sail_riscv_sim; fi
	@if [ ! -d deps/riscv-arch-test-3.9.1 ] && [ x$(AT_OFFLINE_OK) = x ]; then \
	  git clone -q --depth 1 --no-checkout $(ARCHTEST_URL) deps/riscv-arch-test-3.9.1 ; \
	  git -C deps/riscv-arch-test-3.9.1 fetch -q origin $(ARCHTEST_REV) --depth 1 ; \
	  git -C deps/riscv-arch-test-3.9.1 sparse-checkout set riscv-test-suite/env riscv-test-suite/rv32i_m/I riscv-test-suite/rv32i_m/M riscv-test-suite/rv32i_m/A riscv-test-suite/rv32i_m/Zifencei riscv-test-suite/rv32i_m/privilege ; \
	  git -C deps/riscv-arch-test-3.9.1 checkout -q $(ARCHTEST_REV) ; \
	 fi
	@echo "deps: riscv-tests $$(git -C deps/riscv-tests rev-parse --short HEAD), coremark $$(git -C deps/coremark rev-parse --short HEAD), FreeRTOS $(FREERTOS_TAG) (pinned; deps/FreeRTOS-Kernel/manifest.yml version)"
	@[ -f deps/doom1.wad ] && echo "deps: doom1.wad present" || echo "deps: for Doom, copy the shareware doom1.wad (v1.9, sha1 $(WAD_SHA1)) to deps/doom1.wad"

need_rvtests:
	@[ -f $(RVTEST_DIR)/rv32ui/addi.S ] || { echo "riscv-tests not found at $(RVTEST_DIR): run 'make deps' or pass RVTEST_DIR=path/to/riscv-tests/isa" >&2; exit 1; }
	@[ -f $(RVTEST_DIR)/../env/encoding.h ] || { echo "riscv-tests env/ submodule missing: git -C $(RVTEST_DIR)/.. submodule update --init env" >&2; exit 1; }

need_coremark:
	@[ -f $(COREMARK_DIR)/core_main.c ] || { echo "CoreMark not found at $(COREMARK_DIR): run 'make deps' or pass COREMARK_DIR=path/to/coremark" >&2; exit 1; }

need_wad:
	@[ -f "$(WAD_SRC)" ] || { echo "doom1.wad not found at $(WAD_SRC): copy the shareware WAD (v1.9) to deps/doom1.wad or pass WAD_SRC=path" >&2; exit 1; }
	@echo "$(WAD_SHA1)  $(WAD_SRC)" | sha1sum -c --quiet - || { echo "$(WAD_SRC) is not the v1.9 shareware doom1.wad (sha1 $(WAD_SHA1))" >&2; exit 1; }

$(B)/ui:
	@mkdir -p $(B)/ui

$(B)/ui/logs:
	@mkdir -p $(B)/ui/logs

$(B)/um:
	@mkdir -p $(B)/um

$(B)/um/logs:
	@mkdir -p $(B)/um/logs

$(B)/vlt:
	@mkdir -p $(B)/vlt

$(B)/mi:
	@mkdir -p $(B)/mi

$(B)/mi/logs:
	@mkdir -p $(B)/mi/logs

$(B)/ua:
	@mkdir -p $(B)/ua

$(B)/ua/logs:
	@mkdir -p $(B)/ua/logs

$(B)/si/logs:
	@mkdir -p $(B)/si/logs

$(B)/%.o: tests/%.S | $(B)
	$(CC) $(CCFLAGS) -c $< -o $(B)/$*.rvo
	$(OC) -O elf32-littleriscv $(B)/$*.rvo $@

# t19: atomics need the A extension (rv32ima) in the assembler march
T19_CCFLAGS := -march=rv32ima_zicsr -mabi=ilp32
$(B)/t42_sv32_amo.o: tests/t42_sv32_amo.S | $(B)
	$(CC) $(UA_CCFLAGS) -c $< -o $(B)/t42_sv32_amo.rvo
	$(OC) -O elf32-littleriscv $(B)/t42_sv32_amo.rvo $@
$(B)/t19_amo.o: tests/t19_amo.S | $(B)
	$(CC) $(T19_CCFLAGS) -c $< -o $(B)/t19_amo.rvo
	$(OC) -O elf32-littleriscv $(B)/t19_amo.rvo $@

$(B)/t110_sv32_uspf.o: tests/t110_sv32_uspf.S | $(B)
	$(CC) $(UA_CCFLAGS) -c $< -o $(B)/t110_sv32_uspf.rvo
	$(OC) -O elf32-littleriscv $(B)/t110_sv32_uspf.rvo $@
# t20: reserved atomics and MMIO atomic traps need the A extension too
T20_CCFLAGS := -march=rv32ima_zicsr -mabi=ilp32
$(B)/t20_amo_illegal.o: tests/t20_amo_illegal.S | $(B)
	$(CC) $(T20_CCFLAGS) -c $< -o $(B)/t20_amo_illegal.rvo
	$(OC) -O elf32-littleriscv $(B)/t20_amo_illegal.rvo $@

$(B)/t23_mret_mpp.o: tests/t23_mret_mpp.S | $(B)
	$(CC) $(CCFLAGS) -c $< -o $(B)/t23_mret_mpp.rvo
	$(OC) -O elf32-littleriscv $(B)/t23_mret_mpp.rvo $@

$(B)/%.elf: $(B)/%.o tests/link.ld | $(B)
	$(CC) $(CCFLAGS) -nostdlib -Wl,-Ttests/link.ld -Wl,-m,elf32lriscv -o $@ $<

$(B)/%.bin: $(B)/%.elf | $(B)
	$(OC) -O binary $< $@

$(B)/%.hex: $(B)/%.bin | $(B)
	python3 tools/bin2hex.py $< $@

$(B)/ui/%.o: $(UI_DIR)/%.S env/riscv_test.h | $(B)/ui
	$(CC) $(UI_CCFLAGS) -c $< -I env -I $(UI_MACROS) -o $(B)/ui/$*.rvo
	$(OC) -O elf32-littleriscv $(B)/ui/$*.rvo $@

$(B)/ui/%.elf: $(B)/ui/%.o tests/link.ld | $(B)/ui
	$(CC) $(UI_CCFLAGS) -nostdlib -Wl,-Ttests/link.ld -Wl,-m,elf32lriscv -o $@ $<

$(B)/ui/%.bin: $(B)/ui/%.elf | $(B)/ui
	$(OC) -O binary $< $@

$(B)/ui/%.hex: $(B)/ui/%.bin | $(B)/ui
	python3 tools/bin2hex.py $< $@

$(B)/um/%.o: $(UM_DIR)/%.S env/riscv_test.h | $(B)/um
	$(CC) $(UM_CCFLAGS) -c $< -I env -I $(UM_MACROS) -o $(B)/um/$*.rvo
	$(OC) -O elf32-littleriscv $(B)/um/$*.rvo $@

$(B)/um/%.elf: $(B)/um/%.o tests/link.ld | $(B)/um
	$(CC) $(UM_CCFLAGS) -nostdlib -Wl,-Ttests/link.ld -Wl,-m,elf32lriscv -o $@ $<

$(B)/um/%.bin: $(B)/um/%.elf | $(B)/um
	$(OC) -O binary $< $@

$(B)/um/%.hex: $(B)/um/%.bin | $(B)/um
	python3 tools/bin2hex.py $< $@

$(B)/mi/%.o: $(MI_DIR)/%.S env/mi/riscv_test.h | $(B)/mi
	$(CC) $(MI_CCFLAGS) -c $< -I env/mi -I $(RVTEST_DIR)/../env -I $(MI_MACROS) -o $(B)/mi/$*.rvo
	$(OC) -O elf32-littleriscv $(B)/mi/$*.rvo $@

$(B)/mi/%.elf: $(B)/mi/%.o tests/link.ld | $(B)/mi
	$(CC) $(MI_CCFLAGS) -nostdlib -Wl,-Ttests/link.ld -Wl,-m,elf32lriscv -o $@ $<

$(B)/mi/%.bin: $(B)/mi/%.elf | $(B)/mi
	$(OC) -O binary $< $@

$(B)/mi/%.hex: $(B)/mi/%.bin | $(B)/mi
	python3 tools/bin2hex.py $< $@

$(B)/si:
	@mkdir -p $(B)/si

$(B)/si/%.o: $(SI_DIR)/%.S env/si/riscv_test.h | $(B)/si
	$(CC) $(SI_CCFLAGS) -c $< -I env/si -I $(RVTEST_DIR)/../env -I $(SI_MACROS) -o $(B)/si/$*.rvo
	$(OC) -O elf32-littleriscv $(B)/si/$*.rvo $@

$(B)/si/%.elf: $(B)/si/%.o tests/link.ld | $(B)/si
	$(CC) $(SI_CCFLAGS) -nostdlib -Wl,-Ttests/link.ld -Wl,-m,elf32lriscv -o $@ $<

$(B)/si/%.bin: $(B)/si/%.elf | $(B)/si
	$(OC) -O binary $< $@

$(B)/si/%.hex: $(B)/si/%.bin | $(B)/si
	python3 tools/bin2hex.py $< $@

$(B)/ua/%.o: $(UA_DIR)/%.S env/riscv_test.h | $(B)/ua
	$(CC) $(UA_CCFLAGS) -c $< -I env -I $(UA_MACROS) -o $(B)/ua/$*.rvo
	$(OC) -O elf32-littleriscv $(B)/ua/$*.rvo $@

$(B)/ua/%.elf: $(B)/ua/%.o tests/link.ld | $(B)/ua
	$(CC) $(UA_CCFLAGS) -nostdlib -Wl,-Ttests/link.ld -Wl,-m,elf32lriscv -o $@ $<

$(B)/ua/%.bin: $(B)/ua/%.elf | $(B)/ua
	$(OC) -O binary $< $@

$(B)/ua/%.hex: $(B)/ua/%.bin | $(B)/ua
	python3 tools/bin2hex.py $< $@


$(B)/sim_%.vvp: $(RTL) $(TB) | $(B)
	iverilog -g2012 -Wall -DTBHEX='"$(B)/$*.hex"' -DTOPPIPE -o $(B)/sim_$*.vvp $(RTL) $(TB)

test: $(foreach t,$(TESTS),$(B)/$t.bin $(B)/$t.hex) $(UI_BINS) $(UI_HEXES) $(UM_BINS) $(UM_HEXES) $(B)/vlt/run_hex | need_rvtests $(B)/ui $(B)/ui/logs $(B)/um $(B)/um/logs
	@bad=0; mkdir -p $(B)/rand; \
	for t in $(TESTS); do \
  cp $(B)/$$t.hex $(B)/p.hex; ./$(B)/vlt/run_hex > $(B)/$$t.rtl.log; \
  python3 iss/iss.py --quiet --pass --log $(B)/$$t.iss.log $(B)/$$t.bin > /dev/null || { echo "$$t: ISS pass marker not reached"; bad=$$((bad+1)); }; \
  python3 tools/cmp.py $(B)/$$t.rtl.log $(B)/$$t.iss.log > /dev/null || bad=$$((bad+1)); \
  done; \
	 python3 iss/iss.py --quiet --pass $(B)/t16_mret.bin > /dev/null || { echo "t16_mret: mret did not return to mepc"; bad=$$((bad+1)); }; \
	 python3 iss/iss.py --quiet --pass $(B)/t18_wfi.bin > /dev/null || { echo "t18_wfi: self-check branch taken (gp!=1)"; bad=$$((bad+1)); }; \
	 python3 iss/iss.py --quiet --pass $(B)/t19_amo.bin > /dev/null || { echo "t19_amo: atomics self-check branch taken (gp!=1)"; bad=$$((bad+1)); }; \
 	 python3 iss/iss.py --quiet --pass $(B)/t20_amo_illegal.bin > /dev/null || { echo "t20_amo_illegal: illegal/reserved/MMIO atomics self-check branch taken (gp!=1)"; bad=$$((bad+1)); }; \
 	 for t in t99_branchloop t100_csr_branch_fwd t101_linux_csrrw_clear t102_csr_dest_fwd t103_csr_dest_nop; do \
 	 python3 iss/iss.py --quiet --pass $(B)/$$t.bin > /dev/null || { echo "$$t: gp self-check failed (gp!=1)"; bad=$$((bad+1)); }; \
 	 done; \
 	 for n in $(UI_NAMES); do \
	 cp $(B)/ui/$$n.hex $(B)/p.hex; ./$(B)/vlt/run_hex > $(B)/ui/logs/$$n.rtl.log; \
	 python3 iss/iss.py --quiet --pass --log $(B)/ui/logs/$$n.iss.log $(B)/ui/$$n.bin > /dev/null; \
	 python3 tools/cmp.py $(B)/ui/logs/$$n.rtl.log $(B)/ui/logs/$$n.iss.log > /dev/null || bad=$$((bad+1)); \
	 done; \
	 for n in $(UM_NAMES); do \
	 cp $(B)/um/$$n.hex $(B)/p.hex; ./$(B)/vlt/run_hex > $(B)/um/logs/$$n.rtl.log; \
	 python3 iss/iss.py --quiet --pass --log $(B)/um/logs/$$n.iss.log $(B)/um/$$n.bin > /dev/null; \
	 python3 tools/cmp.py $(B)/um/logs/$$n.rtl.log $(B)/um/logs/$$n.iss.log > /dev/null || bad=$$((bad+1)); \
	 done; \
	 for i in $(shell seq 1 $(N)); do \
 	 python3 tools/gen.py $$i $(B)/rand/p$$i > /dev/null || bad=$$((bad+1)); cp $(B)/rand/p$$i.hex $(B)/p.hex; ./$(B)/vlt/run_hex > $(B)/rand/$$i.rtl.log; \
	 python3 iss/iss.py --quiet --log $(B)/rand/$$i.iss.log $(B)/rand/p$$i.bin > /dev/null; \
	 python3 tools/cmp.py $(B)/rand/$$i.rtl.log $(B)/rand/$$i.iss.log > /dev/null || bad=$$((bad+1)); \
	 done; \
	 if [ $$bad -eq 0 ]; then echo ALL PASS; else echo "TEST FAILED: $$bad errors"; exit 1; fi

ui: $(UI_BINS) $(UI_HEXES) $(B)/vlt/run_hex | need_rvtests $(B)/ui $(B)/ui/logs
	@bad=0; \
  for n in $(UI_NAMES); do \
    cp $(B)/ui/$$n.hex $(B)/p.hex; \
    ./$(B)/vlt/run_hex > $(B)/ui/logs/$$n.rtl.log; \
    python3 iss/iss.py --quiet --pass --log $(B)/ui/logs/$$n.iss.log $(B)/ui/$$n.bin > /dev/null || bad=$$((bad+1)); \
    python3 tools/cmp.py $(B)/ui/logs/$$n.rtl.log $(B)/ui/logs/$$n.iss.log > /dev/null || bad=$$((bad+1)); \
  done; \
  if [ $$bad -eq 0 ]; then echo ALL UI PASS; else echo "UI TEST FAILED: $$bad errors"; exit 1; fi

$(B)/vlt/run_hex_lat$(CACHE_LAT): $(RTL) $(TB) | $(B) $(B)/vlt
	verilator --binary --Wall --timing -O2 -DTOPPIPE -DVRUNTIME -DTBHEX='"$(B)/p.hex"' -DCACHE_LAT=$(CACHE_LAT) --Mdir $(B)/vlt -o run_hex_lat$(CACHE_LAT) $(RTL) $(TB)

$(B)/mmu:
	@mkdir -p $(B)/mmu
$(B)/vlt_mmu:
	@mkdir -p $(B)/vlt_mmu
$(B)/mmu/logs:
	@mkdir -p $(B)/mmu/logs

MMU_TESTS := t110_sv32_uspf t112_sv32_stwalk t113_sv32_sretm t114_illdec_priv t44_sip t45_sv32_sfence_remap t46_sys_hints t47_sys_hints_priv t40_sv32_midentity t41_mprv_satp t42_sv32_amo t43_sv32_mprv_umxr t39_irq_gate t30_sv32_walk t31_sv32_ad t32_sv32_itpf t33_sv32_dpf t34_sv32_mega t35_sv32_perms t36_sfence t37_sv32_permrules t38_sv32_sumfetch t108_sv32_stfwd

$(B)/vlt_mmu/run_mmu: $(RTL) $(TB) | $(B) $(B)/vlt_mmu
	verilator --binary --Wall --timing -O2 -DTOPPIPE -DVRUNTIME -DTBHEX='"$(B)/p.hex"' -DCACHE_LAT=1 --Mdir $(B)/vlt_mmu -o run_mmu $(RTL) $(TB)

$(B)/vlt_mmudbg/run_mmu_dbg: $(RTL) $(TB) | $(B) $(B)/vlt_mmudbg
	verilator --binary --Wall --timing -O2 -DTOPPIPE -DSCDBG -DSCDBG2 -DTBHEX='"$(B)/p.hex"' -DCACHE_LAT=1 --Mdir $(B)/vlt_mmudbg -o run_mmu_dbg $(RTL) $(TB)

$(B)/vlt_mmudbg:
	@mkdir -p $(B)/vlt_mmudbg

mmu: $(B)/vlt_mmu/run_mmu $(B)/mmu $(B)/mmu/logs $(foreach t,$(MMU_TESTS),$(B)/$(t).bin $(B)/$(t).hex $(B)/$(t).elf) | $(B)
	@bad=0; for t in $(MMU_TESTS); do \
	  cp $(B)/$$t.hex $(B)/p.hex; \
	  ./$(B)/vlt_mmu/run_mmu > $(B)/mmu/logs/$$t.rtl.log; \
	  python3 iss/iss.py --quiet --pass --log $(B)/mmu/logs/$$t.iss.log $(B)/$$t.bin > /dev/null || bad=$$((bad+1)); \
	  python3 tools/cmp.py $(B)/mmu/logs/$$t.rtl.log $(B)/mmu/logs/$$t.iss.log || bad=$$((bad+1)); \
	  riscv64-unknown-elf-objdump -t $(B)/$$t.elf | python3 tools/mmuself.py tests/$$t.S $(B)/mmu/logs/$$t.rtl.log || bad=$$((bad+1)); \
	 done; if [ $$bad -eq 0 ]; then echo "MMU ALL PASS"; else echo "MMU $$bad FAILS"; exit 1; fi

$(B)/vlt/run_hex: $(B)/vlt/run_hex_lat$(CACHE_LAT)
	@cp -f $< $@

$(B)/vlt_mmu5/run_mmu5: $(RTL) $(TB) | $(B) $(B)/vlt_mmu5
	verilator --binary --Wall --timing -O2 -DTOPPIPE -DVRUNTIME -DTBHEX='"$(B)/p.hex"' -DCACHE_LAT=5 --Mdir $(B)/vlt_mmu5 -o run_mmu5 $(RTL) $(TB)

$(B)/vlt_mmu5:
	@mkdir -p $(B)/vlt_mmu5
$(B)/mmu5:
	@mkdir -p $(B)/mmu5
$(B)/mmu5/logs:
	@mkdir -p $(B)/mmu5/logs

mmu5: $(B)/vlt_mmu5/run_mmu5 $(B)/mmu5 $(B)/mmu5/logs $(foreach t,$(MMU_TESTS),$(B)/$(t).bin $(B)/$(t).hex $(B)/$(t).elf) | $(B)
	@bad=0; for t in $(MMU_TESTS); do \
	  cp $(B)/$$t.hex $(B)/p.hex; \
	  ./$(B)/vlt_mmu5/run_mmu5 > $(B)/mmu5/logs/$$t.rtl.log; \
	  python3 iss/iss.py --quiet --pass --log $(B)/mmu5/logs/$$t.iss.log $(B)/$$t.bin > /dev/null || bad=$$((bad+1)); \
	  python3 tools/cmp.py $(B)/mmu5/logs/$$t.rtl.log $(B)/mmu5/logs/$$t.iss.log || bad=$$((bad+1)); \
	  riscv64-unknown-elf-objdump -t $(B)/$$t.elf | python3 tools/mmuself.py tests/$$t.S $(B)/mmu5/logs/$$t.rtl.log || bad=$$((bad+1)); \
 done; if [ $$bad -eq 0 ]; then echo "MMU5 ALL PASS"; else echo "MMU5 $$bad FAILS"; exit 1; fi

um: $(UM_BINS) $(UM_HEXES) $(B)/vlt/run_hex | need_rvtests $(B)/um $(B)/um/logs
	@bad=0; \
  for n in $(UM_NAMES); do \
    cp $(B)/um/$$n.hex $(B)/p.hex; \
    ./$(B)/vlt/run_hex > $(B)/um/logs/$$n.rtl.log; \
    python3 iss/iss.py --quiet --pass --log $(B)/um/logs/$$n.iss.log $(B)/um/$$n.bin > /dev/null || bad=$$((bad+1)); \
    python3 tools/cmp.py $(B)/um/logs/$$n.rtl.log $(B)/um/logs/$$n.iss.log > /dev/null || bad=$$((bad+1)); \
  done; \
  if [ $$bad -eq 0 ]; then echo ALL UM PASS; else echo "UM TEST FAILED: $$bad errors"; exit 1; fi

mi: $(MI_BINS) $(MI_HEXES) $(B)/vlt/run_hex | need_rvtests $(B)/mi $(B)/mi/logs
	@bad=0; \
  for n in $(MI_NAMES); do \
    cp $(B)/mi/$$n.hex $(B)/p.hex; \
    ./$(B)/vlt/run_hex > $(B)/mi/logs/$$n.rtl.log; \
    python3 iss/iss.py --quiet --pass --log $(B)/mi/logs/$$n.iss.log $(B)/mi/$$n.bin > /dev/null || bad=$$((bad+1)); \
    python3 tools/cmp.py $(B)/mi/logs/$$n.rtl.log $(B)/mi/logs/$$n.iss.log > /dev/null || bad=$$((bad+1)); \
  done; \
  if [ $$bad -eq 0 ]; then echo ALL MI PASS; else echo "MI TEST FAILED: $$bad errors"; exit 1; fi

ua: $(UA_BINS) $(UA_HEXES) $(B)/vlt/run_hex | need_rvtests $(B)/ua $(B)/ua/logs
	@bad=0;   for n in $(UA_NAMES); do     cp $(B)/ua/$$n.hex $(B)/p.hex;     ./$(B)/vlt/run_hex > $(B)/ua/logs/$$n.rtl.log;     python3 iss/iss.py --quiet --pass --log $(B)/ua/logs/$$n.iss.log $(B)/ua/$$n.bin > /dev/null || bad=$$((bad+1));     python3 tools/cmp.py $(B)/ua/logs/$$n.rtl.log $(B)/ua/logs/$$n.iss.log > /dev/null || bad=$$((bad+1));   done;   if [ $$bad -eq 0 ]; then echo ALL UA PASS; else echo "UA TEST FAILED: $$bad errors"; exit 1; fi

si: $(SI_BINS) $(SI_HEXES) $(B)/vlt/run_hex | need_rvtests $(B)/si $(B)/si/logs
	@bad=0; \
  for n in $(SI_NAMES); do \
    cp $(B)/si/$$n.hex $(B)/p.hex; \
    ./$(B)/vlt/run_hex > $(B)/si/logs/$$n.rtl.log; \
    python3 iss/iss.py --quiet --pass --log $(B)/si/logs/$$n.iss.log $(B)/si/$$n.bin > /dev/null || bad=$$((bad+1)); \
    python3 tools/cmp.py $(B)/si/logs/$$n.rtl.log $(B)/si/logs/$$n.iss.log > /dev/null || bad=$$((bad+1)); \
  done; \
  if [ $$bad -eq 0 ]; then echo ALL SI PASS; else echo "SI TEST FAILED: $$bad errors"; exit 1; fi


regress: $(B)/vlt/run_hex
	@GEN_WATCH=$(if $(filter watch v2,$(CPU)),1,0) GEN_ZB=$(if $(filter v2,$(CPU)),1,0) GEN_XG=$(if $(filter v2,$(CPU)),1,0) GEN_TCM=$(if $(filter v2,$(CPU)),1,0) python3 tools/run_regress.py $(N) $(B) $(CACHE_LAT)

# Xw1game on the v2 core: the program of tools/xg_check.py (every custom-0
# op on edge-case and random operands, results used right away; the ISS
# checked against the C model in include/w1/custom_isa.h) runs on the RTL
# and is compared with the ISS.  `make CPU=v2 xg_test`
xg_test: $(B)/vlt/run_hex
	@python3 tools/xg_check.py $(B)/xg 200
	@python3 tools/bin2hex.py $(B)/xg/xg.bin $(B)/p.hex
	@./$(B)/vlt/run_hex > $(B)/xg/xg.rtl.log
	@python3 tools/cmp.py $(B)/xg/xg.rtl.log $(B)/xg/xg.iss.log > $(B)/xg/cmp.out && echo "xg_test: TEST PASSED" || { echo "xg_test: TEST FAILED"; head -5 $(B)/xg/cmp.out; exit 1; }

# ITCM / DTCM on the v2 core: tests/v2/tcm_test.S on the RTL and on the ISS
# (--tcm), every register write compared.  `make CPU=v2 tcm_test`
tcm_test: $(B)/vlt/run_hex
	@mkdir -p $(B)/tcm
	@$(CC) -march=rv32im_zicsr_zifencei -mabi=ilp32 -nostdlib -static -Wl,-N -Wl,-Ttext=0 -o $(B)/tcm/tcm.elf tests/v2/tcm_test.S
	@$(OC) -O binary $(B)/tcm/tcm.elf $(B)/tcm/tcm.bin
	@python3 tools/bin2hex.py $(B)/tcm/tcm.bin $(B)/p.hex
	@./$(B)/vlt/run_hex > $(B)/tcm/tcm.rtl.log
	@python3 iss/iss.py --quiet --tcm --log $(B)/tcm/tcm.iss.log $(B)/tcm/tcm.bin > /dev/null || true
	@python3 tools/cmp.py $(B)/tcm/tcm.rtl.log $(B)/tcm/tcm.iss.log > $(B)/tcm/cmp.out && echo "tcm_test: TEST PASSED" || { echo "tcm_test: TEST FAILED"; head -5 $(B)/tcm/cmp.out; exit 1; }

# The platform check: the SoC built without the platform ID
# (-DW1_NO_PLATFORM_ID) must stop in the boot ROM (tests/soc/platform.inc)
# and, with a ROM that skips that check, in Zephyr's start-up
# (zephyr/soc/watch1/w1/soc.c), running nothing else.  `make platform_guard_test`
SGT := $(B)/platform_guard
platform_guard_test: $(B)/soc/soc_selftest.hex
	@mkdir -p $(SGT)
	@$(MAKE) --no-print-directory B=$(B) zephyr_test_selftest_only > /dev/null
	verilator --binary --Wall --timing -O2 -DW1_NO_PLATFORM_ID -DROM_HEX='"$(B)/soc/soc_selftest.hex"' \
	  -DPASS_STR='"__________/"' -DMAX_CYCLES=2000000 --Mdir $(SGT)/rom -o soc_tb \
	  $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
	./$(SGT)/rom/soc_tb > $(SGT)/rom.log
	@grep -q "TEST PASSED" $(SGT)/rom.log && grep -q "platform check failed" $(SGT)/rom.log && ! grep -q "W1 SoC" $(SGT)/rom.log \
	  && echo "platform_guard_test: the boot ROM stops" || { echo "platform_guard_test: ROM FAILED"; tail -5 $(SGT)/rom.log; exit 1; }
	$(CC) $(CCFLAGS) -DW1_TEST_SKIP_ROM_CHECK -nostdlib -T tests/soc/soc.ld -Wl,-m,elf32lriscv -o $(SGT)/boot_ram_skip.elf tests/soc/boot_ram.S
	riscv64-unknown-elf-objcopy -O binary $(SGT)/boot_ram_skip.elf $(SGT)/boot_ram_skip.bin
	python3 tools/bin2hex.py $(SGT)/boot_ram_skip.bin $(SGT)/boot_ram_skip.hex
	verilator --binary --Wall --timing -O2 -DW1_NO_PLATFORM_ID -DROM_HEX='"$(SGT)/boot_ram_skip.hex"' \
	  -DRAM_HEX='"$(B)/zephyr/w1_selftest.hex"' -DRAM_WORDS=$$(wc -l < $(B)/zephyr/w1_selftest.hex) \
	  -DPASS_STR='"__________/"' -DMAX_CYCLES=6000000 --Mdir $(SGT)/zephyr -o zsim \
	  $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
	./$(SGT)/zephyr/zsim > $(SGT)/zephyr.log
	@grep -q "TEST PASSED" $(SGT)/zephyr.log && grep -q "platform check failed" $(SGT)/zephyr.log && ! grep -q "W1 ZEPHYR PASS" $(SGT)/zephyr.log \
	  && echo "platform_guard_test: Zephyr stops" || { echo "platform_guard_test: ZEPHYR FAILED"; tail -5 $(SGT)/zephyr.log; exit 1; }
	@echo "platform_guard_test: TEST PASSED"
.PHONY: zephyr_test_selftest_only
zephyr_test_selftest_only: $(B)/soc/boot_ram.hex
	@mkdir -p $(B)/zephyr
	$(call zephyr_run,zephyr/apps/w1_selftest,w1_selftest,W1 ZEPHYR PASS,20000000)

# The platform ID in custom read-only CSR 0xFC0: tests/v2/platform_id_test.S
# on the RTL and the ISS, every register write compared.  `make CPU=v2 platform_id_test`
platform_id_test: $(B)/vlt/run_hex
	@mkdir -p $(B)/pid
	@$(CC) -march=rv32im_zicsr_zifencei -mabi=ilp32 -nostdlib -static -Wl,-N -Wl,-Ttext=0 -o $(B)/pid/pid.elf tests/v2/platform_id_test.S
	@$(OC) -O binary $(B)/pid/pid.elf $(B)/pid/pid.bin
	@python3 tools/bin2hex.py $(B)/pid/pid.bin $(B)/p.hex
	@./$(B)/vlt/run_hex > $(B)/pid/pid.rtl.log
	@python3 iss/iss.py --quiet --log $(B)/pid/pid.iss.log $(B)/pid/pid.bin > /dev/null || true
	@python3 tools/cmp.py $(B)/pid/pid.rtl.log $(B)/pid/pid.iss.log > $(B)/pid/cmp.out || { echo "platform_id_test: TEST FAILED"; head -5 $(B)/pid/cmp.out; exit 1; }
	@grep -qi "5ea15ea1" $(B)/pid/pid.rtl.log && echo "platform_id_test: TEST PASSED" || { echo "platform_id_test: wrong ID"; exit 1; }

# Zba / Zbb on the v2 core: the program of tools/zb_check.py (every op on
# edge-case and random operands, its ISS results checked against spike) runs
# on the RTL and is compared with the ISS.  `make CPU=v2 zb_test`
zb_test: $(B)/vlt/run_hex
	@python3 tools/zb_check.py $(B)/zb 100
	@python3 tools/bin2hex.py $(B)/zb/zb.bin $(B)/p.hex
	@./$(B)/vlt/run_hex > $(B)/zb/zb.rtl.log
	@python3 tools/cmp.py $(B)/zb/zb.rtl.log $(B)/zb/zb.iss.log > $(B)/zb/cmp.out && echo "zb_test: TEST PASSED" || { echo "zb_test: TEST FAILED"; head -5 $(B)/zb/cmp.out; exit 1; }

TB_MMIO := tb/run_mmio.sv
M7_NAMES := hello fib sort matmul bench
M7_CFLAGS := $(CCFLAGS) -O2 -fno-plt -fno-stack-protector -Iprograms
M7_HEXS := $(foreach n,$(M7_NAMES),$(B)/m7/$(n).hex)

$(B)/m7:
	@mkdir -p $(B)/m7

$(B)/m7/crt0.o: programs/crt0.S | $(B)/m7
	$(CC) $(CCFLAGS) -c $< -o $@

$(B)/m7/%.o: programs/%.c | $(B)/m7
	$(CC) $(M7_CFLAGS) -c $< -o $@

$(B)/m7/%.elf: $(B)/m7/%.o $(B)/m7/crt0.o tools/m7.ld | $(B)/m7
	$(CC) $(M7_CFLAGS) -nostdlib -nostartfiles -Wl,-Ttools/m7.ld -Wl,-m,elf32lriscv -o $@ $(B)/m7/crt0.o $<

$(B)/m7/%.bin: $(B)/m7/%.elf | $(B)/m7
	$(OC) -O binary $< $@

$(B)/m7/%.hex: $(B)/m7/%.bin | $(B)/m7
	python3 tools/bin2hex.py $< $@

$(B)/vlt/run_mmio_lat$(CACHE_LAT): $(RTL) $(TB_MMIO) | $(B)/vlt
	verilator --binary --Wall --timing -O2 -DTOPPIPE -DVRUNTIME -DCACHE_LAT=$(CACHE_LAT) --Mdir $(B)/vlt -o run_mmio_lat$(CACHE_LAT) $(RTL) $(TB_MMIO)

$(B)/vlt/run_mmio: $(B)/vlt/run_mmio_lat$(CACHE_LAT)
	@cp -f $< $@

m7: $(B)/vlt/run_mmio $(M7_HEXS)
	@bad=0; mkdir -p $(B)/m7/logs; for n in $(M7_NAMES); do cp $(B)/m7/$$n.hex $(B)/m7/p.hex; ./$(B)/vlt/run_mmio > $(B)/m7/logs/$$n.out; grep -q PASS $(B)/m7/logs/$$n.out > /dev/null || bad=$$((bad+1)); done; if [ $$bad -eq 0 ]; then echo ALL M7 PASS; else echo "M7 TEST FAILED: $$bad errors"; exit 1; fi

# --- CoreMark (EEMBC) on the Doom-configuration CPU (16+16 KB caches, CACHE_LAT=5) ---
# COREMARK_DIR: an upstream checkout of https://github.com/eembc/coremark (port files in bench/coremark).
COREMARK_DIR ?= ../../downloads/coremark
CM_ITER ?= 700
CM_OPT ?= -O2 -funroll-all-loops -finline-limit=600
CM_SRCS := $(addprefix $(COREMARK_DIR)/,core_list_join.c core_main.c core_matrix.c core_state.c core_util.c) \
           bench/coremark/core_portme.c bench/coremark/ee_printf.c bench/coremark/cvt.c
# the v2 core has Zba / Zbb (a later -march wins)
CM_MARCH := $(if $(filter v2,$(CPU)),-march=rv32im_zba_zbb_zicsr)
CM_FLAGS := $(CCFLAGS) $(CM_MARCH) $(CM_OPT) -DITERATIONS=$(CM_ITER) -DPERFORMANCE_RUN=1 -DFLAGS_STR='"$(CM_OPT)"'

$(B)/bench:
	@mkdir -p $(B)/bench

# CM_TCM=stack: CoreMark's stack (its data: MEM_METHOD STACK) in the DTCM;
# CM_TCM=all: that, and its hot functions in the ITCM (placed by the linker,
# doom/ld_tcm.ld; the benchmark sources are unchanged). v2 core only.
CM_TCM ?=
CM_LD  := $(if $(CM_TCM),doom/ld_tcm.ld,doom/ld.ld)
# CM_ITCM_FUNCS: the functions CM_TCM=all puts in the ITCM (8 KB; sizes at
# the default flags: list 2.5 KB, state 2.4 KB, crcu32 1.0 KB, iterate,
# crc16, crcu16 0.5 KB each, matrix 5.3 KB)
CM_ITCM_FUNCS ?= core_bench_list core_bench_state crcu32 crcu16 crc16 iterate
CM_DTCM_STACK := -Wl,--defsym=W1_DTCM_STACK=1
CM_TCMFLAGS := $(if $(CM_TCM),-DW1_HAVE_TCM=1 -Iinclude $(CM_DTCM_STACK) -L$(B)/bench) $(if $(filter all,$(CM_TCM)),-ffunction-sections)
$(B)/bench/coremark.elf: $(CM_SRCS) bench/coremark/core_portme.h doom/crt0_rv32.S doom/exit_rv.S $(CM_LD) | $(B)/bench
	@echo '$(if $(filter all,$(CM_TCM)),*($(addprefix .text.,$(CM_ITCM_FUNCS))))' > $(B)/bench/itcm_text.ld
	$(CC) $(CM_FLAGS) $(CM_TCMFLAGS) -static -nostartfiles -T $(CM_LD) -Wl,-m,elf32lriscv --specs=picolibc.specs -I bench/coremark -I $(COREMARK_DIR) -o $@ doom/crt0_rv32.S doom/exit_rv.S $(CM_SRCS)

$(B)/bench/coremark.bin: $(B)/bench/coremark.elf
	$(OC) -O binary $< $@

$(B)/bench/coremark.hex: $(B)/bench/coremark.bin
	python3 tools/bin2hex.py $< $@

$(B)/vlt_bench/run_bench: $(RTL) tb/run_doom.sv tb/bench_main.cpp | $(B)
	verilator --cc --exe --Wall -O3 --x-assign fast --x-initial fast -DDOOM_BIG -DCACHE_LAT=5 -DTOPPIPE $(VDEFS) --top-module run_doom --Mdir $(B)/vlt_bench -o run_bench $(RTL) tb/run_doom.sv $(CURDIR)/tb/bench_main.cpp
	$(MAKE) -C $(B)/vlt_bench -f Vrun_doom.mk OPT_FAST="-O3" run_bench -j 4

coremark: need_coremark $(B)/vlt_bench/run_bench $(B)/bench/coremark.hex
	@./$(B)/vlt_bench/run_bench $(B)/bench/coremark.hex | tee $(B)/bench/coremark.out
	@python3 tools/coremark_score.py $(B)/bench/coremark.out

# --- Xw1ai: int8 keyword-spotting network (bench/ai/kws.c) as plain C and
# with DOT4, 1 and 5 inferences each: the difference over 4 is the cost of
# one inference. Both builds must print the same checksum.  `make CPU=v2 aibench`
$(B)/bench/kws_%.elf: bench/ai/kws.c include/w1/custom_isa.h doom/crt0_rv32.S doom/exit_rv.S | $(B)/bench
	$(CC) $(PHYS_FLAGS) $(if $(findstring dot,$*),-DUSE_DOT4) -DREPS=$(lastword $(subst _, ,$*)) -o $@ doom/crt0_rv32.S doom/exit_rv.S $<
$(B)/bench/kws_%.hex: $(B)/bench/kws_%.elf
	$(OC) -O binary $< $(B)/bench/kws_$*.bin && python3 tools/bin2hex.py $(B)/bench/kws_$*.bin $@
.PHONY: aibench
aibench: $(B)/vlt_bench/run_bench $(B)/bench/kws_c_1.hex $(B)/bench/kws_c_5.hex $(B)/bench/kws_dot_1.hex $(B)/bench/kws_dot_5.hex
	@for v in c_1 c_5 dot_1 dot_5; do ./$(B)/vlt_bench/run_bench $(B)/bench/kws_$$v.hex > $(B)/bench/kws_$$v.out; done
	@cyc() { grep -o 'cycles=[0-9]*' $(B)/bench/kws_$$1.out | cut -d= -f2; }; \
	c=$$(( ($$(cyc c_5) - $$(cyc c_1)) / 4 )); d=$$(( ($$(cyc dot_5) - $$(cyc dot_1)) / 4 )); \
	for v in c_5 dot_5; do echo "$$v: $$(grep -o 'KWS.*' $(B)/bench/kws_$$v.out)"; done; \
	echo "one inference: plain C $$c cycles ($$((c / 75)) us at 75 MHz), DOT4 $$d cycles ($$((d / 75)) us): $$((c * 10 / d / 10)).$$((c * 10 / d % 10))x"; \
	[ "$$(grep -o 'sum=[0-9a-f]*' $(B)/bench/kws_c_5.out)" = "$$(grep -o 'sum=[0-9a-f]*' $(B)/bench/kws_dot_5.out)" ] \
	  && echo "aibench: checksums match" || { echo "aibench: CHECKSUM MISMATCH"; exit 1; }

# --- the trained voice model (docs/watch1/AI.md). `make kws_model
# KWS_DATA=DIR` trains it on Speech Commands v0.02 (tools/kws_train.py,
# numpy) and writes bench/ai/model/ (the int8 network and 24 test clips,
# checked in) plus the PC accuracy over the whole test split. `make CPU=v2
# kws_test` runs the checked-in model on the core, plain C and with DOT4:
# both must classify the 24 clips exactly as the PC build of the same code.
KWS_DATA ?= $(HOME)/tools/dl/speech_commands/x
KWSM := bench/ai/model
.PHONY: kws_model kws_test
kws_model:
	@mkdir -p $(B)/kws
	python3 -I tools/kws_train.py $(KWS_DATA) $(B)/kws | tee $(B)/kws/train.log
	python3 tools/kws_export.py $(B)/kws $(B)/kws
	@mkdir -p $(KWSM) && cp $(B)/kws/kws_model.bin $(B)/kws/report.txt $(KWSM)/
	python3 -c "import numpy as n; x=n.load('$(B)/kws/test_x.npy'); y=n.load('$(B)/kws/test_y.npy'); \
	  i=[k for c in range(12) for k in n.nonzero(y==c)[0][:2]]; n.savez('$(KWSM)/clips.npz', x=x[i], y=y[i])"
	cc -O2 -Wall -DKWS_TRAINED -DKWS_HOST -I$(B)/kws -o $(B)/kws/kws_host bench/ai/kws.c
	./$(B)/kws/kws_host $(B)/kws/kws_test.bin | tee $(KWSM)/host_accuracy.txt
$(B)/kws/kws_model.h: $(KWSM)/kws_model.bin $(KWSM)/clips.npz tools/kws_export.py
	@mkdir -p $(B)/kws
	python3 -c "import numpy as n; d=n.load('$(KWSM)/clips.npz'); n.save('$(B)/kws/clips_x.npy', d['x']); n.save('$(B)/kws/clips_y.npy', d['y'])"
	python3 tools/kws_export.py $(KWSM) $(B)/kws --clips $(B)/kws/clips_x.npy $(B)/kws/clips_y.npy
$(B)/bench/kwst_%.elf: bench/ai/kws.c $(B)/kws/kws_model.h include/w1/custom_isa.h doom/crt0_rv32.S doom/exit_rv.S | $(B)/bench
	$(CC) $(PHYS_FLAGS) -DKWS_TRAINED -I$(B)/kws $(if $(findstring dot,$*),-DUSE_DOT4) -o $@ doom/crt0_rv32.S doom/exit_rv.S $<
$(B)/bench/kwst_%.hex: $(B)/bench/kwst_%.elf
	$(OC) -O binary $< $(B)/bench/kwst_$*.bin && python3 tools/bin2hex.py $(B)/bench/kwst_$*.bin $@
kws_test: $(B)/vlt_bench/run_bench $(B)/bench/kwst_c.hex $(B)/bench/kwst_dot.hex $(B)/kws/kws_model.h
	cc -O2 -Wall -DKWS_TRAINED -DKWS_HOST -DKWS_CLIPS_ONLY -I$(B)/kws -o $(B)/kws/kws_clips_host bench/ai/kws.c
	./$(B)/kws/kws_clips_host > $(B)/kws/clips_host.out
	@for v in c dot; do ./$(B)/vlt_bench/run_bench $(B)/bench/kwst_$$v.hex > $(B)/bench/kwst_$$v.out; done
	@grep -o 'KWS trained.*' $(B)/bench/kwst_c.out $(B)/bench/kwst_dot.out
	@grep -o 'KWS .*' $(B)/kws/clips_host.out > $(B)/kws/clips_host.txt
	@for v in c dot; do grep -o 'KWS .*' $(B)/bench/kwst_$$v.out > $(B)/kws/clips_$$v.txt; \
	  cmp -s $(B)/kws/clips_$$v.txt $(B)/kws/clips_host.txt || { echo "kws_test: core ($$v) and PC differ"; exit 1; }; done
	@echo "kws_test: TEST PASSED (core plain C, core DOT4 and PC agree on every clip)"

# `make kws_model22`: the same network with the digits (22 classes: the 10
# words, zero to nine, silence, unknown) for commands such as a timer's
# minutes; into bench/ai/model22 (the model and two test clips a class, in
# the plain clips.bin the firmware builds read). The ESP32 firmware builds it
# in (esp32/src/voice.c). `make kws_lib_test`: common/w1kws/w1_kws.c, the
# network for any processor, on the PC against the int8 model in numpy:
# every score of every clip must be equal, for both models.
KWSM22 := bench/ai/model22
.PHONY: kws_model22 kws_lib_test
kws_model22:
	@mkdir -p $(B)/kws22 $(KWSM22)
	python3 -I tools/kws_train.py $(KWS_DATA) $(B)/kws22 --digits | tee $(B)/kws22/train.log
	@$(MAKE) --no-print-directory B=$(B) kws_model22_files
kws_model22_files:
	cp $(B)/kws22/kws_model.bin $(B)/kws22/report.txt $(KWSM22)/
	python3 -c "import numpy as n; x=n.load('$(B)/kws22/test_x.npy'); y=n.load('$(B)/kws22/test_y.npy'); \
	  i=[k for c in range(int(y.max()) + 1) for k in n.nonzero(y==c)[0][:2]]; \
	  open('$(KWSM22)/clips.bin','wb').write(n.array([len(i)],n.int32).tobytes()+x[i].astype(n.int8).tobytes()+y[i].astype(n.uint8).tobytes())"
kws_lib_test:
	@mkdir -p $(B)/kwslib
	@for m in model model22; do d=bench/ai/$$m; \
	  python3 -c "import numpy as n; d=n.load('$$d/clips.npz'); \
	    open('$(B)/kwslib/$$m.bin','wb').write(n.array([len(d['y'])],n.int32).tobytes()+d['x'].astype(n.int8).tobytes()+d['y'].astype(n.uint8).tobytes())" 2>/dev/null || cp $$d/clips.bin $(B)/kwslib/$$m.bin; \
	  python3 tools/kws_c_model.py $$d/kws_model.bin $(B)/kwslib/$$m.c kws_test_model --clips $(B)/kwslib/$$m.bin > /dev/null && \
	  cc -std=c11 -O2 -Wall -Wextra -Werror -Icommon/w1kws -o $(B)/kwslib/$$m tests/kws/w1kws_main.c common/w1kws/w1_kws.c $(B)/kwslib/$$m.c && \
	  python3 -c "import numpy as n,sys; b=open('$(B)/kwslib/$$m.bin','rb').read(); k=int(n.frombuffer(b,n.int32,1)[0]); \
	    n.save('$(B)/kwslib/$$m.x.npy', n.frombuffer(b,n.int8,k*496,4).reshape(k,496)); n.save('$(B)/kwslib/$$m.y.npy', n.frombuffer(b,n.uint8,k,4+k*496))" && \
	  python3 tests/kws/test_w1kws.py $$d/kws_model.bin $(B)/kwslib/$$m $(B)/kwslib/$$m.x.npy $(B)/kwslib/$$m.y.npy | head -1 || exit 1; done
	@echo "kws_lib_test: TEST PASSED"

# `make kws_mfcc_test`: the watch's C front end (common/w1kws/w1_mfcc.c)
# against the numpy features the model learned on, 600 test clips (needs
# the dataset in KWS_DATA).
.PHONY: kws_mfcc_test
kws_mfcc_test:
	@mkdir -p $(B)/kws
	cc -std=c11 -O2 -Wall -Wextra -Werror -Icommon/w1kws -o $(B)/kws/mfcc_main tests/kws/mfcc_main.c common/w1kws/w1_mfcc.c -lm
	python3 -I tests/kws/test_mfcc.py $(KWS_DATA) $(B)/kws/mfcc_main 600

# --- Xw1game physics micro-benchmark (bench/physics): the same particle
# simulation as plain C and with the custom instructions; both checksums
# must match.  `make CPU=v2 physbench` ---
PHYS_FLAGS = $(CCFLAGS) $(CM_MARCH) -O2 -Iinclude -static -nostartfiles -T doom/ld.ld -Wl,-m,elf32lriscv --specs=picolibc.specs
$(B)/bench/phys_c.elf: bench/physics/physics.c include/w1/custom_isa.h doom/crt0_rv32.S doom/exit_rv.S | $(B)/bench
	$(CC) $(PHYS_FLAGS) -o $@ doom/crt0_rv32.S doom/exit_rv.S $<
$(B)/bench/phys_xg.elf: bench/physics/physics.c include/w1/custom_isa.h doom/crt0_rv32.S doom/exit_rv.S | $(B)/bench
	$(CC) $(PHYS_FLAGS) -DUSE_XGAME -o $@ doom/crt0_rv32.S doom/exit_rv.S $<
$(B)/bench/phys_c_tcm.elf: bench/physics/physics.c include/w1/custom_isa.h include/w1/tcm.h doom/ld_tcm.ld doom/crt0_rv32.S doom/exit_rv.S | $(B)/bench
	@: > $(B)/bench/itcm_text.ld
	$(CC) $(subst doom/ld.ld,doom/ld_tcm.ld,$(PHYS_FLAGS)) -L$(B)/bench -DW1_HAVE_TCM=1 -o $@ doom/crt0_rv32.S doom/exit_rv.S $<
$(B)/bench/phys_xg_tcm.elf: bench/physics/physics.c include/w1/custom_isa.h include/w1/tcm.h doom/ld_tcm.ld doom/crt0_rv32.S doom/exit_rv.S | $(B)/bench
	@: > $(B)/bench/itcm_text.ld
	$(CC) $(subst doom/ld.ld,doom/ld_tcm.ld,$(PHYS_FLAGS)) -L$(B)/bench -DW1_HAVE_TCM=1 -DUSE_XGAME -o $@ doom/crt0_rv32.S doom/exit_rv.S $<
$(B)/bench/phys_%.hex: $(B)/bench/phys_%.elf
	$(OC) -O binary $< $(B)/bench/phys_$*.bin && python3 tools/bin2hex.py $(B)/bench/phys_$*.bin $@
.PHONY: physbench
physbench: $(B)/vlt_bench/run_bench $(B)/bench/phys_c.hex $(B)/bench/phys_xg.hex $(B)/bench/phys_c_tcm.hex $(B)/bench/phys_xg_tcm.hex
	@for v in c xg c_tcm xg_tcm; do ./$(B)/vlt_bench/run_bench $(B)/bench/phys_$$v.hex > $(B)/bench/phys_$$v.out; \
	  echo "$$v: $$(grep -o 'PHYSICS sum=[0-9a-f]*' $(B)/bench/phys_$$v.out) $$(grep -o 'cycles=[0-9]* insns=[0-9]*' $(B)/bench/phys_$$v.out)"; done
	@[ $$(cat $(B)/bench/phys_*.out | grep -o 'sum=[0-9a-f]*' | sort -u | wc -l) = 1 ] && echo "physbench: checksums match" || { echo "physbench: CHECKSUM MISMATCH"; exit 1; }

# --- FreeRTOS demo on the same CPU configuration as Doom and CoreMark (stock port) ---
RTOS_PORT_DIR := $(FREERTOS_DIR)/portable/GCC/RISC-V
RTOS_CHIP_DIR := $(RTOS_PORT_DIR)/chip_specific_extensions/RISCV_MTIME_CLINT_no_extensions
RTOS_SRCS := $(addprefix $(FREERTOS_DIR)/,tasks.c queue.c list.c timers.c portable/MemMang/heap_4.c) \
             $(RTOS_PORT_DIR)/port.c os/freertos/main.c
RTOS_FLAGS := $(CCFLAGS) -O2 -I os/freertos -I $(RTOS_PORT_DIR) -I $(RTOS_CHIP_DIR) -I $(FREERTOS_DIR)/include
RTOS_ASM_FLAGS := $(CCFLAGS) -O2 -I $(RTOS_PORT_DIR) -I $(RTOS_CHIP_DIR) -I $(FREERTOS_DIR)/include

need_freertos:
	@[ -f $(FREERTOS_DIR)/tasks.c ] || { echo "FreeRTOS not found at $(FREERTOS_DIR): run 'make deps' or pass FREERTOS_DIR=path/to/FreeRTOS-Kernel" >&2; exit 1; }

$(B)/bench/portASM.o: $(RTOS_PORT_DIR)/portASM.S $(RTOS_CHIP_DIR)/freertos_risc_v_chip_specific_extensions.h | $(B)/bench
	$(CC) $(RTOS_ASM_FLAGS) -c $< -o $@

$(B)/bench/freertos.elf: $(RTOS_SRCS) $(B)/bench/portASM.o $(RTOS_PORT_DIR)/portASM.S $(RTOS_PORT_DIR)/portmacro.h $(RTOS_CHIP_DIR)/freertos_risc_v_chip_specific_extensions.h os/freertos/crt0.S os/freertos/FreeRTOSConfig.h doom/exit_rv.S doom/ld.ld | $(B)/bench
	$(CC) $(RTOS_FLAGS) -static -nostartfiles -T doom/ld.ld -Wl,-m,elf32lriscv --specs=picolibc.specs -o $@ os/freertos/crt0.S doom/exit_rv.S $(B)/bench/portASM.o $(RTOS_SRCS)

$(B)/bench/freertos.bin: $(B)/bench/freertos.elf
	$(OC) -O binary $< $@

$(B)/bench/freertos.hex: $(B)/bench/freertos.bin
	python3 tools/bin2hex.py $< $@

freertos: need_freertos $(B)/vlt_bench/run_bench $(B)/bench/freertos.hex
	@./$(B)/vlt_bench/run_bench $(B)/bench/freertos.hex 400000000 | tee $(B)/bench/freertos.out
	@grep -q "^FREERTOS PASS" $(B)/bench/freertos.out || { echo "FREERTOS TEST FAILED" >&2; exit 1; }

# --- Linux platform: 64MB RAM, UART 16550 at 0x1000_0000, CLINT at 0x0200_0000 ---
LINUX_KERNEL_BIN ?= ../../build-linux/nommu/images/vmlinux.bin
KERNEL_SHA256 ?= 2bdaf20814e28e45ac315fc7db5cadd079dfeecfe99e9f06691772ee77aaf0bd
LINUX_ROOTFS_BIN ?= ../../build-linux/nommu/images/rootfs.cpio
ROOTFS_SHA256 ?= 6f4a9e7321da671910520379cabf9ef57a2751da01c4965ff7529d21f84a9c9a
BR_ROOT ?= ../../downloads/buildroot-2025.02.19
BR_OUT ?= ../../build-linux/nommu
BR_DEFCONFIG ?= linux/configs/qemu_riscv32_nommu_virt_defconfig
LINUX_CKPT_FILE ?= $(B)/linux_ckpt.bin
LINUX_CKPT_SAVE_CYCLE ?= 85000000
LINUX_CKPT_LATER_CYCLE ?= 90000000
LINUX_CKPT_HASH ?= $(shell sha256sum $(RTL) tb/run_linux.sv tb/run_linux.cpp linux/vmlinux.bin linux/linux.dtb | sha256sum | cut -d' ' -f1)
LINUX_DBG_CYCLES ?= 150000000
LINUX_SHELL_CYCLES ?= 800000000
LINUX_SIM_CYCLES ?= 3000000000
LINUX_STUCK_LIMIT ?= 25000
linux:
	@mkdir -p linux $(B)/linux
$(B)/linux/logs:
	@mkdir -p $@
linux/linux.dtb: rtl/linux.dts linux | $(B)
	@mkdir -p linux
	@dtc -I dts -O dtb -o linux/linux.dtb rtl/linux.dts
linux/vmlinux.bin: linux | $(B)
	@if [ ! -f linux/vmlinux.bin ]; then cp $(LINUX_KERNEL_BIN) linux/vmlinux.bin; fi
linux/rootfs_unfiltered.cpio: linux | $(B)
	@if [ ! -f linux/rootfs_unfiltered.cpio ]; then cp $(LINUX_ROOTFS_BIN) linux/rootfs_unfiltered.cpio; fi
linux/rootfs.cpio: linux/rootfs_unfiltered.cpio linux | $(B)
	@python3 tools/rootfs_drop_network.py linux/rootfs_unfiltered.cpio linux/rootfs.cpio etc/init.d/S40network
linux/linux_initrd.dtb: linux/linux_initrd.dts linux | $(B)
	@mkdir -p linux
	@dtc -I dts -O dtb -o linux/linux_initrd.dtb linux/linux_initrd.dts
linux_rebuild_kernel: linux | $(BR_OUT)
	$(MAKE) -C $(BR_ROOT) O=$(BR_OUT) defconfig BR2_DEFCONFIG=$(CURDIR)/$(BR_DEFCONFIG)
	$(MAKE) -C $(BR_ROOT) O=$(BR_OUT) linux
	@mkdir -p linux $(B)
	@cp $(BR_OUT)/images/vmlinux.bin $(B)/linux_kernel_rebuilt.bin
	@python3 tools/kernel_disable_embedded_initramfs.py $(B)/linux_kernel_rebuilt.bin linux/vmlinux.bin
	@cp $(BR_OUT)/images/rootfs.cpio linux/rootfs_unfiltered.cpio
	@python3 tools/rootfs_drop_network.py linux/rootfs_unfiltered.cpio linux/rootfs.cpio etc/init.d/S40network
	@sha256sum linux/vmlinux.bin linux/rootfs.cpio
	@echo "Expected KERNEL_SHA256=$(KERNEL_SHA256) ROOTFS_SHA256=$(ROOTFS_SHA256)"

linux_pinned_kernel: linux | $(B)
	@mkdir -p linux $(B)
	@python3 tools/git_blob_to_file.py 09a6ad3 $(B)/linux_kernel_blob.bin
	@python3 tools/kernel_disable_embedded_initramfs.py $(B)/linux_kernel_blob.bin linux/vmlinux.bin
	@sha256sum linux/vmlinux.bin
	@echo "Recovered pinned kernel for KERNEL_SHA256=$(KERNEL_SHA256)"

linux_pinned_rootfs: linux | $(B)
	@mkdir -p linux $(B)
	@python3 tools/git_blob_to_file.py HEAD:linux/rootfs.cpio $(B)/linux_rootfs_blob.bin
	@cp $(B)/linux_rootfs_blob.bin linux/rootfs.cpio
	@sha256sum linux/rootfs.cpio
	@echo "Recovered pinned rootfs for ROOTFS_SHA256=$(ROOTFS_SHA256)"

linux/gate.txt: linux/configs/gate-symbols.map linux | $(B)
	@mkdir -p linux
	@python3 tools/linux_gate.py linux/configs/gate-symbols.map linux/gate.txt
$(B)/vlt_linux/run_linux: $(RTL) tb/run_linux.sv tb/run_linux.cpp | linux
	verilator --cc --exe --Wall -O3 --x-assign fast --x-initial fast $(MT_DEFINE) -DLINUX -DCACHE_LAT=1 --top-module run_linux --Mdir $(B)/vlt_linux -o run_linux $(RTL) tb/run_linux.sv $(CURDIR)/tb/run_linux.cpp
	$(MAKE) -C $(B)/vlt_linux -f Vrun_linux.mk OPT_FAST="-O3" run_linux -j 4

$(B)/vlt_linux_dbg/run_linux: $(RTL) tb/run_linux.sv tb/run_linux.cpp | linux
	verilator --cc --exe --Wall -O3 --x-assign fast --x-initial fast $(MT_DEFINE) -DLINUX -DCACHE_LAT=1 -DLINUX_DEBUG --top-module run_linux --Mdir $(B)/vlt_linux_dbg -o run_linux $(RTL) tb/run_linux.sv $(CURDIR)/tb/run_linux.cpp
	$(MAKE) -C $(B)/vlt_linux_dbg -f Vrun_linux.mk OPT_FAST="-O3 -DLINUX_DEBUG" run_linux -j 4

linux_sim_dbg: $(B)/vlt_linux_dbg/run_linux | linux linux/linux.dtb linux_pinned_kernel $(B)/linux/logs
	@ok=1; for f in linux/vmlinux.bin linux/linux.dtb; do if [ ! -s $$f ]; then echo "Linux test input missing: $$f"; ok=0; fi; done; if [ $$ok -ne 1 ]; then echo "Recover the pinned kernel with make linux_pinned_kernel, rebuild from the committed Buildroot recipe with make linux_rebuild_kernel, or download linux/vmlinux.bin and linux/linux.dtb from the GitHub Release asset for KERNEL_SHA256 $(KERNEL_SHA256)."; exit 1; fi
	@sha256sum linux/vmlinux.bin | grep -q $(KERNEL_SHA256) || { echo "LINUX DEBUG BOOT TEST FAILED: kernel sha256 mismatch (expected $(KERNEL_SHA256))" >&2; exit 1; }
	@mkdir -p $(B)/linux/logs; ./$(B)/vlt_linux_dbg/run_linux linux/vmlinux.bin linux/linux.dtb 90000000 prompt | tee $(B)/linux/logs/boot_dbg.out

# Independent retire-trace replay checker. Run it after linux_sim_dbg (or after
# linux_dbg_initrd by editing the kernel/dtb inputs/log); it must use the same
# vmlinux.bin, dtb and dtb_addr that produced build/linux/cpu_retire.bin. The
# runner prints the load address as `dtb=xxxxxxxx` in its final #LINUX line.
linux_trace_check: linux_sim_dbg | linux linux/linux.dtb linux_pinned_kernel $(B)/linux/logs
	@mkdir -p $(B)/linux/logs
	@sha256sum linux/vmlinux.bin | grep -q $(KERNEL_SHA256) || { echo "linux_trace_check: kernel sha256 mismatch (expected $(KERNEL_SHA256))" >&2; exit 1; }
	@DTB=`grep -o 'dtb=[0-9a-f]\{8\}' $(B)/linux/logs/boot_dbg.out | tail -n 1 | cut -d= -f 2`; \
	 [ -n "$$DTB" ] || { echo "linux_trace_check: no dtb=xxxxxxxx address found in $(B)/linux/logs/boot_dbg.out" >&2; exit 1; }; \
	 echo "linux_trace_check: using kernel linux/vmlinux.bin, dtb linux/linux.dtb, dtb_addr $$DTB"; \
	 python3 tools/trace_replay_check.py build/linux/cpu_retire.bin linux/vmlinux.bin linux/linux.dtb "$$DTB" 30 | tee $(B)/linux/logs/trace_replay_check.out

linux_sim: $(B)/vlt_linux/run_linux linux/gate.txt | linux linux/linux.dtb linux_pinned_kernel $(B)/linux/logs
	@ok=1; for f in linux/vmlinux.bin linux/linux.dtb; do if [ ! -s $$f ]; then echo "Linux test input missing: $$f"; ok=0; fi; done; if [ $$ok -ne 1 ]; then echo "Recover the pinned kernel with make linux_pinned_kernel or rebuild from the committed Buildroot recipe with make linux_rebuild_kernel; linux/linux.dtb is generated by make linux/linux.dtb."; exit 1; fi
	@sha256sum linux/vmlinux.bin | grep -q $(KERNEL_SHA256) || { echo "LINUX L3 TEST FAILED: kernel sha256 mismatch (expected $(KERNEL_SHA256)); regenerate with make linux_pinned_kernel or make linux_rebuild_kernel" >&2; exit 1; }
	./$(B)/vlt_linux/run_linux linux/vmlinux.bin linux/linux.dtb 6000000 platform | tee $(B)/linux/logs/boot.out
	@grep -q "^#STOP platform" $(B)/linux/logs/boot.out || { echo "LINUX L3 PLATFORM BOOT TEST FAILED" >&2; exit 1; }
	@grep -q "#GATE start_kernel " $(B)/linux/logs/boot.out || { echo "LINUX L3 TEST FAILED: start_kernel not reached" >&2; exit 1; }
	@grep -q "#GATE kernel_init " $(B)/linux/logs/boot.out || { echo "LINUX L3 TEST FAILED: kernel_init not reached" >&2; exit 1; }
	@grep -q "#GATE kernel_init_freeable " $(B)/linux/logs/boot.out || { echo "LINUX L3 TEST FAILED: kernel_init_freeable not reached" >&2; exit 1; }
	@grep -q "#GATE wait_for_initramfs " $(B)/linux/logs/boot.out || { echo "LINUX L3 TEST FAILED: wait_for_initramfs not reached" >&2; exit 1; }
	@grep -q "#GATE run_init_process " $(B)/linux/logs/boot.out || { echo "LINUX L3 TEST FAILED: run_init_process not reached" >&2; exit 1; }
	@grep -q "^#LINUX" $(B)/linux/logs/boot.out || { echo "LINUX L3 TEST FAILED: runner did not finish" >&2; exit 1; }
	@echo "TEST PASSED (L3 platform boot: Linux reaches init_freeable; BusyBox prompt not reached yet)"

linux_shell: $(B)/vlt_linux/run_linux | linux linux/linux_initrd.dtb linux_pinned_kernel linux_pinned_rootfs linux/rootfs.cpio $(B)/linux/logs
	@sha256sum linux/vmlinux.bin | grep -q $(KERNEL_SHA256) || { echo "LINUX SHELL TEST FAILED: kernel sha256 mismatch (expected $(KERNEL_SHA256))" >&2; exit 1; }
	@sha256sum linux/rootfs.cpio | grep -q $(ROOTFS_SHA256) || { echo "LINUX SHELL TEST FAILED: rootfs sha256 mismatch (expected $(ROOTFS_SHA256))" >&2; exit 1; }
	@mkdir -p $(B)/linux/logs; env LINUX_INITRD=linux/rootfs.cpio ./$(B)/vlt_linux/run_linux linux/vmlinux.bin linux/linux_initrd.dtb $(LINUX_SHELL_CYCLES) shell > $(B)/linux/logs/shell.out; sed -n '1,160p' $(B)/linux/logs/shell.out; tail -n 6 $(B)/linux/logs/shell.out; grep -q "#LINUX.*login=1" $(B)/linux/logs/shell.out || { echo "LINUX SHELL TEST FAILED: login prompt not seen" >&2; exit 1; }; grep -q "#LINUX.*done=1" $(B)/linux/logs/shell.out || { echo "LINUX SHELL TEST FAILED: runner did not observe real LINUX_SIM_DONE output" >&2; exit 1; }; grep -q "#LINUX.*cmds=1" $(B)/linux/logs/shell.out || { echo "LINUX SHELL TEST FAILED: expected command output not observed" >&2; exit 1; }; echo "TEST PASSED (L4 BusyBox shell: login, uname, cpuinfo, ls /, LINUX_SIM_DONE)"

linux_dbg_initrd: $(B)/vlt_linux_dbg/run_linux | linux linux/linux_initrd.dtb linux_pinned_kernel linux_pinned_rootfs $(B)/linux/logs
	@sha256sum linux/vmlinux.bin | grep -q $(KERNEL_SHA256) || { echo "LINUX DEBUG INITRD FAILED: kernel sha256 mismatch (expected $(KERNEL_SHA256))" >&2; exit 1; }
	@sha256sum linux/rootfs.cpio | grep -q $(ROOTFS_SHA256) || { echo "LINUX DEBUG INITRD FAILED: rootfs sha256 mismatch (expected $(ROOTFS_SHA256))" >&2; exit 1; }
	@mkdir -p $(B)/linux/logs; env LINUX_INITRD=linux/rootfs.cpio ./$(B)/vlt_linux_dbg/run_linux linux/vmlinux.bin linux/linux_initrd.dtb $(LINUX_DBG_CYCLES) prompt | tee $(B)/linux/logs/boot_dbg_initrd.out

$(B)/vlt_linux_ckpt/run_linux_ckpt: $(RTL) tb/run_linux.sv tb/run_linux.cpp | linux
	verilator --cc --exe --savable --Wall -O3 --x-assign fast --x-initial fast -DLINUX -DLINUX_CKPT -CFLAGS -DLINUX_CKPT -DCACHE_LAT=1 --top-module run_linux --Mdir $(B)/vlt_linux_ckpt -o run_linux_ckpt $(RTL) tb/run_linux.sv $(CURDIR)/tb/run_linux.cpp
	$(MAKE) -C $(B)/vlt_linux_ckpt -f Vrun_linux.mk OPT_FAST="-O3" run_linux_ckpt -j 4

linux_ckpt_hash: $(RTL) tb/run_linux.sv tb/run_linux.cpp linux/vmlinux.bin linux/linux.dtb
	@echo "LINUX_CKPT_HASH=$(LINUX_CKPT_HASH)"

linux_ckpt_save: $(B)/vlt_linux_ckpt/run_linux_ckpt linux/gate.txt | linux $(B)/linux/logs
	@mkdir -p $(B)/linux/logs $(B)/linux_ckpt
	@./$(B)/vlt_linux_ckpt/run_linux_ckpt linux/vmlinux.bin linux/linux.dtb $$(( $(LINUX_CKPT_SAVE_CYCLE)+1 )) run save $(LINUX_CKPT_FILE) $(LINUX_CKPT_HASH) | tee $(B)/linux/logs/ckpt_save.out
	@grep -q "^#CKPT_SAVE " $(B)/linux/logs/ckpt_save.out || { echo "LINUX CHECKPOINT SAVE FAILED" >&2; exit 1; }
	@sha256sum $(LINUX_CKPT_FILE) | tee $(B)/linux/logs/ckpt_save_sha.out

linux_ckpt_restore: $(B)/vlt_linux_ckpt/run_linux_ckpt $(LINUX_CKPT_FILE) | linux $(B)/linux/logs
	@mkdir -p $(B)/linux/logs
	@./$(B)/vlt_linux_ckpt/run_linux_ckpt linux/vmlinux.bin linux/linux.dtb $(LINUX_CKPT_LATER_CYCLE) run restore $(LINUX_CKPT_FILE) $(LINUX_CKPT_HASH) | tee $(B)/linux/logs/ckpt_restore.out
	@grep -q "^#CKPT_RESTORE " $(B)/linux/logs/ckpt_restore.out || { echo "LINUX CHECKPOINT RESTORE FAILED" >&2; exit 1; }
	@grep -q "^#LINUX cycles=" $(B)/linux/logs/ckpt_restore.out || { echo "LINUX CHECKPOINT RESTORE DID NOT FINISH" >&2; exit 1; }

linux_ckpt_equiv: linux_ckpt_save linux_ckpt_restore | linux $(B)/linux/logs
	@mkdir -p $(B)/linux/logs
	@./$(B)/vlt_linux_ckpt/run_linux_ckpt linux/vmlinux.bin linux/linux.dtb $(LINUX_CKPT_LATER_CYCLE) run mark $(LINUX_CKPT_SAVE_CYCLE) | tee $(B)/linux/logs/ckpt_mark.out
	@grep -q "^#CKPT_MARK " $(B)/linux/logs/ckpt_mark.out || { echo "LINUX CHECKPOINT MARK FAILED" >&2; exit 1; }
	@grep -q "^#LINUX cycles=" $(B)/linux/logs/ckpt_mark.out || { echo "LINUX CHECKPOINT MARK DID NOT FINISH" >&2; exit 1; }
	@sed -n '/^#CKPT_MARK /,$$p' $(B)/linux/logs/ckpt_mark.out | grep -v '^#CKPT_MARK ' > $(B)/linux/logs/ckpt_mark_tail.out
	@sed -n '/^#CKPT_RESTORE /,$$p' $(B)/linux/logs/ckpt_restore.out | grep -v '^#CKPT_RESTORE ' > $(B)/linux/logs/ckpt_restore_tail.out
	@diff -u $(B)/linux/logs/ckpt_mark_tail.out $(B)/linux/logs/ckpt_restore_tail.out || { echo "LINUX CHECKPOINT EQUIVALENCE FAILED" >&2; exit 1; }
	@grep -q "^#CKPT_SAVE " $(B)/linux/logs/ckpt_save.out || { echo "LINUX CHECKPOINT EQUIVALENCE: no save marker" >&2; exit 1; }
	@grep -q "^#CKPT_RESTORE " $(B)/linux/logs/ckpt_restore.out || { echo "LINUX CHECKPOINT EQUIVALENCE: no restore marker" >&2; exit 1; }
	@echo "LINUX CHECKPOINT EQUIVALENCE PASSED"

linux_dbg_ckpt: $(B)/vlt_linux_ckpt/run_linux_ckpt linux/gate.txt | linux $(B)/linux/logs
	@mkdir -p $(B)/linux/logs $(B)/linux_ckpt
	@echo "Checkpoint hash: $(LINUX_CKPT_HASH)"
	@if [ -s $(LINUX_CKPT_FILE) ]; then \
	  ./$(B)/vlt_linux_ckpt/run_linux_ckpt linux/vmlinux.bin linux/linux.dtb $(LINUX_CKPT_LATER_CYCLE) run restore $(LINUX_CKPT_FILE) $(LINUX_CKPT_HASH) | tee $(B)/linux/logs/ckpt_debug.out; \
	  if grep -q '^#CKPT_RESTORE ' $(B)/linux/logs/ckpt_debug.out; then \
	    echo "Restored from $(LINUX_CKPT_FILE) at cycle $(LINUX_CKPT_SAVE_CYCLE)."; \
	  else \
	    echo "Snapshot refused/failed; falling back to boot from cycle 0 at $$(( $(LINUX_CKPT_SAVE_CYCLE)+1 ))."; \
	    ./$(B)/vlt_linux_ckpt/run_linux_ckpt linux/vmlinux.bin linux/linux.dtb $(LINUX_CKPT_LATER_CYCLE) run mark $(LINUX_CKPT_SAVE_CYCLE) | tee -a $(B)/linux/logs/ckpt_debug.out; \
	    grep -q '^#CKPT_MARK ' $(B)/linux/logs/ckpt_debug.out || { echo "LINUX_DBG_CKPT fallback marker failed" >&2; exit 1; }; \
	  fi; \
	else \
	  echo "No checkpoint file $(LINUX_CKPT_FILE); booting from cycle 0 with debug marker at $(LINUX_CKPT_SAVE_CYCLE)."; \
	  ./$(B)/vlt_linux_ckpt/run_linux_ckpt linux/vmlinux.bin linux/linux.dtb $(LINUX_CKPT_LATER_CYCLE) platform mark $(LINUX_CKPT_SAVE_CYCLE) | tee $(B)/linux/logs/ckpt_debug.out; \
	  grep -q '^#CKPT_MARK ' $(B)/linux/logs/ckpt_debug.out || { echo "LINUX_DBG_CKPT boot marker failed" >&2; exit 1; }; \
	fi

# --- M10b Doom probe: crt0 + picolibc stdio over the fd-table fsys layer ---
$(B)/doom:
	@mkdir -p $(B)/doom

$(B)/doom/wad.bin: | need_wad $(B)/doom
	cp $(WAD_SRC) $@

$(B)/doom/wad.hex: $(B)/doom/wad.bin | $(B)/doom
	python3 tools/bin2hex.py $< $@

$(B)/doom/fsys.o: doom/fsys_rv32.c | $(B)/doom
	$(CC) $(CCFLAGS) -O1 -c --specs=picolibc.specs -o $@ $<

$(B)/doom/probe.elf: doom/crt0_rv32.S doom/exit_rv.S doom/stdout_sym.S tools/probe_fs.c $(B)/doom/fsys.o | $(B)/doom
	$(CC) $(CCFLAGS) -O1 -static -nostartfiles -T doom/ld.ld -Wl,-m,elf32lriscv --specs=picolibc.specs -o $@ doom/crt0_rv32.S doom/exit_rv.S doom/stdout_sym.S tools/probe_fs.c $(B)/doom/fsys.o

$(B)/doom/probe.bin: $(B)/doom/probe.elf | $(B)/doom
	$(OC) -O binary $< $@

$(B)/doom/probe.hex: $(B)/doom/probe.bin | $(B)/doom
	python3 tools/bin2hex.py $< $@

$(B)/vlt_big/run_mmio_big: $(RTL) $(TB_MMIO) | $(B)/doom
	verilator --binary --Wall --timing -O2 -DTOPPIPE -DVRUNTIME -DDOOM_BIG -DUARTTRACE -DCACHE_LAT=5 --Mdir $(B)/vlt_big -o run_mmio_big $(RTL) $(TB_MMIO)

doom_probe: $(B)/vlt_big/run_mmio_big $(B)/doom/probe.hex $(B)/doom/wad.hex
	@mkdir -p $(B)/doom/logs; cp $(B)/doom/probe.hex $(B)/m7/p.hex; ./$(B)/vlt_big/run_mmio_big > $(B)/doom/logs/probe.out; grep "#UBYTE" $(B)/doom/logs/probe.out | head -n 30; grep "#UART_BYTES\|#M7SUM\|#BPSTAT" $(B)/doom/logs/probe.out

DOOM_TB := tb/run_doom.sv
DOOM_MAIN := tb/main_doom.cpp
DOOM_MAIN_ABS := $(CURDIR)/$(DOOM_MAIN)

# Doom ELF: all doom/src/*.c except the desktop-port frontends and music extras.
DOOM_EXCLUDE := doomgeneric_allegro doomgeneric_emscripten doomgeneric_linuxvt doomgeneric_sdl doomgeneric_soso doomgeneric_sosox doomgeneric_win doomgeneric_xlib gusconf mus2mid i_allegromusic i_allegrosound i_cdmus i_sdlmusic i_sdlsound
DOOM_NAMES := $(filter-out $(DOOM_EXCLUDE),$(notdir $(basename $(wildcard doom/src/*.c))))
DOOM_OBJS := $(foreach n,$(DOOM_NAMES),$(B)/doom/$(n).o)

$(B)/doom/%.o: doom/src/%.c | $(B)/doom
	$(CC) $(CCFLAGS) -O2 -c --specs=picolibc.specs -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -I doom/src -I . -o $@ $<

$(B)/doom/port_rv32.o: doom/port_rv32.c | $(B)/doom
	$(CC) $(CCFLAGS) -O2 -c --specs=picolibc.specs -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -I doom/src -o $@ $<

$(B)/doom/doom.elf: $(DOOM_OBJS) $(B)/doom/port_rv32.o $(B)/doom/fsys.o doom/crt0_rv32.S doom/exit_rv.S doom/stdout_sym.S | $(B)/doom
	$(CC) $(CCFLAGS) -O2 -static -nostartfiles -T doom/ld.ld -Wl,-m,elf32lriscv --specs=picolibc.specs -o $@ doom/crt0_rv32.S doom/exit_rv.S doom/stdout_sym.S $(DOOM_OBJS) $(B)/doom/port_rv32.o $(B)/doom/fsys.o

$(B)/doom/doom.bin: $(B)/doom/doom.elf | $(B)/doom
	$(OC) -O binary $< $@

$(B)/doom/doom.hex: $(B)/doom/doom.bin | $(B)/doom
	python3 tools/bin2hex.py $< $@

doom_elf: $(B)/doom/doom.elf
	@echo doom_elf: $^

$(B)/doom/doom.syms: $(B)/doom/doom.elf | $(B)/doom
	@riscv64-unknown-elf-nm $< > $@

$(B)/vlt_doom/run_doom: $(RTL) $(DOOM_TB) $(DOOM_MAIN) | $(B)/doom
	verilator --cc --exe --Wall -O3 --x-assign fast --x-initial fast $(GFT) $(VROPT) $(if $(filter v2,$(CPU)),-CFLAGS -DW1_V2) $(THREADS) -DDOOM_BIG -DCACHE_LAT=5 -DTOPPIPE $(VDEFS) --top-module run_doom --Mdir $(B)/vlt_doom -o run_doom $(RTL) $(DOOM_TB) $(DOOM_MAIN_ABS)
	$(MAKE) -C $(B)/vlt_doom -f Vrun_doom.mk OPT_FAST="$(OPT_FAST)" run_doom -j 4

doom: $(B)/vlt_doom/run_doom $(B)/doom/doom.hex $(B)/doom/wad.hex $(B)/doom/doom.syms
	@mkdir -p $(B)/doom/frames $(B)/doom/logs
	@./$(B)/vlt_doom/run_doom 400000000 $(B)/doom/doom.hex $(B)/doom/wad.hex $(B)/doom/doom.syms $(B)/doom/logs/run.out $(B)/doom/frames || exit 1
	@grep -q "frames=31 .*halt=0" $(B)/doom/logs/run.out || { echo "DOOM 31-FRAME GATE FAILED" >&2; exit 1; }
	@grep "#frame\|#RUN" $(B)/doom/logs/run.out | tail -n 40
	@echo "TEST PASSED (Doom: 31 frames, halt=0)"

# Doom on the W1 SoC on a board (doom/port_w1board.c), loaded by the boot
# loader with the WAD linked in: doom_timedemo.elf runs `-timedemo demo1`
# (the CPU's frame rate, printed on UART0); doom_play.elf streams the picture
# to tools/w1view.py, which sends the keys back. `make doom_board`, the
# loader bitstream at 64 MHz and 2 Mbaud (SOC_ROM=loader SOC_MHZ=64
# LOADER_BAUD=2000000), then tools/w1view.py ELF (docs/watch1/BRINGUP.md,
# step 9).
# DOOMB_OPT picks the speed-ups (measured with the timedemo, BRINGUP.md
# step 9): W1_NO_RGBA (no 32-bit copy of each frame), W1_TCM (the hot
# renderer in the ITCM, doom/itcm_board.ld); DOOMB_LDEXTRA puts the stack
# in the DTCM. 16.1 fps -> 34.2 fps at 64 MHz with all three.
DOOMB := $(B)/doomb
DOOMB_OPT ?= -DW1_NO_RGBA -DW1_TCM
DOOMB_LDEXTRA ?= -Wl,--defsym=W1_DTCM_STACK=1
DOOMB_LD ?= $(if $(findstring W1_TCM,$(DOOMB_OPT)),doom/ram_tcm.ld,bench/soc/ram.ld)
DOOMB_CFLAGS := -march=rv32im_zba_zbb_zicsr -mabi=ilp32 -O2 --specs=picolibc.specs \
  -ffunction-sections -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -DW1_BOARD $(DOOMB_OPT)
DOOMB_OBJS := $(foreach n,$(DOOM_NAMES),$(DOOMB)/$(n).o) $(DOOMB)/fsys.o $(DOOMB)/wad.o
DOOMB_LINK := -static -nostartfiles -T $(DOOMB_LD) -Wl,-m,elf32lriscv \
  doom/crt0_rv32.S doom/exit_rv.S doom/stdout_sym.S
$(DOOMB)/%.o: doom/src/%.c
	@mkdir -p $(DOOMB)
	$(CC) $(DOOMB_CFLAGS) -c -I doom/src -I . -o $@ $<
$(DOOMB)/fsys.o: doom/fsys_rv32.c
	@mkdir -p $(DOOMB)
	$(CC) $(DOOMB_CFLAGS) -c -o $@ $<
$(DOOMB)/wad.o: | need_wad
	@mkdir -p $(DOOMB)
	cp $(WAD_SRC) $(DOOMB)/doom1.wad
	cd $(DOOMB) && $(OC) -I binary -O elf32-littleriscv -B riscv \
	  --rename-section .data=.rodata.wad,alloc,load,readonly,data,contents doom1.wad wad.o
$(DOOMB)/port_play.o: doom/port_w1board.c
	$(CC) $(DOOMB_CFLAGS) -c -I doom/src -Iinclude -o $@ $<
$(DOOMB)/port_timedemo.o: doom/port_w1board.c
	$(CC) $(DOOMB_CFLAGS) -DW1_TIMEDEMO -c -I doom/src -Iinclude -o $@ $<
$(DOOMB)/doom_%.elf: $(DOOMB_OBJS) $(DOOMB)/port_%.o $(DOOMB_LD) doom/itcm_board.ld
	$(CC) $(DOOMB_CFLAGS) $(DOOMB_LINK) $(DOOMB_LDEXTRA) -o $@ $(DOOMB_OBJS) $(DOOMB)/port_$*.o
	@riscv64-unknown-elf-size $@ | tail -1
.PHONY: doom_board doom_watch doom_watch_sim
.SECONDARY: $(DOOMB_OBJS) $(DOOMB)/port_play.o $(DOOMB)/port_timedemo.o $(DOOMB)/port_watch.o $(DOOMB)/port_watchtest.o
doom_board: $(DOOMB)/doom_timedemo.elf $(DOOMB)/doom_play.elf
# The watch: the full 320 x 200 picture on the panel through DISP_QSPI (the
# HOME image), no serial picture. doom_watch_sim runs the -warp 1 1 build on
# the HOME image with the panel model until 12 frames are out and saves what
# the panel shows as $(DOOMB)/watch_panel.png.
$(DOOMB)/port_watch.o: doom/port_w1board.c
	$(CC) $(DOOMB_CFLAGS) -DW1_WATCH -c -I doom/src -Iinclude -o $@ $<
$(DOOMB)/port_watchtest.o: doom/port_w1board.c
	$(CC) $(DOOMB_CFLAGS) -DW1_WATCH -DW1_WATCH_TEST -c -I doom/src -Iinclude -o $@ $<
doom_watch: $(DOOMB)/doom_watch.elf
$(DOOMB)/doom_watchtest.hex: $(DOOMB)/doom_watchtest.elf
	$(OC) -O binary $< $(DOOMB)/doom_watchtest.bin && python3 tools/bin2hex.py $(DOOMB)/doom_watchtest.bin $@
$(DOOMB)/vlt/zsim: $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv $(B)/soc/boot_ram.hex
	@mkdir -p $(DOOMB)/vlt
	verilator --binary --Wall --timing -O3 $(SOC_VDEF) -DW1_HOME -DROM_HEX='"$(B)/soc/boot_ram.hex"' -DPASS_STR='"#WFRAME 12"' \
	  -DMAX_CYCLES=2000000000 --Mdir $(DOOMB)/vlt -o zsim $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv \
	  tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
doom_watch_sim:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) doom_watch_sim
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(DOOMB)/vlt/zsim $(DOOMB)/doom_watchtest.hex
	./$(DOOMB)/vlt/zsim +ram=$(DOOMB)/doom_watchtest.hex +words=$$(wc -l < $(DOOMB)/doom_watchtest.hex) +panel_real \
	  +dump=$(DOOMB)/watch_panel.dump > $(DOOMB)/watch_sim.log
	@grep -E "W1 DOOM|#WFRAME 12|#PANEL|TEST" $(DOOMB)/watch_sim.log
	@grep -q "TEST PASSED" $(DOOMB)/watch_sim.log
	python3 tools/panel_png.py $(DOOMB)/watch_panel.dump $(DOOMB)/watch_panel.png
endif

# M10f: playable Doom (SDL2 window + key FIFO MMIO). WINDOW mode: run with
# `hdl make play`; `play_test` = scripted headless verification w/ frame diff.
SDL2_LIBS := -lSDL2
GFT ?=
OPT_FAST ?= -O3
THREADS ?= --threads 1
VROPT ?=

$(B)/vlt_play/run_play: $(RTL) $(DOOM_TB) tb/play_main.cpp | $(B)
	verilator --cc --exe --Wall -O3 --x-assign fast --x-initial fast $(THREADS) -DDOOM_BIG -DCACHE_LAT=5 -DTOPPIPE --top-module run_doom --Mdir $(B)/vlt_play -o run_play $(RTL) $(DOOM_TB) $(CURDIR)/tb/play_main.cpp
	$(MAKE) -C $(B)/vlt_play -f Vrun_doom.mk OPT_FAST="-O3" LIBS="$(SDL2_LIBS)" run_play -j 4

play: $(B)/vlt_play/run_play $(B)/doom/doom.hex $(B)/doom/wad.hex $(B)/doom/doom.syms
	@rm -f $(B)/play/frames/frame_*.ppm; mkdir -p $(B)/play/frames $(B)/play/logs; ./$(B)/vlt_play/run_play 3000000000

PLAY_SCRIPT ?= @3000000,enter:2000000,@30000000,enter:2000000,@30000000,enter:2000000,@60000000,up:400000000
play_test: $(B)/vlt_play/run_play $(B)/doom/doom.hex $(B)/doom/wad.hex $(B)/doom/doom.syms
	@rm -rf $(B)/play $(B)/play_baseline; mkdir -p $(B)/play/logs $(B)/play/frames $(B)/play_baseline/logs $(B)/play_baseline/frames
	@PLAY_SCRIPT= ./$(B)/vlt_play/run_play 1600000000 $(B)/play_baseline | tail -n 1
	@PLAY_SCRIPT="$(PLAY_SCRIPT)" ./$(B)/vlt_play/run_play 1600000000 $(B)/play | tail -n 1
	@PLAY_SCRIPT="$(PLAY_SCRIPT)" python3 tools/play_verify.py
	@python3 tools/ppm2png.py $(B)/play/frames/frame_342.ppm=docs/doom/play_menu.png $(B)/play/frames/frame_500.ppm=docs/doom/play_move_a.png $(B)/play/frames/frame_560.ppm=docs/doom/play_move_b.png

doom_mem: $(B)/vlt_doom/run_doom $(B)/doom/doom.hex $(B)/doom/wad.hex $(B)/doom/doom.syms
	@mkdir -p $(B)/doom/frames $(B)/doom/logs
	./$(B)/vlt_doom/run_doom 400000000 $(B)/doom/doom.hex $(B)/doom/wad.hex $(B)/doom/doom.syms $(B)/doom/logs/doom_mem.out $(B)/doom/frames

lat1:
	$(MAKE) CACHE_LAT=1 test
	$(MAKE) CACHE_LAT=1 test

lat5:
	$(MAKE) CACHE_LAT=5 test

lat20:
	$(MAKE) CACHE_LAT=20 test

# D1: one target running every regression suite from the milestone rules.
all_tests:
	@BUILD_ROOT=$(B) python3 tools/run_all_tests_parallel.py

mpp_ret_test: $(B)/t23_mret_mpp.bin
	@python3 iss/iss.py --high --quiet --pass $(B)/t23_mret_mpp.bin || { echo "MPP HIGH-PC MRET RET TEST FAILED"; exit 1; }
	@echo "TEST PASSED (mret MPP: saved MPP restores the current mode; MPP leaves U after mret)"

$(B)/vlt_mpp:
	@mkdir -p $(B)/vlt_mpp $(B)/vlt_mpp/logs

$(B)/vlt_mpp/run_high_mpp: $(RTL) tb/run_hex.sv $(B)/t23_mret_mpp.hex | $(B)/vlt_mpp
	verilator --binary --Wall --timing -O2 -DTOPPIPE -DLINUX -DHIGH_PC -DCACHE_LAT=1 -DTBHEX='"$(B)/t23_mret_mpp.hex"' --Mdir $(B)/vlt_mpp -o run_high_mpp $(RTL) tb/run_hex.sv

$(B)/vlt_mpp_std:
	@mkdir -p $(B)/vlt_mpp_std $(B)/vlt_mpp_std/logs

$(B)/vlt_mpp_std/run_high_std: $(RTL) tb/run_hex.sv $(B)/t23_mret_mpp.hex | $(B)/vlt_mpp_std
	verilator --binary --Wall --timing -O2 -DTOPPIPE -DLINUX -DHIGH_PC -DCACHE_LAT=1 -DTBHEX='"$(B)/t23_mret_mpp.hex"' --Mdir $(B)/vlt_mpp_std -o run_high_std $(RTL) tb/run_hex.sv

mpp_ret_gate: $(B)/t23_mret_mpp.hex $(B)/t23_mret_mpp.bin $(B)/vlt_mpp/run_high_mpp $(B)/vlt_mpp_std/run_high_std
	@mkdir -p $(B)/vlt_mpp_std/logs
	@./$(B)/vlt_mpp/run_high_mpp > $(B)/vlt_mpp/logs/t23_mpp.rtl.log; grep -q 'HALT=1' $(B)/vlt_mpp/logs/t23_mpp.rtl.log || { echo "MPP LINUX_MPP RTL GATE FAILED: no halt"; exit 1; }
	@python3 iss/iss.py --high --quiet --pass --log $(B)/vlt_mpp/logs/t23_mpp.iss.log $(B)/t23_mret_mpp.bin > /dev/null || { echo "MPP HIGH-PC ISS GATE FAILED"; exit 1; }
	@python3 tools/cmp.py $(B)/vlt_mpp/logs/t23_mpp.rtl.log $(B)/vlt_mpp/logs/t23_mpp.iss.log || { echo "MPP HIGH-PC RTL/ISS MISMATCH"; exit 1; }
	@./$(B)/vlt_mpp_std/run_high_std > $(B)/vlt_mpp_std/logs/t23_std.rtl.log; grep -q 'HALT=1' $(B)/vlt_mpp_std/logs/t23_std.rtl.log || { echo "MPP STANDARD RTL GATE FAILED: no halt"; exit 1; }
	@python3 iss/iss.py --high --quiet --pass --log $(B)/vlt_mpp_std/logs/t23_std.iss.log $(B)/t23_mret_mpp.bin > /dev/null || { echo "MPP STANDARD ISS GATE FAILED"; exit 1; }
	@python3 tools/cmp.py $(B)/vlt_mpp_std/logs/t23_std.rtl.log $(B)/vlt_mpp_std/logs/t23_std.iss.log || { echo "MPP STANDARD RTL/ISS MISMATCH"; exit 1; }
	@echo "TEST PASSED (mpp_ret_gate: high-PC RTL and ISS both follow the minimal U/M MRET model)"

lint:
	verilator --lint-only -Wall --timing -DTOPPIPE $(RTL) $(TB)

clean:
	rm -rf build wave.vcd

RTL_NO_CACHE := $(filter-out rtl/cache32.sv $(MEM_WB_RTL),$(RTL))
SYN_FILES := rtl/cache32_small.sv $(RTL_NO_CACHE)
FPGA_RTL := rtl/fpga_top.sv
TB_FPGA := tb/fpga_tb.sv

$(B)/vlt/fpga_run: $(FPGA_RTL) $(TB_FPGA) | $(B)/vlt
	verilator --binary --Wall --timing -O2 --Mdir $(B)/vlt -o fpga_run $(FPGA_RTL) $(TB_FPGA)

# Fail a synthesis rule when yosys had to resolve a multiple-driver conflict:
# it silently picks one driver (for example a `= 0` initialiser on an assigned
# net), so the netlist no longer matches the RTL that the simulations test.
# Usage: $(call yosys_conflict_check,<log>,<json to delete on failure>)
define yosys_conflict_check
@if grep -q 'Driver-driver conflict' $(1); then \
  grep 'Driver-driver conflict' $(1) | head -5; \
  echo "ERROR: yosys resolved a driver conflict, see $(1)"; \
  rm -f $(2); exit 1; fi
endef

$(B)/cpu.json: $(FPGA_RTL) | $(B)
	yosys -p 'read_verilog -sv -Irtl $(FPGA_RTL); synth_ice40 -top fpga_top -json $(B)/cpu.json; stat' > $(B)/cpu_syn.log
	$(call yosys_conflict_check,$(B)/cpu_syn.log,$@)

$(B)/cpu.asc: $(B)/cpu.json | $(B)
	nextpnr-ice40 --up5k --package sg48 --json $(B)/cpu.json --asc $(B)/cpu.asc --freq 20 > $(B)/cpu_route.log 2>&1

$(B)/cpu.bin: $(B)/cpu.asc
	icepack $(B)/cpu.asc $(B)/cpu.bin

fpga_toy_test: $(B)/vlt/fpga_run
	@echo "TOY proof test: single-cycle fpga_top card (not the full CPU); full-CPU tests are fpga_full + fpga_m/subw/control/csr gates."
	@./$(B)/vlt/fpga_run > $(B)/fpga.out; grep -q "TEST PASSED" $(B)/fpga.out

fpga_test: | fpga_toy_test
	@echo "fpga_test: legacy alias -> fpga_toy_test (toy proof top fpga_top, single-cycle)"

fpga_toy: $(B)/cpu.bin | fpga_toy_test
	@echo "LEGACY toy proof: single-cycle fpga_top card — its LC/Fmax numbers are NOT the full-CPU fpga_full results."
	@echo "$(B)/cpu.bin"
	@grep -H 'SB_LUT4 *[0-9]\|ICESTORM_RAM\|Max frequency' $(B)/cpu_syn.log $(B)/cpu_route.log

fpga: | fpga_toy
	@echo "fpga: legacy alias -> fpga_toy (toy proof top fpga_top; use fpga_full for full-CPU place/route)"

$(B)/fpga_prog.hex: $(B)/t01_basic.hex | $(B)
	@cp $(B)/t01_basic.hex $@

rtl/fpga_prog_init.sv: $(B)/fpga_prog.hex
	@python3 tools/gen_fpga_rom.py $< $@

FPGA_CACHE_RTL := $(if $(filter wb,$(MEM)),$(MEM_WB_RTL),rtl/cache32_fpga.sv)
FPGA_PIPE_RTL := rtl/fpga_pipe_top.sv $(FPGA_CACHE_RTL) $(filter-out rtl/mdiu_fast.sv rtl/csrs.sv,$(RTL_NO_CACHE)) rtl/mdiu_fpga.sv rtl/mdiu_gw5a.sv rtl/csrs_m.sv

$(B)/cpu_full.json: $(FPGA_PIPE_RTL) rtl/fpga_prog_init.sv | $(B)
	@yosys -p 'read_verilog -sv -Irtl -DFPGA $(FPGA_PIPE_RTL); synth_ice40 -dsp -top fpga_pipe_top -json $(B)/cpu_full.json; stat' > $(B)/cpu_full_syn.log
	$(call yosys_conflict_check,$(B)/cpu_full_syn.log,$@)

$(B)/cpu_full.asc: $(B)/cpu_full.json | $(B)
	@nextpnr-ice40 --up5k --package sg48 --json $(B)/cpu_full.json --asc $(B)/cpu_full.asc --freq $(FPGA_FREQ) --seed $(FPGA_SEED) > $(B)/cpu_full_route.log 2>&1

$(B)/cpu_full.bin: $(B)/cpu_full.asc
	@icepack $(B)/cpu_full.asc $(B)/cpu_full.bin

fpga_full: $(B)/cpu_full.bin | $(B)
	@echo "$(B)/cpu_full.bin"
	@grep -E 'ICESTORM_LC |SB_LUT4 *[0-9]|ICESTORM_RAM |Max frequency' $(B)/cpu_full_syn.log $(B)/cpu_full_route.log
	@python3 tools/fpga_netlist_check.py $(B)/cpu_full.json --baseline-lut4 $(FPGA_NETLIST_LUT4) --baseline-flops $(FPGA_NETLIST_FLOPS) --csr-min st_mepc:32 --csr-min st_mtvec:4 --csr-min st_mcause:6 --csr-min st_mie:4

$(B)/fpga_csrtrap:
	@mkdir -p $(B)/fpga_csrtrap

$(B)/fpga_csrtrap/fpga_prog_init.sv: $(B)/fpga_csrtrap.hex | $(B)/fpga_csrtrap
	@python3 tools/gen_fpga_rom.py $< $@

# The yosys read command searches $(B)/fpga_csrtrap first, then rtl/, so cache32_fpga.sv's
# `include "fpga_prog_init.sv"` resolves to the csrtrap ROM rather than rtl/fpga_prog_init.sv.
$(B)/fpga_csrtrap/cpu_full.json: $(FPGA_PIPE_RTL) $(B)/fpga_csrtrap/fpga_prog_init.sv | $(B)/fpga_csrtrap
	@yosys -p 'read_verilog -sv -DFPGA -I$(B)/fpga_csrtrap -Irtl $(FPGA_PIPE_RTL); synth_ice40 -dsp -top fpga_pipe_top -json $(B)/fpga_csrtrap/cpu_full.json; stat' > $(B)/fpga_csrtrap/cpu_full_syn.log
	$(call yosys_conflict_check,$(B)/fpga_csrtrap/cpu_full_syn.log,$@)

fpga_csrtrap_netlist: $(B)/fpga_csrtrap/cpu_full.json | $(B)/fpga_csrtrap
	@python3 tools/fpga_netlist_check.py $(B)/fpga_csrtrap/cpu_full.json --baseline-lut4 $(FPGA_CSRTRAP_NETLIST_LUT4) --baseline-flops $(FPGA_CSRTRAP_NETLIST_FLOPS) --csr-min st_mepc:32 --csr-min st_mtvec:6 --csr-min st_mcause:6 --csr-min st_mie:6
	@echo "fpga_csrtrap_netlist: $(B)/fpga_csrtrap/cpu_full.json (see $(B)/fpga_csrtrap/cpu_full_syn.log; cache32 include path is $(B)/fpga_csrtrap first, rtl second)"

# Behavioral gate for the full pipelined FPGA top (review round, 2026-11-03):
# -DFPGA Verilator build of fpga_pipe_top running the M-heavy t07_m.hex baked
# into the cache ROM INIT (fpga_m_prog_init.sv), retire log cmp.py-compared
# against ISS -> verifies the MUL/DIV rd/val values through the idex_m_go +
# SB_MAC16 MDU path (the fpga_full gate only places/routes; this one runs it).
$(B)/fpga_m:
	@mkdir -p $(B)/fpga_m

$(B)/fpga_m/fpga_m_prog_init.sv: $(B)/t07_m.hex | $(B)/fpga_m
	@python3 tools/gen_fpga_rom.py $< $@

$(B)/vlt_fpga_m/fpga_mtop: $(FPGA_PIPE_RTL) $(B)/fpga_m/fpga_m_prog_init.sv tb/fpga_pipe_tb.sv tb/sb_prims_sim.sv | $(B)/fpga_m
	verilator --binary --Wall --timing -O2 -DFPGA $(FPGA_SIM_DEFS) -DFPGA_MPROG -I$(B)/fpga_m --Mdir $(B)/vlt_fpga_m -o fpga_mtop $(FPGA_PIPE_RTL) tb/fpga_pipe_tb.sv tb/sb_prims_sim.sv

fpga_mgate: $(B)/vlt_fpga_m/fpga_mtop $(B)/t07_m.bin | $(B)/fpga_m
	@./$(B)/vlt_fpga_m/fpga_mtop > $(B)/fpga_m/t07_m.rtl.log; grep -q "TEST PASSED" $(B)/fpga_m/t07_m.rtl.log
	@python3 iss/iss.py --quiet --log $(B)/fpga_m/t07_m.iss.log $(B)/t07_m.bin > /dev/null
	@python3 tools/cmp.py $(B)/fpga_m/t07_m.rtl.log $(B)/fpga_m/t07_m.iss.log

$(B)/fpga_subw:
	@mkdir -p $(B)/fpga_subw

$(B)/fpga_subw/fpga_m_prog_init.sv: $(B)/t21_fpga_subw.hex | $(B)/fpga_subw
	@python3 tools/gen_fpga_rom.py $< $@

$(B)/vlt_fpga_subw/fpga_subwtop: $(FPGA_PIPE_RTL) $(B)/fpga_subw/fpga_m_prog_init.sv tb/fpga_pipe_tb.sv tb/sb_prims_sim.sv | $(B)/fpga_subw
	verilator --binary --Wall --timing -O2 -DFPGA $(FPGA_SIM_DEFS) -DFPGA_MPROG -I$(B)/fpga_subw --Mdir $(B)/vlt_fpga_subw -o fpga_subwtop $(FPGA_PIPE_RTL) tb/fpga_pipe_tb.sv tb/sb_prims_sim.sv

fpga_subw_gate: $(B)/vlt_fpga_subw/fpga_subwtop $(B)/t21_fpga_subw.bin | $(B)/fpga_subw
	@./$(B)/vlt_fpga_subw/fpga_subwtop > $(B)/fpga_subw/t21_fpga_subw.rtl.log; grep -q "TEST PASSED" $(B)/fpga_subw/t21_fpga_subw.rtl.log
	@python3 iss/iss.py --quiet --log $(B)/fpga_subw/t21_fpga_subw.iss.log $(B)/t21_fpga_subw.bin > /dev/null
	@python3 tools/cmp.py $(B)/fpga_subw/t21_fpga_subw.rtl.log $(B)/fpga_subw/t21_fpga_subw.iss.log

$(B)/fpga_control:
	@mkdir -p $(B)/fpga_control

$(B)/fpga_control/fpga_m_prog_init.sv: $(B)/t22_fpga_control.hex | $(B)/fpga_control
	@python3 tools/gen_fpga_rom.py $< $@

$(B)/vlt_fpga_control/fpga_controltop: $(FPGA_PIPE_RTL) $(B)/fpga_control/fpga_m_prog_init.sv tb/fpga_pipe_tb.sv tb/sb_prims_sim.sv | $(B)/fpga_control
	verilator --binary --Wall --timing -O2 -DFPGA $(FPGA_SIM_DEFS) -DFPGA_MPROG -I$(B)/fpga_control --Mdir $(B)/vlt_fpga_control -o fpga_controltop $(FPGA_PIPE_RTL) tb/fpga_pipe_tb.sv tb/sb_prims_sim.sv

fpga_control_gate: $(B)/vlt_fpga_control/fpga_controltop $(B)/t22_fpga_control.bin | $(B)/fpga_control
	@./$(B)/vlt_fpga_control/fpga_controltop > $(B)/fpga_control/t22_fpga_control.rtl.log; grep -q "TEST PASSED" $(B)/fpga_control/t22_fpga_control.rtl.log
	@python3 iss/iss.py --quiet --log $(B)/fpga_control/t22_fpga_control.iss.log $(B)/t22_fpga_control.bin > /dev/null
	@python3 tools/cmp.py $(B)/fpga_control/t22_fpga_control.rtl.log $(B)/fpga_control/t22_fpga_control.iss.log

$(B)/fpga_csr:
	@mkdir -p $(B)/fpga_csr

$(B)/fpga_csr/fpga_m_prog_init.sv: $(B)/t24_fpga_csr_writes.hex | $(B)/fpga_csr
	@python3 tools/gen_fpga_rom.py $(B)/t24_fpga_csr_writes.hex $(B)/fpga_csr/fpga_m_prog_init.sv

$(B)/vlt_fpga_csr/fpga_csr_top: $(FPGA_PIPE_RTL) $(B)/fpga_csr/fpga_m_prog_init.sv tb/fpga_pipe_tb.sv tb/sb_prims_sim.sv | $(B)/fpga_csr
	verilator --binary --Wall --timing -O2 -DFPGA $(FPGA_SIM_DEFS) -DFPGA_MPROG -I$(B)/fpga_csr --Mdir $(B)/vlt_fpga_csr -o fpga_csr_top $(FPGA_PIPE_RTL) tb/fpga_pipe_tb.sv tb/sb_prims_sim.sv

fpga_csr_gate: $(B)/vlt_fpga_csr/fpga_csr_top $(B)/t24_fpga_csr_writes.bin | $(B)/fpga_csr
	@./$(B)/vlt_fpga_csr/fpga_csr_top > $(B)/fpga_csr/t24_fpga_csr_writes.rtl.log; grep -q "TEST PASSED" $(B)/fpga_csr/t24_fpga_csr_writes.rtl.log
	@python3 iss/iss.py --quiet --log $(B)/fpga_csr/t24_fpga_csr_writes.iss.log $(B)/t24_fpga_csr_writes.bin > /dev/null
	@python3 tools/cmp.py $(B)/fpga_csr/t24_fpga_csr_writes.rtl.log $(B)/fpga_csr/t24_fpga_csr_writes.iss.log

synth:
	verilator --lint-only -Wall --timing -DTOPPIPE $(RTL) $(TB)
	verilator --lint-only -Wall --timing $(RTL_SINGLE) $(TB)
	yosys -p 'read_verilog -sv -Irtl -DCACHE_LAT=2 $(SYN_FILES); synth -top top_pipe; stat'

$(B)/vlt_mdtb/mdtb: tb/mdiu_tb.sv rtl/mdiu_fpga.sv | $(B)
	verilator --binary --timing -O1 --Wall -o mdtb $(filter %.sv,$^) --Mdir $(B)/vlt_mdtb

mdiu_tb: $(B)/vlt_mdtb/mdtb
	@./$(B)/vlt_mdtb/mdtb | grep -E 'TEST (PASSED|FAILED)'

# RISCOF arch-test gate (pinned riscv-arch-test 3.9.1).  Runs the five
# suites sequentially, one PASS/FAIL line each, never opens a browser.
# The runner needs -DLINUX -DHIGH_PC so RAM and the load window are the
# 0x8000_0000 physical window the arch-test link scripts use.
RISCOF_SUITES ?= I M A Zifencei privilege
RISCOF_ENV := deps/riscv-arch-test-3.9.1/riscv-test-suite/env
RISCOF_SUITE := deps/riscv-arch-test-3.9.1/riscv-test-suite/rv32i_m

$(B)/vlt_riscof/run_hex_sig: $(RTL) tb/run_hex_sig.sv | $(B)
	verilator --binary --Wall --timing -O2 	-DTOPPIPE -DVRUNTIME -DLINUX -DHIGH_PC -DLINUX_DEBUG -DCACHE_LAT=1 -DTBHEX='"$(B)/riscof/p.hex"' -DSIGCFG='"$(B)/riscof/p.sigcfg"' -DSIGOUT='"$(B)/riscof/p.sigout"' --Mdir $(B)/vlt_riscof -o run_hex_sig $(RTL) tb/run_hex_sig.sv

riscof: $(B)/vlt_riscof/run_hex_sig
	@for s in $(RISCOF_SUITES); do \
	  wd=$(B)/riscof_work/$$s; mkdir -p $$wd; \
	  mkdir -p $(B)/riscof_work; sed 's|@ROOT@|$(shell pwd)|g' riscof/config.ini > $(B)/riscof_work/config.ini; \
	  PATH=$(shell pwd)/riscof/bin:$(shell pwd)/deps/bin:$$PATH riscof testlist --config $(shell pwd)/$(B)/riscof_work/config.ini --suite $(RISCOF_SUITE)/$$s --env $(RISCOF_ENV) --work-dir $$wd ; \
	  python3 -c "import yaml,os,sys;[os.makedirs(d['work_dir'],exist_ok=True) for d in yaml.safe_load(open(sys.argv[1])).values()]" $$wd/test_list.yaml ; \
	  PATH=$(shell pwd)/riscof/bin:$(shell pwd)/deps/bin:$$PATH riscof run --config $(shell pwd)/$(B)/riscof_work/config.ini --suite $(RISCOF_SUITE)/$$s --env $(RISCOF_ENV) --work-dir $$wd --no-browser --no-clean --testfile $$wd/test_list.yaml > $$wd/run.log 2>&1 || true ; \
	  n=$$(ls $(RISCOF_SUITE)/$$s/src/*.S | wc -l); \
	  p=$$(grep -c ": Passed" $$wd/run.log); \
	  f=$$(grep -c ": Failed" $$wd/run.log); \
	  if [ $$p = $$n ] && [ $$f = 0 ]; then echo "SUITE $$s: PASS ($$p/$$n)"; else echo "SUITE $$s: FAIL (passed $$p/$$n, failed $$f)"; fi ; \
	 done

# --- L7: OpenSBI generic + Sv32 Linux, built out-of-tree at
# build-linux/mmu3 from linux/configs/qemu_riscv32_virt_mmu_defconfig
# (uclibc static ILP32; symlinked into the BR configs/ dir so `make
# qemu_riscv32_virt_mmu_defconfig` picks OUR defconfig, not the upstream one) ---
BR_MMU_OUT ?= ../../build-linux/mmu3
BR_MMU_NAME ?= qemu_riscv32_virt_mmu_defconfig

linux/linux_mmu.dtb: rtl/linux_mmu.dts linux | $(B)
	@mkdir -p linux
	@dtc -I dts -O dtb -o linux/linux_mmu.dtb rtl/linux_mmu.dts

MMU_KERNEL_SHA256 ?= 09f4ae2c01a2c6b54cac7167ecd092e53a04ef775999f8bfaa24f2ccafb3c2c3
MMU_FW_SHA256 ?= 1b5f194f55c2f743be9c26cc4c220a8d04e74f51e0e944023b9a5626e15fa7b7
MMU_ROOTFS_CANON_SHA256 ?= c1692250c8f8d06eaa0baab7334839ea7c6ea3888f8f02e90986b9882487110f

linux_mmu_build: linux | $(BR_MMU_OUT)
	@ln -sf $(CURDIR)/linux/configs/$(BR_MMU_NAME) $(BR_ROOT)/configs/$(BR_MMU_NAME)
	@cp $(CURDIR)/linux/configs/board/qemu/riscv32-virt/linux-mmu.fragment $(BR_ROOT)/board/qemu/riscv32-virt/linux-mmu.fragment
	@cp $(CURDIR)/linux/configs/board/qemu/riscv32-virt/linux-isa-min.config $(BR_ROOT)/board/qemu/riscv32-virt/linux-isa-min.config
	@cp $(CURDIR)/linux/configs/board/qemu/riscv32-virt/post-build-mmu.sh $(BR_ROOT)/board/qemu/riscv32-virt/post-build-mmu.sh
	@chmod +x $(BR_ROOT)/board/qemu/riscv32-virt/post-build-mmu.sh
	$(MAKE) -s -C $(BR_ROOT) O=$(BR_MMU_OUT) $(BR_MMU_NAME)
	$(MAKE) -s -C $(BR_ROOT) O=$(BR_MMU_OUT) all -j2
	@python3 tools/canonical_cpio.py $(BR_MMU_OUT)/images/rootfs.cpio $(BR_MMU_OUT)/rootfs_canon.cpio
	@python3 tools/mmu_pin_check.py $(BR_MMU_OUT)/images/Image $(BR_MMU_OUT)/images/fw_dynamic.elf $(BR_MMU_OUT)/rootfs_canon.cpio $(MMU_KERNEL_SHA256),$(MMU_FW_SHA256),$(MMU_ROOTFS_CANON_SHA256)

linux_mmu_qemu: linux_mmu_build | $(B)/linux/logs
	@rm -f $(BR_MMU_OUT)/qemu_boot.log
	@timeout 240 sh -c '(sleep 115; printf "root\n"; sleep 6; printf "ls /\n"; sleep 6; printf "uname -a\n"; sleep 6; printf "cat /proc/cpuinfo\n"; sleep 6; printf "poweroff\n") | hdl qemu-system-riscv32 -M virt -m 128M -nographic -bios $(BR_MMU_OUT)/images/fw_dynamic.bin -kernel $(BR_MMU_OUT)/images/Image -initrd $(BR_MMU_OUT)/images/rootfs.cpio -d in_asm,cpu -D $(B)/linux/logs/qemu_trace.log > $(BR_MMU_OUT)/qemu_boot.log'
	@echo "QEMU boot log: $(BR_MMU_OUT)/qemu_boot.log"
	@if grep -q "OpenSBI v1.6" $(BR_MMU_OUT)/qemu_boot.log && grep -q "buildroot login:" $(BR_MMU_OUT)/qemu_boot.log && grep -q "reboot: Power down" $(BR_MMU_OUT)/qemu_boot.log; then echo "L7 QEMU BOOT OK: OpenSBI banner + login + commands + clean poweroff"; else echo "L7 QEMU BOOT FAIL"; exit 1; fi
	@grep -m 5 -a "OpenSBI\|Run /init as init\|login\|Power down" $(BR_MMU_OUT)/qemu_boot.log | head -10 || true

$(B)/vlt_openboot/run_openboot: $(RTL) tb/run_linux.sv tb/run_openboot.cpp | $(B)
	verilator --cc --exe --savable --Wall -O2 --x-assign fast --x-initial fast $(OPENBOOT_DBG) $(OPENBOOT_IFHDBG) $(MT_DEFINE) -DLINUX -DLINUX_DEBUG -DCACHE_LAT=1 --top-module run_linux --Mdir $(B)/vlt_openboot -o run_openboot $(RTL) tb/run_linux.sv $(CURDIR)/tb/run_openboot.cpp
	$(MAKE) -C $(B)/vlt_openboot -f Vrun_linux.mk OPT_FAST="-O2 -DLINUX_DEBUG " run_openboot -j 4

linux_mmu_spike: linux_mmu_build spike_pin_check | $(B)/linux/logs
	@mkdir -p $(B)/linux/logs
	@rm -f $(B)/linux/logs/linux_mmu_spike.out
	@timeout 300 sh -c '(sleep 70; printf "root\n"; sleep 5; printf "uname -a\n"; sleep 5; printf "cat /proc/cpuinfo\n"; sleep 5; printf "poweroff\n"; sleep 5) | $(SPIKE) --isa=rv32ima_zicsr_zifencei_zicntr -m64 --kernel=$(BR_MMU_OUT)/images/Image --initrd=$(BR_MMU_OUT)/images/rootfs.cpio --bootargs="console=ttyS0 earlycon" $(BR_MMU_OUT)/images/fw_jump.elf > $(B)/linux/logs/linux_mmu_spike.out'
	@if grep -q "OpenSBI v1.6" $(B)/linux/logs/linux_mmu_spike.out && grep -q "Run /init as init" $(B)/linux/logs/linux_mmu_spike.out && grep -q "login:" $(B)/linux/logs/linux_mmu_spike.out; then echo "L7 SPIKE BOOT OK: OpenSBI banner + init + login (reference for the CPU boot)"; else echo "L7 SPIKE BOOT FAIL"; exit 1; fi

# Spike confirmation of the S-mode MMU directed tests (spec: satp translates S/U only).
# Spike 1.1 reserves [0,0x2000) for boot/stack devices and refuses ELF loads there,
# so these tests are rebuilt as spike variants ($(B)/spike/%.elf: tests/link_spike.ld
# ORIGIN 0x20000 + -DMMU_CODE_VPN=0x20 makes the identity code-page leaves follow the
# link) and run with RAM -m0x2000:0x1FE000. Spike logs gp as x3; xhalt (CSR 0x3ff) is
# unknown to spike -> trap + loop, so the pin is "x3 0x00000001 appears in the commit
# log" (pass reached before xhalt). -DCODE_FLAGS=0x4B presets A on the identity code
# leaves: spike 1.1 has no ADUE mechanism on RV32 so it page-faults any access to a
# leaf with A=0; our CPU sets A silently (both allowed by the spec). L1 (interior)
# entries keep A/D/U clear - spike faults if a non-leaf PTE has them set (reserved).
# Excluded: t39_irq_gate (our CLINT PA is plain RAM for spike) and t31_sv32_ad (its
# whole pin IS the "walker sets A, no fault" behavior spike lacks). t43_sv32_mprv_umxr
# is EXCLUDED too: Spike 1.1.1-dev implements the load check as r || (x && mxr) with
# NO privilege gate - it lets an MPRV+MPP=U+MXR load of an x-only U page through (its
# commit log shows mem 0x00003000 read), while the spec (sail 0.16 access-control table
# "MXR applies when the effective privilege is s") faults it with cause 13. t43's U
# phase pins the SPEC side (ISS+RTL, against the spec); keeping it in the spike suite would
# make that golden-model deviation red. On the MPRV+MPP=U+MXR x-page LOAD path BOTH golden
# models deviate from the spec: spike 1.1.1-dev implements the load check as r || (x && mxr)
# with NO privilege gate, and pinned sail 0.16 likewise rescues it - while the spec (MXR
# applies when the EFFECTIVE privilege is s) faults it PF13. t42_sv32_amo is now INCLUDED:
# it pins only the spec-mandated must-fail SC rule (a second SC with no LR between MUST fail
# rd=1, both goldens implement SC-clears-reservation); an SC failing after an intervening
# plain store (our choice, pinned by self-written unpaged t19) is a legal spurious failure
# that both goldens are free to pass - not pinned in t42 any more. Spike mrets with MPP:=00
# instead of restoring MPP=M (c768_mstatus 0xe0080); tests re-arm MPP explicitly where it
# matters (t43/t42 do).  t112_sv32_stwalk hardcodes a flat identity-VPN code page
# (VPN 0), so it cannot run in the link_spike.ld layout (code at VPN 0x20); it is
# pinned by ISS+RTL in the mmu suite instead, like the other filter-outs below.
SPIKE_MMU_TESTS := $(filter-out t39_irq_gate t31_sv32_ad t43_sv32_mprv_umxr t112_sv32_stwalk,$(MMU_TESTS)) t48_vendor_csr
$(B)/spike:
	@mkdir -p $@
$(B)/spike/%.elf: tests/%.S tests/link_spike.ld | $(B)/spike
	$(CC) $(CCFLAGS) -DMMU_CODE_VPN=0x20 -DCODE_FLAGS=0x4B -nostdlib -Wl,-Ttests/link_spike.ld -Wl,-m,elf32lriscv -o $@ $<
$(B)/spike/t42_sv32_amo.elf: CCFLAGS := $(UA_CCFLAGS)
$(B)/spike/t110_sv32_uspf.elf: CCFLAGS := $(UA_CCFLAGS)
spike_tests: $(foreach t,$(SPIKE_MMU_TESTS),$(B)/spike/$(t).elf) spike_pin_check | $(B)
	@mkdir -p $(B)/spike/logs
	@bad=0; \
	  for t in $(SPIKE_MMU_TESTS); do \
	  timeout 60 $(SPIKE) --isa=rv32ima_zicsr_zifencei_zicntr -m0x2000:0x1FE000 --instructions=200000 --log-commits -l --log=$(B)/spike/logs/$${t}.log $(B)/spike/$${t}.elf >/dev/null 2>&1 || true; \
	  grep -q "x3  0x00000001" $(B)/spike/logs/$${t}.log || bad=$$((bad+1)); \
	 done; if [ $$bad -eq 0 ]; then echo "SPIKE_MMU_OK"; else echo "SPIKE_MMU $$bad FAILS"; exit 1; fi

# Spike commit log (golden per-instruction reference): compare with build/linux/cpu_retire.bin.
OPENBOOT_IFHDBG ?=
OPENBOOT_DBG ?=
SPIKE_MAX_INS ?= 4750000
# runner load addresses (must match the chosen/initrd + reg-clk nodes in the dtb)
INITRD_ADDR ?= 0x83ecda00
DTB_ADDR ?= 0x83e00000   # 0x82200000 collides with the 34MB kernel Image tail
SPIKE_CMP_MAX ?= 40000000
LINUX_CMP_ANCHOR ?= 0x80000000
# CLINT mtime calibration for the Linux boot compare vs pinned spike - runner
# side, NOT inside the CPU (clint_dev's hardware model is a plain 1-tick-per-
# retire counter; these -DMT_* only retune the Linux runner builds so RTL and
# spike timer IRQs land on the same retire):
#  * spike's CLINT advances mtime 1 tick per 100 retired insns (riscv-isa-sim
#    sim.h: INSNS_PER_RTC_TICK=100; sim.cc steps in INTERLEAVE=5000-insn
#    quanta then dev->tick(5000/100) -> +1 per 100 insns)
#  * spike ran OpenSBI-stub insns before our 0x8000_0000 retire anchor: boot
#    measured TIME=13600 at our-ins 1348769..1348824 -> seed in [11231,11249]
#    -> 11240 (mid). RTL: mt = (retires + SEED) / RATE.
MTIME_RATE ?= 100
MTIME_SEED ?= 11240
MT_DEFINE = -DMT_RATE=$(MTIME_RATE) -DMT_SEED=$(MTIME_SEED)
linux_mmu_spike_log: linux_mmu_build spike_pin_check | $(B)/linux/logs
	@mkdir -p $(B)/linux/logs
	@rm -f $(B)/linux/logs/linux_mmu_spike_commits.log $(B)/linux/logs/linux_mmu_spike_c.out
	@timeout 3300 sh -c '(sleep 120; printf "root\n"; sleep 10; printf "uname -a\n"; sleep 10; printf "cat /proc/cpuinfo\n"; sleep 10; printf "poweroff\n"; sleep 10) | $(SPIKE) --isa=rv32ima_zicsr_zifencei_zicntr -m64 --dtb=linux/linux_mmu.dtb --pmpregions=0 --instructions=$(SPIKE_MAX_INS) -l --log-commits --kernel=$(BR_MMU_OUT)/images/Image --initrd=$(BR_MMU_OUT)/images/rootfs.cpio $(BR_MMU_OUT)/images/fw_jump.elf > $(B)/linux/logs/linux_mmu_spike_c.out 2> $(B)/linux/logs/linux_mmu_spike_commits.log'
	@if grep -q "System simulated" $(B)/linux/logs/linux_mmu_spike_c.out; then echo "SPIKE LOG OK (capped at $(SPIKE_MAX_INS) insns; commit log in linux_mmu_spike_commits.log)"; else echo "SPIKE LOG FAIL"; exit 1; fi

# Compare pinned-spike retire stream vs RTL retire stream (boot). Needs both
# artifacts: linux_mmu_spike_log's commits log and run_openboot's retire bin.
# Exit 0 only when streams agree for the compared prefix (divergences fail).
linux_spike_cmp:
	@python3 tools/spike_rtl_cmp.py $(B)/linux/logs/linux_mmu_spike_commits.log $(B)/linux/cpu_retire.bin $(SPIKE_CMP_MAX) $(LINUX_CMP_ANCHOR)

# Detached deeper spike boot log (survives harness timeouts; poll the log).
linux_spike_deep: | $(B)/linux/logs
	@mkdir -p $(B)/linux/logs
	@rm -f $(B)/linux/logs/spike_deep_commits.log $(B)/linux/logs/spike_deep_c.out
	@setsid nohup timeout 3300 sh -c '(sleep 120; printf "root\n"; sleep 10; printf "uname -a\n"; sleep 10; printf "cat /proc/cpuinfo\n"; sleep 10; printf "poweroff\n"; sleep 10) | $(SPIKE) --isa=rv32ima_zicsr_zifencei_zicntr -m64 --dtb=linux/linux_mmu.dtb --pmpregions=0 --instructions=24000000 -l --log-commits --kernel=$(BR_MMU_OUT)/images/Image --initrd=$(BR_MMU_OUT)/images/rootfs.cpio $(BR_MMU_OUT)/images/fw_jump.elf > $(B)/linux/logs/spike_deep_c.out 2> $(B)/linux/logs/spike_deep_commits.log' &
	@echo "deep spike boot log detached (cap 24M insns) -> $(B)/linux/logs/spike_deep_commits.log"

linux_mmu_sim: $(B)/vlt_openboot/run_openboot linux/linux_mmu.dtb linux_mmu_build | $(B)/linux/logs
	@mkdir -p $(B)/linux/logs
	@INITRD_ADDR=$(INITRD_ADDR) DTB_ADDR=$(DTB_ADDR) RETIRE_BIN=$(B)/linux/cpu_retire.bin BOOT_LOG=$(B)/linux/cpu_boot.log STUCK_LIMIT=$(LINUX_STUCK_LIMIT) TRACE_MINPC=$(LINUX_TRACE_MINPC) ./$(B)/vlt_openboot/run_openboot $(BR_MMU_OUT)/images/fw_jump.bin $(BR_MMU_OUT)/images/Image $(BR_MMU_OUT)/images/rootfs.cpio linux/linux_mmu.dtb $(LINUX_SIM_CYCLES) prompt | tee $(B)/linux/logs/openboot.out
	@grep -q "^OPENBOOT OK" $(B)/linux/logs/openboot.out || { echo "L7 OPENBOOT SIM FAILED"; exit 1; }

# L7 checkpoint: save the boot state at CKPT_CYCLES, then restore and continue.
# OPENBOOT_HASH guards staleness: sha over every RTL file, the runner sources and
# the *frozen* input copies made by linux_mmu_ckpt_save; a mismatch means something
# changed since the save and restore refuses (#CKPT_STALE, exit 5).
CKPT_CYCLES ?= 300000000
CKPT_REC_START ?= 0
LINUX_TRACE_MAX ?= 20000000
linux_mmu_ckpt_save: $(B)/vlt_openboot/run_openboot linux/linux_mmu.dtb linux_mmu_build | $(B)/linux/logs
	@mkdir -p $(B)/linux/logs $(B)/linux/inputs
	@cp -p $(BR_MMU_OUT)/images/fw_jump.bin $(BR_MMU_OUT)/images/Image $(BR_MMU_OUT)/images/rootfs.cpio linux/linux_mmu.dtb $(B)/linux/inputs/
	@rm -f $(B)/linux/boot_ckpt.bin
	@H=$$( { sha256sum $(RTL) tb/run_linux.sv tb/run_openboot.cpp $(B)/linux/inputs/fw_jump.bin $(B)/linux/inputs/Image $(B)/linux/inputs/rootfs.cpio $(B)/linux/inputs/linux_mmu.dtb; echo "addr $(INITRD_ADDR) $(DTB_ADDR) mt $(MTIME_RATE) $(MTIME_SEED)"; } | sha256sum | cut -d' ' -f1); \
	echo "$$H" > $(B)/linux/boot_ckpt.hash; \
	INITRD_ADDR=$(INITRD_ADDR) DTB_ADDR=$(DTB_ADDR) TRACE_MAX=$(LINUX_TRACE_MAX) time ./$(B)/vlt_openboot/run_openboot $(B)/linux/inputs/fw_jump.bin $(B)/linux/inputs/Image $(B)/linux/inputs/rootfs.cpio $(B)/linux/inputs/linux_mmu.dtb $(CKPT_CYCLES) - '$(CKPT_REC_START)' save $(B)/linux/boot_ckpt.bin "$$H" $(B)/linux/cpu_retire.bin $(B)/linux/cpu_boot.log | tee $(B)/linux/logs/ckpt_save.out
	@grep -q "^#CKPT_SAVE" $(B)/linux/logs/ckpt_save.out || { echo "CKPT SAVE FAILED"; exit 1; }

linux_mmu_ckpt_restore: $(B)/vlt_openboot/run_openboot $(B)/linux/inputs/fw_jump.bin $(B)/linux/inputs/Image $(B)/linux/inputs/rootfs.cpio $(B)/linux/inputs/linux_mmu.dtb $(B)/linux/boot_ckpt.hash | $(B)/linux/logs
	@INITRD_ADDR=$(INITRD_ADDR) DTB_ADDR=$(DTB_ADDR) time ./$(B)/vlt_openboot/run_openboot $(B)/linux/inputs/fw_jump.bin $(B)/linux/inputs/Image $(B)/linux/inputs/rootfs.cpio $(B)/linux/inputs/linux_mmu.dtb $(LINUX_SIM_CYCLES) prompt 0 restore $(B)/linux/boot_ckpt.bin $(shell cat $(B)/linux/boot_ckpt.hash) $(B)/linux/cpu_retire.bin $(B)/linux/cpu_boot.log | tee $(B)/linux/logs/ckpt_restore.out
	@if grep -q "^#CKPT_STALE" $(B)/linux/logs/ckpt_restore.out; then echo "CKPT STALE (hash changed)"; exit 1; fi
	@grep -q "^OPENBOOT OK" $(B)/linux/logs/ckpt_restore.out || { echo "L7 CKPT-RESTORE SIM FAILED"; exit 1; }

# Capture a retire trace THROUGH the /init panic (no break on 'Kernel panic') for
# self-consistency checkers (memcheck/regcheck/ra_hunt). Restore from the boot
# checkpoint, run PANIC_CYCLES further cycles, append records (rec_start=0 ->
# everything from the restored cycle on) into $(B)/linux/panic_retire.bin.
PANIC_CYCLES ?= 4000000
linux_panic_trace: $(B)/vlt_openboot/run_openboot $(B)/linux/boot_ckpt.hash $(B)/linux/inputs/linux_mmu.dtb | $(B)/linux/logs
	@rm -f $(B)/linux/panic_retire.bin
	@INITRD_ADDR=$(INITRD_ADDR) DTB_ADDR=$(DTB_ADDR) PAST_PANIC=1 time ./$(B)/vlt_openboot/run_openboot $(B)/linux/inputs/fw_jump.bin $(B)/linux/inputs/Image $(B)/linux/inputs/rootfs.cpio $(B)/linux/inputs/linux_mmu.dtb $(PANIC_CYCLES) - 0 restore $(B)/linux/boot_ckpt.bin $(shell cat $(B)/linux/boot_ckpt.hash) $(B)/linux/panic_retire.bin $(B)/linux/panic_boot.log | tee $(B)/linux/logs/panic_trace.out
	@if grep -q "^#CKPT_STALE" $(B)/linux/logs/panic_trace.out; then echo "CKPT STALE (hash changed)"; exit 1; fi
	@echo "panic trace: $(B)/linux/panic_retire.bin (rec_start=0, past_panic)"

# SCDBG3 cache-watch run: build a SEPARATE savable model with -DSCDBG3 (cache32 prints
# hit/off/want/have/tag/epoch/word and ST for physical 0x8285_0000). Save a ckpt at
# SCDBG_SAVE (rec_start suppresses early trace), restore past the panic.
SCDBG_SAVE ?= 211600000
linux_panic_dbg: $(B)/linux/inputs/linux_mmu.dtb linux_mmu_build | $(B)/linux/logs
	@mkdir -p $(B)/vlt_scdbg
	@verilator --cc --exe --savable --Wall -O2 --x-assign fast --x-initial fast -DSCDBG3 $(MT_DEFINE) -DLINUX -DLINUX_DEBUG -DCACHE_LAT=1 --top-module run_linux --Mdir $(B)/vlt_scdbg -o run_openboot $(RTL) tb/run_linux.sv $(CURDIR)/tb/run_openboot.cpp
	@$(MAKE) -C $(B)/vlt_scdbg -f Vrun_linux.mk OPT_FAST="-O2 -DLINUX_DEBUG -DSCDBG3" run_openboot -j 4
	@rm -f $(B)/linux/panic_scdbg.bin $(B)/linux/ckpt_scdbg.bin
	@INITRD_ADDR=$(INITRD_ADDR) DTB_ADDR=$(DTB_ADDR) PAST_PANIC=1 ./$(B)/vlt_scdbg/run_openboot $(B)/linux/inputs/fw_jump.bin $(B)/linux/inputs/Image $(B)/linux/inputs/rootfs.cpio $(B)/linux/inputs/linux_mmu.dtb $(SCDBG_SAVE) - '$(SCDBG_SAVE)' save $(B)/linux/ckpt_scdbg.bin x $(B)/linux/panic_scdbg.bin $(B)/linux/panic_scdbg.log > $(B)/linux/logs/panic_scdbg_save.out
	@INITRD_ADDR=$(INITRD_ADDR) DTB_ADDR=$(DTB_ADDR) PAST_PANIC=1 ./$(B)/vlt_scdbg/run_openboot $(B)/linux/inputs/fw_jump.bin $(B)/linux/inputs/Image $(B)/linux/inputs/rootfs.cpio $(B)/linux/inputs/linux_mmu.dtb 3400000 - $(SCDBG_SAVE) restore $(B)/linux/ckpt_scdbg.bin x $(B)/linux/panic_scdbg.bin $(B)/linux/panic_scdbg.log > $(B)/linux/logs/panic_scdbg.out
	@grep -c 'SCDBG' $(B)/linux/logs/panic_scdbg.out
	@echo "scdbg panic trace: $(B)/linux/panic_scdbg.bin"

# ---- Watch 1 peripherals ----
DISP_DMA_RTL := rtl/disp_dma.sv

.PHONY: disp_dma_lint disp_dma_test

disp_dma_lint:
	verilator --lint-only -Wall $(DISP_DMA_RTL)

$(B)/vlt_disp_dma/disp_dma_tb: $(DISP_DMA_RTL) tb/disp_dma_tb.sv | $(B)
	verilator --binary --Wall --timing -O2 --top-module disp_dma_tb --Mdir $(B)/vlt_disp_dma -o disp_dma_tb $(DISP_DMA_RTL) tb/disp_dma_tb.sv

disp_dma_test: disp_dma_lint $(B)/vlt_disp_dma/disp_dma_tb
	@mkdir -p $(B)/disp_dma
	./$(B)/vlt_disp_dma/disp_dma_tb +ppm=$(B)/disp_dma/frame.ppm

# GW5A multiply/divide unit against the RV32M definitions, with the
# behavioural multiplier and with the MULT27X36 simulation model.
# Watch 1 SoC (rtl/soc): CPU + Wishbone bus + boot ROM, RAM, CLINT, PLIC,
# UARTs, SYSCTL, DISP_DMA. `make soc_test` runs tests/soc/soc_selftest.S from
# the boot ROM in Verilator.
SOC_RTL := rtl/soc/soc_defs.sv rtl/top_pipe.sv rtl/mmu.sv rtl/ctrl.sv rtl/imm32.sv rtl/alu.sv \
  rtl/regs32.sv rtl/btb.sv rtl/ldext.sv rtl/branch.sv rtl/store.sv rtl/fwd.sv rtl/ldst.sv \
  rtl/bpif.sv rtl/ifdec.sv rtl/csrs_pipe.sv rtl/fetch_pred.sv rtl/clint_dev.sv rtl/csrs_m.sv \
  rtl/mdiu_gw5a.sv rtl/mem/icache.sv rtl/mem/dcache.sv rtl/mem/wb_arb2.sv rtl/soc/cache32_soc.sv rtl/soc/nand_ctrl.sv rtl/soc/w1_fbq.sv \
  rtl/soc/w1_bus.sv rtl/soc/wb_mem.sv rtl/soc/sysctl.sv rtl/soc/w1_gfx.sv rtl/soc/clint_wb.sv rtl/soc/plic.sv \
  rtl/soc/uart16550.sv rtl/soc/sdram_ctrl.sv rtl/disp_dma.sv rtl/agb2d/agb2d_mul12.sv rtl/agb2d/agb2d_cache.sv rtl/agb2d/agb2d.sv rtl/soc/w1_soc.sv
# SOC_CPU=v2: the same SoC with the 7-stage core
SOC_CPU ?= v1
ifeq ($(SOC_CPU),v2)
SOC_RTL := rtl/soc/soc_defs.sv $(V2_RTL) rtl/soc/w1_bus.sv rtl/soc/wb_mem.sv rtl/soc/sysctl.sv rtl/soc/w1_gfx.sv rtl/soc/nand_ctrl.sv rtl/soc/w1_fbq.sv \
  rtl/agb2d/agb2d_mul12.sv rtl/agb2d/agb2d_cache.sv rtl/agb2d/agb2d.sv \
  rtl/soc/clint_wb.sv rtl/soc/plic.sv rtl/soc/uart16550.sv rtl/soc/sdram_ctrl.sv rtl/disp_dma.sv \
  rtl/soc/w1_soc.sv
endif
# the SoC testbench counts the v2 core's WFI sleep cycles
SOC_VDEF := $(if $(filter v2,$(SOC_CPU)),-DW1_SOC_V2)

$(B)/soc/%.hex: tests/soc/%.S tests/soc/soc.ld tests/soc/platform.inc
	@mkdir -p $(B)/soc
	$(CC) $(CCFLAGS) -nostdlib -T tests/soc/soc.ld -Wl,-m,elf32lriscv -o $(B)/soc/$*.elf $<
	riscv64-unknown-elf-objcopy -O binary $(B)/soc/$*.elf $(B)/soc/$*.bin
	python3 tools/bin2hex.py $(B)/soc/$*.bin $@

# the NAND boot ROM (contract §8-§9) is C with a start-up stub; no .data or
# .bss, at most the 12 KB of BOOT_ROM
$(B)/soc/boot_nand.hex: tests/soc/boot_nand.S tests/soc/boot_nand.c tests/soc/soc.ld tests/soc/platform.inc
	@mkdir -p $(B)/soc
	$(CC) -march=rv32im_zicsr_zifencei -mabi=ilp32 -Os -ffreestanding -fno-builtin -nostdlib -Wall -Wextra \
	  -T tests/soc/soc.ld -Wl,-m,elf32lriscv -o $(B)/soc/boot_nand.elf tests/soc/boot_nand.S tests/soc/boot_nand.c
	riscv64-unknown-elf-objcopy -O binary $(B)/soc/boot_nand.elf $(B)/soc/boot_nand.bin
	@n=$$(stat -c %s $(B)/soc/boot_nand.bin); echo "boot_nand: $$n bytes of 12288"; [ $$n -le 12288 ]
	python3 tools/bin2hex.py $(B)/soc/boot_nand.bin $@

$(B)/vlt_soc/soc_tb: $(SOC_RTL) tb/w1_soc_tb.sv tb/sdram_model.sv tb/spinand_model.sv
	verilator --binary --Wall --timing -O2 $(SOC_VDEF) -DROM_HEX='"$(B)/soc/soc_selftest.hex"' --Mdir $(B)/vlt_soc -o soc_tb $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv

# `make psram_test`: psram_ctrl (the watch's Octal DDR PSRAM) against the
# datasheet model tb/aps_psram_model.sv. The unit test runs random reads,
# bursts and masked writes with the PSRAM's output delay swept across the
# byte window, refresh pushouts and half of each byte unusable (calibration
# must pick the right capture edge); then the v2 SoC built with the PSRAM
# (-DW1_RAM_PSRAM) runs the boot-ROM self-test and CoreMark from it (CRCs
# checked; the run is too short for CoreMark's own 10 s rule).
PSB    := $(B)/psram
PS_VLT := verilator --binary --timing -O2 --timescale 1ns/1ps
PS_RTL := $(filter-out rtl/soc/sdram_ctrl.sv,$(SOC_RTL)) rtl/soc/psram_ctrl.sv rtl/soc/psram_phy.sv
.PHONY: psram_test
$(PSB)/vlt/ptb: rtl/soc/psram_ctrl.sv rtl/soc/psram_phy.sv tb/aps_psram_model.sv tb/psram_tb.sv
	@mkdir -p $(PSB)
	verilator --lint-only -Wall rtl/soc/psram_ctrl.sv rtl/soc/psram_phy.sv --top-module psram_ctrl
	$(PS_VLT) -Wno-fatal -Wno-lint -Wno-style --Mdir $(PSB)/vlt -o ptb $^ --top-module psram_tb > /dev/null
$(PSB)/soc/zsim: $(PS_RTL) tb/aps_psram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv $(B)/soc/soc_selftest.hex
	@mkdir -p $(PSB)/soc
	$(PS_VLT) --Wall -DW1_SOC_V2 -DW1_RAM_PSRAM -DROM_HEX='"$(B)/soc/soc_selftest.hex"' --Mdir $(PSB)/soc -o zsim \
	  $(PS_RTL) tb/aps_psram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
$(PSB)/cm/zsim: $(PS_RTL) tb/aps_psram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv $(B)/soc/boot_ram.hex
	@mkdir -p $(PSB)/cm
	$(PS_VLT) --Wall -DW1_SOC_V2 -DW1_RAM_PSRAM -DROM_HEX='"$(B)/soc/boot_ram.hex"' -DPASS_STR='"GFXBENCH DONE"' \
	  -DMAX_CYCLES=60000000 --Mdir $(PSB)/cm -o zsim $(PS_RTL) tb/aps_psram_model.sv \
	  tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
psram_test:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) psram_test
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(PSB)/vlt/ptb $(PSB)/soc/zsim $(PSB)/cm/zsim $(GFXB)/cm_ram.hex
	@ok=1; for a in "0.6 0" "0.6 3" "1.2 1" "0.2 3 0.5" "0.8 3 0.5" "1.4 3 0.5" "1.7 1 0.4"; do \
	  set -- $$a; r=$$(./$(PSB)/vlt/ptb +t_out=$$1 +push_every=$$2 +t_settle=$${3:-0} | grep -E "PSRAM (PASS|FAIL)" | head -1); \
	  echo "t_out=$$1 push_every=$$2 t_settle=$${3:-0}: $$r"; echo "$$r" | grep -q PASS || ok=0; done; \
	./$(PSB)/soc/zsim > $(PSB)/selftest.log; \
	echo "SoC self-test: $$(grep -E 'TEST (PASSED|FAILED)' $(PSB)/selftest.log)"; grep -q "TEST PASSED" $(PSB)/selftest.log || ok=0; \
	./$(PSB)/cm/zsim +ram=$(GFXB)/cm_ram.hex +words=$$(wc -l < $(GFXB)/cm_ram.hex) > $(PSB)/coremark.log; \
	t=$$(sed -n 's/^Total ticks *: *//p' $(PSB)/coremark.log); \
	echo "CoreMark from PSRAM: $(CM_SOC_ITER) iterations in $$t cycles, $$(echo "scale=2; $(CM_SOC_ITER) * 1000000 / $$t" | bc) per MHz"; \
	grep -q "TEST PASSED" $(PSB)/coremark.log || ok=0; \
	[ $$(grep -cE 'crclist *: 0xe714|crcmatrix *: 0x1fd7|crcstate *: 0x8e3a' $(PSB)/coremark.log) = 3 ] || ok=0; \
	[ $$ok = 1 ] && echo "psram_test: TEST PASSED" || { echo "psram_test: TEST FAILED"; exit 1; }
endif

# `make psram_timing`: psram_ctrl alone, place and route on the GW5A-25 at
# 75 MHz over 3 seeds (fpga/primer25k/psram_timing_top.sv drives it with
# pseudo-random traffic)
.PHONY: psram_timing
psram_timing:
	@mkdir -p $(PSB)/timing
	$(OSS_BIN)/yosys -q -l $(PSB)/timing/syn.log -p 'read_verilog -sv rtl/soc/psram_ctrl.sv rtl/soc/psram_phy.sv fpga/primer25k/psram_timing_top.sv; synth_gowin -family gw5a -top psram_timing_top -json $(PSB)/timing/t.json' > /dev/null 2>&1
	@for seed in 1 2 3; do \
	  $(OSS_BIN)/nextpnr-himbaechel --json $(PSB)/timing/t.json --write $(PSB)/timing/p.json --device $(GOWIN_DEVICE) \
	    --vopt family=$(GOWIN_FAMILY) --vopt cst=fpga/primer25k/psram_timing.cst --freq 75 --seed $$seed > $(PSB)/timing/pnr$$seed.log 2>&1 \
	    || { echo "seed $$seed: place and route failed"; exit 1; }; \
	  echo "seed $$seed: $$(grep 'Max frequency' $(PSB)/timing/pnr$$seed.log | tail -1 | sed 's/Info: //')"; \
	  grep -q "FAIL at" $(PSB)/timing/pnr$$seed.log && exit 1 || true; \
	done

# `make nand_test`: nand_ctrl (the watch's SPI NAND, XT26G08D) against the
# datasheet model tb/spinand_model.sv: the unit test (pins high-Z until
# BUS_EN, ID, unlock, QE, bad-block mark, erase, program and read back on one
# line and on four, three clock dividers, late sampling, ECC status, a failed
# program, the interrupt), then bench/soc/nand_test.c on the v2 SoC.
NDB := $(B)/nand
.PHONY: nand_test
$(NDB)/vlt/ntb: rtl/soc/nand_ctrl.sv tb/spinand_model.sv tb/nand_tb.sv
	@mkdir -p $(NDB)
	verilator --lint-only -Wall rtl/soc/nand_ctrl.sv
	verilator --binary --timing -Wno-fatal -Wno-lint -Wno-style --timescale 1ns/1ps -O2 --Mdir $(NDB)/vlt -o ntb \
	  $^ --top-module nand_tb > /dev/null
$(NDB)/nand_test.elf: bench/soc/nand_test.c $(SOCB_DEPS)
	@mkdir -p $(NDB)
	$(CC) $(SOCB_CFLAGS) -o $@ $(SOCB_SRCS) bench/soc/nand_test.c
$(NDB)/nand_test.hex: $(NDB)/nand_test.elf
	$(OC) -O binary $< $(NDB)/nand_test.bin && python3 tools/bin2hex.py $(NDB)/nand_test.bin $@
$(NDB)/soc/zsim: $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv $(B)/soc/boot_ram.hex
	@mkdir -p $(NDB)/soc
	verilator --binary --Wall --timing -O2 $(SOC_VDEF) -DROM_HEX='"$(B)/soc/boot_ram.hex"' -DPASS_STR='"NAND PASS"' \
	  -DMAX_CYCLES=30000000 --Mdir $(NDB)/soc -o zsim $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv \
	  tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
nand_test:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) nand_test
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(NDB)/vlt/ntb $(NDB)/soc/zsim $(NDB)/nand_test.hex
	@ok=1; r=$$(./$(NDB)/vlt/ntb +bad=5 +ecc_row=963 +ecc=1 | grep -E "^NAND"); echo "unit: $$r"; \
	echo "$$r" | grep -q "NAND PASS" || ok=0; \
	./$(NDB)/soc/zsim +ram=$(NDB)/nand_test.hex +words=$$(wc -l < $(NDB)/nand_test.hex) +bad=2 > $(NDB)/soc.log; \
	echo "SoC: $$(grep -E '^(NAND|bad|ID)' $(NDB)/soc.log | tr '\n' ' ')$$(grep -E '^#NAND' $(NDB)/soc.log)"; \
	grep -q "TEST PASSED" $(NDB)/soc.log || ok=0; \
	[ $$ok = 1 ] && echo "nand_test: TEST PASSED" || { echo "nand_test: TEST FAILED"; exit 1; }
endif

# `make fbq_test`: the HOME image (-DW1_HOME: no GFX, the DISP_QSPI
# framebuffer streamer) runs bench/soc/fbq_test.c on the panel model set up
# as the real module; tools/fbq_check.py checks every pixel.
FQB := $(B)/fbq
.PHONY: fbq_test
$(FQB)/fbq_test.elf: bench/soc/fbq_test.c $(SOCB_DEPS)
	@mkdir -p $(FQB)
	$(CC) $(SOCB_CFLAGS) -o $@ $(SOCB_SRCS) bench/soc/fbq_test.c
$(FQB)/fbq_test.hex: $(FQB)/fbq_test.elf
	$(OC) -O binary $< $(FQB)/fbq_test.bin && python3 tools/bin2hex.py $(FQB)/fbq_test.bin $@
$(FQB)/soc/zsim: $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv $(B)/soc/boot_ram.hex
	@mkdir -p $(FQB)/soc
	verilator --binary --Wall --timing -O2 $(SOC_VDEF) -DW1_HOME -DROM_HEX='"$(B)/soc/boot_ram.hex"' -DPASS_STR='"FBQ PASS"' \
	  -DMAX_CYCLES=40000000 --Mdir $(FQB)/soc -o zsim $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv \
	  tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
fbq_test:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) fbq_test
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(FQB)/soc/zsim $(FQB)/fbq_test.hex
	./$(FQB)/soc/zsim +ram=$(FQB)/fbq_test.hex +words=$$(wc -l < $(FQB)/fbq_test.hex) +panel_real \
	  +dump=$(FQB)/panel.dump > $(FQB)/soc.log
	@grep -E "^frames|FBQ|^#PANEL|TEST" $(FQB)/soc.log
	@grep -q "TEST PASSED" $(FQB)/soc.log
	python3 tools/fbq_check.py $(FQB)/panel.dump
endif

# sdram_ctrl against the timing-checking SDRAM model
$(B)/vlt_sdram/sdram_tb: rtl/soc/sdram_ctrl.sv tb/sdram_model.sv tb/sdram_ctrl_tb.sv
	@mkdir -p $(B)/vlt_sdram
	verilator --binary --Wall --timing -O2 --Mdir $(B)/vlt_sdram -o sdram_tb $^

# Zephyr on the SoC in Verilator (zephyr/: out-of-tree SoC `w1`, board
# `w1_sim`). The boot ROM stub jumps to RAM, where the testbench preloads the
# image. `make zephyr_test` runs hello_world and zephyr/apps/w1_selftest
# (timer interrupts, k_timer, thread switching).
ZEPHYR_VENV ?= $(HOME)/tools/zephyr-venv
ZEPHYR_BASE ?= $(HOME)/tools/zephyr
ZEPHYR_ENV  := . $(ZEPHYR_VENV)/bin/activate && ZEPHYR_BASE=$(ZEPHYR_BASE) \
               ZEPHYR_TOOLCHAIN_VARIANT=cross-compile CROSS_COMPILE=/usr/bin/riscv64-unknown-elf-

# the v2 core has the ITCM / DTCM: Zephyr places .itcm / .dtcm_* there
ZEPHYR_TCM := $(if $(filter v2,$(SOC_CPU)),-DEXTRA_DTC_OVERLAY_FILE=$(CURDIR)/zephyr/boards/watch1/w1_sim/w1_sim_tcm.overlay)
# zephyr_run APP_DIR,NAME,PASS_STRING,MAX_CYCLES[,SIM_ARGS[,VERILATOR_DEFINES]]
define zephyr_run
	$(ZEPHYR_ENV) west build -p auto -b w1_sim -d $(B)/zephyr/$(2) $(1) -- -DZEPHYR_EXTRA_MODULES=$(CURDIR) $(ZEPHYR_TCM) $(ZEPHYR_EXTRA) > $(B)/zephyr/$(2).build.log 2>&1 || { tail -20 $(B)/zephyr/$(2).build.log; exit 1; }
	riscv64-unknown-elf-objcopy -O binary $(B)/zephyr/$(2)/zephyr/zephyr.elf $(B)/zephyr/$(2).bin
	python3 tools/bin2hex.py $(B)/zephyr/$(2).bin $(B)/zephyr/$(2).hex
	verilator --binary --Wall --timing -O2 $(SOC_VDEF) $(6) -DROM_HEX='"$(B)/soc/boot_ram.hex"' -DRAM_HEX='"$(B)/zephyr/$(2).hex"' \
	  -DRAM_WORDS=$$(wc -l < $(B)/zephyr/$(2).hex) -DPASS_STR='"$(3)"' -DMAX_CYCLES=$(4) \
	  --Mdir $(B)/vlt_zephyr_$(2) -o zsim $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
	./$(B)/vlt_zephyr_$(2)/zsim $(5) | tee $(B)/zephyr/$(2).log | grep -v "^- "
	grep -q "TEST PASSED" $(B)/zephyr/$(2).log
endef

# `make zephyr_boards`: build (no run) the apps for the real boards:
# w1_primer25k (the sandbox, loaded over the serial loader) and w1_watch
# (the watch: 64 MB PSRAM, NAND, ESP32 link, booted from NAND).
define zephyr_board_build
	$(ZEPHYR_ENV) west build -p auto -b $(1) -d $(B)/zboards/$(1)_$(notdir $(2)) $(2) -- -DZEPHYR_EXTRA_MODULES=$(CURDIR) \
	  > $(B)/zboards/$(1)_$(notdir $(2)).log 2>&1 || { tail -20 $(B)/zboards/$(1)_$(notdir $(2)).log; exit 1; }
	@echo "$(1) $(notdir $(2)): $$(stat -c %s $(B)/zboards/$(1)_$(notdir $(2))/zephyr/zephyr.bin) bytes"
endef
.PHONY: zephyr_boards
zephyr_boards:
	@mkdir -p $(B)/zboards
	$(call zephyr_board_build,w1_primer25k,zephyr/apps/w1_selftest)
	$(call zephyr_board_build,w1_primer25k,zephyr/apps/w1_clock)
	$(call zephyr_board_build,w1_watch,zephyr/apps/w1_clock)
	$(call zephyr_board_build,w1_watch,zephyr/apps/w1_save_test)

.PHONY: zephyr_test
zephyr_test: $(B)/soc/boot_ram.hex
	@mkdir -p $(B)/zephyr
	$(call zephyr_run,$(ZEPHYR_BASE)/samples/hello_world,hello_world,Hello World!,3000000)
	$(call zephyr_run,zephyr/apps/w1_selftest,w1_selftest,W1 ZEPHYR PASS,20000000)
	@$(MAKE) --no-print-directory B=$(B) zephyr_gfx_test
	@$(MAKE) --no-print-directory B=$(B) zephyr_fbq_test
	@$(MAKE) --no-print-directory B=$(B) zephyr_clock_test
	@$(MAKE) --no-print-directory B=$(B) zephyr_save_test

# `make zephyr_gfx_test`: the GFX driver (zephyr/drivers/gfx) with the Orbit
# demo on the panel model set up as the real module (+panel_real: column
# offset 6, TE only after TEON, QSPI mode and RGB565 required); the last frame (frame 3) must match tools/gfx_ref.py
# rendering the same scene computed on the PC, pixel for pixel. The frame is
# saved as $(B)/zephyr/w1_orbit.png.
.PHONY: zephyr_gfx_test
zephyr_gfx_test: $(B)/soc/boot_ram.hex
	@mkdir -p $(B)/zephyr
	$(call zephyr_run,zephyr/apps/w1_orbit,w1_orbit,W1 GFX PASS,40000000,+panel_real +dump=$(B)/zephyr/w1_orbit.dump)
	cc -O2 -Wall -Izephyr/apps/w1_orbit/src -o $(B)/zephyr/orbit_host tools/orbit_host.c zephyr/apps/w1_orbit/src/orbit_scene.c
	./$(B)/zephyr/orbit_host 3 > $(B)/zephyr/orbit_scene.json
	python3 tools/orbit_check.py $(B)/zephyr/orbit_scene.json $(B)/zephyr/w1_orbit.dump $(B)/zephyr/w1_orbit.png

# `make zephyr_fbq_test`: the HOME image (-DW1_HOME) with the display
# streamer's Zephyr driver (zephyr/drivers/display, display_write()) on the
# panel model set up as the real module; the panel's picture must match
# bench/soc/fbq_test.c's, pixel for pixel (tools/fbq_check.py).
.PHONY: zephyr_fbq_test
zephyr_fbq_test: $(B)/soc/boot_ram.hex
	@mkdir -p $(B)/zephyr
	$(call zephyr_run,zephyr/apps/w1_fbq_demo,w1_fbq_demo,W1 FBQ PASS,40000000,+panel_real +dump=$(B)/zephyr/w1_fbq_demo.dump,-DW1_HOME)
	python3 tools/fbq_check.py $(B)/zephyr/w1_fbq_demo.dump

# `make zephyr_clock_test`: zephyr/apps/w1_clock, the HOME watch face (LVGL
# on the display streamer), until it has redrawn two seconds; the panel's
# picture is checked in outline and saved as $(B)/zephyr/w1_clock.png.
.PHONY: zephyr_clock_test
zephyr_clock_test: $(B)/soc/boot_ram.hex
	@mkdir -p $(B)/zephyr
	$(call zephyr_run,zephyr/apps/w1_clock,w1_clock,W1 CLOCK PASS,150000000,+panel_real +dump=$(B)/zephyr/w1_clock.dump,-DW1_HOME)
	python3 tools/clock_check.py $(B)/zephyr/w1_clock.dump $(B)/zephyr/w1_clock.png

# `make zephyr_save_test`: the save partition through the NAND driver on the
# SoC with the NAND model (zephyr/apps/w1_save_test), block 130 bad.
.PHONY: zephyr_save_test
zephyr_save_test: $(B)/soc/boot_ram.hex
	@mkdir -p $(B)/zephyr
	$(call zephyr_run,zephyr/apps/w1_save_test,w1_save_test,W1 SAVE PASS,150000000,+bad=130)

# `make zephyr_clock_prof`: W1 Clock on the v2 core (the HOME image's) with
# the testbench's profiler over the one-second redraws (the app holds
# SYSCTL.SCRATCH at 1 while it redraws); tools/prof.py prints where the
# cycles went. PROF_ARGS="+prof_fn=ADDR +prof_calls=FILE" adds call sites.
PROF_FROM ?= 0
.PHONY: zephyr_clock_prof
zephyr_clock_prof:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) zephyr_clock_prof
else
	@mkdir -p $(B)/zephyr
	$(call zephyr_run,zephyr/apps/w1_clock,w1_clock_prof,W1 CLOCK 10 s,250000000,+panel_real +prof=$(B)/zephyr/w1_clock.prof +prof_from=$(PROF_FROM) +prof_scratch $(PROF_ARGS),-DW1_HOME -DW1_PROF)
	python3 tools/prof.py $(B)/zephyr/w1_clock.prof $(B)/zephyr/w1_clock_prof/zephyr/zephyr.elf 30
endif

# `make nand_boot_test`: the NAND boot ROM (tests/soc/boot_nand.c) on the
# HOME SoC with the ESP32 link model: HELLO / HELLO_RSP, then w1_fbq_demo
# (540 KB, three NAND blocks) from fw_a with block 53 marked bad, copied to
# RAM and started; its panel picture must be right. A second run flips one
# payload byte: the ROM must refuse the image ("NAND BOOT FAIL payload crc").
# `make esp_host_test`: the link engine (common/w1link) and the ESP32's FPGA
# logic (esp32/w1esp) on the PC: the codec, two links over a
# lossy line, configuration and slot selection against a fake NAND and
# FPGA, the boot deadlines, the heartbeat watchdog, shutdown, touch gestures;
# the Gadgetbridge layer (tests/esp32/test_gb.c) and the haptic driver
# against a DRV2605L register model (tests/esp32/test_haptic.c).
W1LINK_SRC := common/w1link/w1link.c
W1ESP_SRC := esp32/w1esp/w1_esp.c esp32/w1esp/w1_touch.c esp32/w1esp/w1_gb.c esp32/w1esp/w1_haptic.c \
  esp32/w1esp/w1_gowin.c esp32/w1esp/w1_console.c common/w1assets/w1_assets.c common/w1save/w1save.c
W1ESP_INC := -Icommon/w1link -Iesp32/w1esp/include -Icommon/w1assets -Icommon/w1save
# ---- Watch 1's own Game Boy Color core (docs/watch1/GBC.md)
.PHONY: gbc_deps gbc_cpu_test gbc_sys_tb gbc_test gbc_mcu_test gbc_fw gbc_console_test console_timing \
  gbc_dev_test gbc_dev_bitstream flash_gbc_dev
GBT ?= deps/gbtests
GBC_RTL = rtl/gbc/gbc_cpu.sv rtl/gbc/gbc_timer.sv rtl/gbc/gbc_cart.sv rtl/gbc/gbc_ppu.sv rtl/gbc/gbc_apu.sv rtl/gbc/gbc_core.sv
gbc_deps:
	@mkdir -p deps
	@if [ ! -d deps/sm83 ]; then git clone -q $(SM83_URL) deps/sm83 && git -C deps/sm83 checkout -q $(SM83_REV); fi
	@mkdir -p $(GBT)
	@if [ ! -d $(GBT)/blargg ]; then git clone -q $(BLARGG_URL) $(GBT)/blargg && git -C $(GBT)/blargg checkout -q $(BLARGG_REV); fi
	@if [ ! -f $(GBT)/cgb-acid2.gbc ]; then curl -sfL -o $(GBT)/cgb-acid2.gbc $(CGBACID_URL)/releases/download/v1.1/cgb-acid2.gbc && \
	  curl -sfL -o $(GBT)/cgb-acid2-reference.png $(CGBACID_RAW)/img/reference.png; fi
	@if [ ! -f $(GBT)/dmg-acid2.gb ]; then curl -sfL -o $(GBT)/dmg-acid2.gb $(DMGACID_URL)/releases/download/v1.0/dmg-acid2.gb && \
	  curl -sfL -o $(GBT)/dmg-acid2-reference-cgb.png $(DMGACID_RAW)/img/reference-cgb.png; fi
	@if [ ! -d $(GBT)/mooneye ]; then curl -sfL -o $(GBT)/mts.tar.gz $(MTS_URL) && \
	  [ "$$(sha256sum $(GBT)/mts.tar.gz | cut -d' ' -f1)" = "$(MTS_SHA256)" ] && \
	  mkdir -p $(GBT)/mooneye && tar -xzf $(GBT)/mts.tar.gz -C $(GBT)/mooneye --strip-components=1; fi
	@echo "gbc_deps: sm83 tests $$(git -C deps/sm83 rev-parse --short HEAD), Blargg $$(git -C $(GBT)/blargg rev-parse --short HEAD), acid2, Mooneye $(MTS_BUILD)"

gbc_test: gbc_sys_tb
	@[ -d $(GBT)/mooneye ] || { echo "test ROMs not found in $(GBT): run 'make gbc_deps'" >&2; exit 1; }
	python3 tools/gbc_ei_halt_rom.py $(B)/gbc/ei_halt.gb
	python3 tools/gbc_tests.py $(GBT) $(B)/gbc/vsys/gbc_sys_tb $(B)/gbc/shots $(B)/gbc/ei_halt.gb

# the console shell's controller against riscv-tests rv32ui; left out: fence_i
# (rewrites its own code) and ma_data (misaligned loads and stores), which the
# controller does not support
GBC_MCU_UI := $(filter-out fence_i ma_data,$(notdir $(basename $(wildcard $(UI_DIR)/*.S))))
gbc_mcu_test: need_rvtests $(addprefix $(B)/ui/,$(addsuffix .hex,$(GBC_MCU_UI)))
	@mkdir -p $(B)/gbc
	@verilator --binary -Wall -Wno-fatal --top-module gbc_mcu_tb --Mdir $(B)/gbc/vmcu -o gbc_mcu_tb \
	  rtl/gbc/gbc_mcu.sv tb/gbc_mcu_tb.sv > $(B)/gbc/vmcu.log 2>&1 || { grep -m5 -i error $(B)/gbc/vmcu.log; exit 1; }
	@n=0; f=0; for t in $(GBC_MCU_UI); do r=$$($(B)/gbc/vmcu/gbc_mcu_tb +hex=$(B)/ui/$$t.hex | grep -E "^(PASS|FAIL|TIMEOUT)"); \
	  n=$$((n+1)); case "$$r" in PASS*) ;; *) f=$$((f+1)); echo "$$r";; esac; done; \
	  echo "gbc_mcu: $$n rv32ui tests, $$f failed"; [ $$f = 0 ]

# the console shell's firmware (fw/gbc_shell), RV32I for gbc_mcu, as a hex
# for the shell's 16 KB RAM
GBC_FW_SRC = fw/gbc_shell/start.S fw/gbc_shell/main.c common/w1link/w1link.c
gbc_fw: $(B)/gbc/fw/gbc_shell.hex
$(B)/gbc/fw/gbc_shell.hex: $(GBC_FW_SRC) fw/gbc_shell/link.ld fw/gbc_shell/string.h common/w1link/w1link.h common/w1link/w1proto.h
	@mkdir -p $(B)/gbc/fw
	$(CC) -march=rv32i_zicsr -mabi=ilp32 -Os -ffreestanding -fno-builtin -nostdlib -Wall -Wextra \
	  -Ifw/gbc_shell -Icommon/w1link -Wl,-T,fw/gbc_shell/link.ld -Wl,--gc-sections -ffunction-sections \
	  -o $(B)/gbc/fw/gbc_shell.elf $(GBC_FW_SRC) -lgcc
	$(OC) -O binary $(B)/gbc/fw/gbc_shell.elf $(B)/gbc/fw/gbc_shell.bin
	python3 tools/bin2hex.py $(B)/gbc/fw/gbc_shell.bin $@
	@riscv64-unknown-elf-size $(B)/gbc/fw/gbc_shell.elf | tail -1

# the whole console bitstream against the board's models: the shell
# firmware loads cgb-acid2 from the NAND model, the ESP32 model drives the
# link, and the panel model's picture must be the reference at 2x
GBC_SHELL_RTL = $(GBC_RTL) rtl/gbc/gbc_mcu.sv rtl/gbc/gbc_shell.sv rtl/soc/uart16550.sv \
  rtl/soc/nand_ctrl.sv rtl/soc/w1_fbq.sv rtl/soc/psram_ctrl.sv rtl/soc/psram_phy.sv
GBC_CON_TB = tb/aps_psram_model.sv tb/spinand_model.sv tb/co5300_model.sv tb/esp_console_dpi.sv \
  tb/gbc_console_tb.sv
$(B)/gbc/vcon/gbc_console_tb: $(GBC_SHELL_RTL) $(GBC_CON_TB) tb/esp_console_sim.c common/w1link/w1link.c $(B)/gbc/fw/gbc_shell.hex
	@rm -rf $(B)/gbc/vcon $(B)/gbc/esplib && mkdir -p $(B)/gbc/esplib
	for f in tb/esp_console_sim.c common/w1link/w1link.c; do \
	  cc -std=c11 -O2 -Wall -Wextra -Werror -Icommon/w1link -c $$f -o $(B)/gbc/esplib/$$(basename $$f .c).o || exit 1; done
	ar rcs $(B)/gbc/esplib/libespc.a $(B)/gbc/esplib/*.o
	verilator --binary --timing --timescale 1ns/1ps -O2 -Wno-fatal -Wno-lint -Wno-style -Wno-CASEOVERLAP -Wno-UNOPTFLAT \
	  --top-module gbc_console_tb -DFW_HEX='"$(CURDIR)/$(B)/gbc/fw/gbc_shell.hex"' \
	  --Mdir $(B)/gbc/vcon -o gbc_console_tb \
	  $(GBC_SHELL_RTL) $(GBC_CON_TB) $(CURDIR)/$(B)/gbc/esplib/libespc.a \
	  > $(B)/gbc/vcon.log 2>&1 || { grep -m8 -i error $(B)/gbc/vcon.log; exit 1; }
gbc_console_test: $(B)/gbc/vcon/gbc_console_tb
	@[ -f $(GBT)/cgb-acid2.gbc ] || { echo "run 'make gbc_deps' first" >&2; exit 1; }
	stdbuf -oL $(B)/gbc/vcon/gbc_console_tb +panel_real +nand_img=$(GBT)/cgb-acid2.gbc +nand_at=150994944 \
	  +asset_len=32768 +down_ms=480 +max_ms=700 +save_out=$(B)/gbc/con_save.bin \
	  +dump=$(B)/gbc/con_panel.dump | tee $(B)/gbc/con.log | grep -E "^#|TEST|spinand"
	@grep -q "TEST PASSED" $(B)/gbc/con.log
	python3 tools/gbc_console_check.py $(B)/gbc/con_panel.dump $(GBT)/cgb-acid2-reference.png

# the GBC console image on the watch's FPGA: every clock (75 MHz shell,
# 33.33 MHz core, the PSRAM's 90-degree clock) must meet its PLL target
CTB = $(B)/gbc/console_timing
console_timing: $(B)/gbc/fw/gbc_shell.hex
	@mkdir -p $(CTB)
	$(OSS_BIN)/yosys -q -l $(CTB)/syn.log -p 'read_verilog -sv -DGBC_FW_HEX="$(CURDIR)/$(B)/gbc/fw/gbc_shell.hex" $(GBC_SHELL_RTL) fpga/watch/console_top.sv; synth_gowin -family gw5a -nolutram -top console_top -json $(CTB)/console.json' > /dev/null
	python3 tools/soc_timing.py $(CTB)/console.json $(CTB) --seeds $(TIMING_SEEDS) --cst fpga/watch/watch.cst \
	  --device GW5A-LV25MG121NC1/I0 --sdc fpga/watch/console.sdc --per-clock --min-mhz 1.0 --max-bsram 52 \
	  --max-lut-pct 85 | tee $(CTB)/summary.txt

# the devkit console (rtl/gbc/gbc_dev.sv): the PC's side is tools/gbc_dev.py,
# which loads cgb-acid2 over the serial port; the lines the board sends must
# rebuild the reference picture
GBC_DEV_RTL = $(GBC_RTL) rtl/gbc/gbc_dev.sv rtl/soc/sdram_ctrl.sv fpga/primer25k/bringup/uart_bringup.sv
$(B)/gbc/vdev/gbc_dev_tb: $(GBC_DEV_RTL) tb/sdram_model.sv tb/gbc_dev_tb.sv
	@rm -rf $(B)/gbc/vdev && mkdir -p $(B)/gbc
	verilator --binary --timing --timescale 1ns/1ps -O2 -Wno-fatal -Wno-lint -Wno-style -Wno-CASEOVERLAP -Wno-UNOPTFLAT \
	  --top-module gbc_dev_tb --Mdir $(B)/gbc/vdev -o gbc_dev_tb $(GBC_DEV_RTL) tb/sdram_model.sv tb/gbc_dev_tb.sv \
	  > $(B)/gbc/vdev.log 2>&1 || { grep -m8 -i error $(B)/gbc/vdev.log; exit 1; }
GBC_DEV_ROMS = cgb-acid2.gbc:cgb-acid2-reference.png dmg-acid2.gb:dmg-acid2-reference-cgb.png
gbc_dev_test: $(B)/gbc/vdev/gbc_dev_tb
	@[ -f $(GBT)/cgb-acid2.gbc ] || { echo "run 'make gbc_deps' first" >&2; exit 1; }
	@for t in $(GBC_DEV_ROMS); do r=$${t%%:*}; n=$${r%.*}; \
	  python3 tools/gbc_dev.py script $(GBT)/$$r -o $(B)/gbc/dev_$$n.bin > /dev/null && \
	  $(B)/gbc/vdev/gbc_dev_tb +host_in=$(B)/gbc/dev_$$n.bin +out=$(B)/gbc/dev_$$n.hex +frames=12 +max_ms=1500 \
	    > $(B)/gbc/dev_$$n.log && grep gbc_dev_tb $(B)/gbc/dev_$$n.log && \
	  grep -q "SDRAM model errors 0" $(B)/gbc/dev_$$n.log && \
	  python3 tools/gbc_dev.py decode $(B)/gbc/dev_$$n.hex --rom $(GBT)/$$r --png $(B)/gbc/dev_$$n.png \
	    --check $(GBT)/$${t#*:} || exit 1; done
	@echo "gbc_dev_test: TEST PASSED"

# the devkit console as a bitstream for the Tang Primer 25K + Dock (with the
# SDRAM module); `make flash_gbc_dev` loads it, then `tools/gbc_dev.py play
# ROM`. GBC_DEV_BAUD: 2000000 (default), 3000000, 4000000 or 6000000, the same
# in the bitstream and in gbc_dev.py --baud.
GBC_DEV_BAUD ?= 2000000
GBC_DEV_SEED ?= 1
GDB = $(B)/gbc/devbit
# GBC_DEV_RD_EXTRA: the SDRAM read capture delay at 36 MHz (sdram_ctrl
# RD_EXTRA). The board needs -1: with 0 each word's low half-word reads back
# as the high one (docs/watch1/BRINGUP.md, step 8)
GBC_DEV_RD_EXTRA ?= -1
# GBC_DEV_UART=esp: the serial port on the Dock's middle PMOD (TX L5, RX K11)
# for the Waveshare ESP32 board (its UATR connector, the Balatro port's
# wiring) instead of the USB-C debugger's; the ESP32 then plays the PC's part
# (esp32/src/devkit_game.c)
GBC_DEV_UART ?= usb
GBC_DEV_CST = $(if $(filter esp,$(GBC_DEV_UART)),$(GDB)/console_dev_esp.cst,fpga/primer25k/console_dev.cst)
GBC_DEV_FS = $(GDB)/gbc_dev_$(GBC_DEV_BAUD)$(if $(filter-out 0,$(GBC_DEV_RD_EXTRA)),_rd$(GBC_DEV_RD_EXTRA))$(if $(filter esp,$(GBC_DEV_UART)),_esp).fs
gbc_dev_bitstream: $(GBC_DEV_FS)
$(GDB)/console_dev_esp.cst: fpga/primer25k/console_dev.cst
	@mkdir -p $(GDB)
	sed -e 's/^IO_LOC "uart_txd" C3;/IO_LOC "uart_txd" L5;/' -e 's/^IO_LOC "uart_rxd" B3;/IO_LOC "uart_rxd" K11;/' $< > $@
	@grep -q 'uart_txd" L5' $@ && grep -q 'uart_rxd" K11' $@
$(GBC_DEV_FS): $(GBC_DEV_RTL) fpga/primer25k/console_dev_top.sv $(GBC_DEV_CST)
	@mkdir -p $(GDB)
	$(OSS_BIN)/yosys -q -l $(GDB)/syn.log -p 'read_verilog -sv -DGBC_DEV_BAUD_DIV=$(shell echo $$((36000000 / $(GBC_DEV_BAUD)))) -DGBC_SD_RD_EXTRA=$(GBC_DEV_RD_EXTRA) $(GBC_DEV_RTL) fpga/primer25k/console_dev_top.sv; synth_gowin -family gw5a -nolutram -top console_dev_top -json $(GDB)/dev.json' > /dev/null
	$(OSS_BIN)/nextpnr-himbaechel --json $(GDB)/dev.json --write $(GDB)/dev_pnr.json \
	  --device $(GOWIN_DEVICE) --vopt family=$(GOWIN_FAMILY) --vopt cst=$(GBC_DEV_CST) $(PRIMER_PNR_PINS) \
	  --freq 36 --seed $(GBC_DEV_SEED) > $(GDB)/pnr.log 2>&1 || { tail -5 $(GDB)/pnr.log; echo "try another GBC_DEV_SEED"; exit 1; }
	@grep -E "Max frequency" $(GDB)/pnr.log | tail -1
	@grep -E "LUT4|DFF|BSRAM" $(GDB)/pnr.log | grep -v "^Info: *$$" | head -4
	$(OSS_BIN)/gowin_pack -d $(GOWIN_FAMILY) $(PRIMER_PACK_PINS) -o $@ $(GDB)/dev_pnr.json 2> /dev/null
	@echo "bitstream: $@"
flash_gbc_dev: $(GBC_DEV_FS)
	$(OSS_BIN)/openFPGALoader -b tangprimer25k $(if $(FLASH),-f) $<

gbc_sys_tb: $(B)/gbc/vsys/gbc_sys_tb
$(B)/gbc/vsys/gbc_sys_tb: $(GBC_RTL) tb/gbc_sys_tb.cpp
	@mkdir -p $(B)/gbc
	@rm -rf $(B)/gbc/vsys
	verilator --cc --exe --build -O3 -Wno-fatal -Wno-CASEOVERLAP -Wno-UNUSEDSIGNAL -Wno-UNOPTFLAT --top-module gbc_core \
	  --Mdir $(B)/gbc/vsys -o gbc_sys_tb $(GBC_RTL) $(CURDIR)/tb/gbc_sys_tb.cpp > $(B)/gbc/vsys.log 2>&1 || { grep -m5 -i error $(B)/gbc/vsys.log; exit 1; }

gbc_cpu_test:
	@[ -d $(SM83_DIR) ] || { echo "sm83 tests not found at $(SM83_DIR): run 'make gbc_deps'" >&2; exit 1; }
	@mkdir -p $(B)/gbc
	@[ $(B)/gbc/sst.txt -nt tools/gbc_sst.py ] || python3 tools/gbc_sst.py $(SM83_DIR) $(B)/gbc/sst.txt
	@rm -rf $(B)/gbc/vcpu
	verilator --cc --exe --build -O2 -Wno-fatal -Wno-CASEOVERLAP -Wno-UNUSEDSIGNAL --Mdir $(B)/gbc/vcpu -o gbc_cpu_tb \
	  rtl/gbc/gbc_cpu.sv $(CURDIR)/tb/gbc_cpu_tb.cpp > $(B)/gbc/vcpu.log 2>&1 || { tail -20 $(B)/gbc/vcpu.log; exit 1; }
	$(B)/gbc/vcpu/gbc_cpu_tb $(B)/gbc/sst.txt

.PHONY: esp_host_test
esp_host_test:
	@mkdir -p $(B)/esp32
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_esp tests/esp32/test_esp.c $(W1LINK_SRC) $(W1ESP_SRC)
	./$(B)/esp32/test_esp | tee $(B)/esp32/test_esp.log
	@grep -q "TEST PASSED" $(B)/esp32/test_esp.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_gb tests/esp32/test_gb.c esp32/w1esp/w1_gb.c
	./$(B)/esp32/test_gb | tee $(B)/esp32/test_gb.log
	@grep -q "TEST PASSED" $(B)/esp32/test_gb.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_amoled tests/esp32/test_amoled.c esp32/w1esp/w1_amoled.c esp32/w1esp/w1_touch.c
	./$(B)/esp32/test_amoled | tee $(B)/esp32/test_amoled.log
	@grep -q "TEST PASSED" $(B)/esp32/test_amoled.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_haptic tests/esp32/test_haptic.c esp32/w1esp/w1_haptic.c
	./$(B)/esp32/test_haptic | tee $(B)/esp32/test_haptic.log
	@grep -q "TEST PASSED" $(B)/esp32/test_haptic.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_charger tests/esp32/test_charger.c esp32/w1esp/w1_charger.c
	./$(B)/esp32/test_charger | tee $(B)/esp32/test_charger.log
	@grep -q "TEST PASSED" $(B)/esp32/test_charger.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_crown tests/esp32/test_crown.c esp32/w1esp/w1_crown.c -lm
	./$(B)/esp32/test_crown | tee $(B)/esp32/test_crown.log
	@grep -q "TEST PASSED" $(B)/esp32/test_crown.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_crown_press tests/esp32/test_crown_press.c esp32/w1esp/w1_crown.c -lm
	./$(B)/esp32/test_crown_press | tee $(B)/esp32/test_crown_press.log
	@grep -q "TEST PASSED" $(B)/esp32/test_crown_press.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_imu tests/esp32/test_imu.c esp32/w1esp/w1_imu.c
	./$(B)/esp32/test_imu | tee $(B)/esp32/test_imu.log
	@grep -q "TEST PASSED" $(B)/esp32/test_imu.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_compass tests/esp32/test_compass.c esp32/w1esp/w1_compass.c -lm
	./$(B)/esp32/test_compass | tee $(B)/esp32/test_compass.log
	@grep -q "TEST PASSED" $(B)/esp32/test_compass.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_magcal tests/esp32/test_magcal.c esp32/w1esp/w1_magcal.c esp32/w1esp/w1_compass.c -lm
	./$(B)/esp32/test_magcal | tee $(B)/esp32/test_magcal.log
	@grep -q "TEST PASSED" $(B)/esp32/test_magcal.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_heat tests/esp32/test_heat.c esp32/w1esp/w1_heat.c
	./$(B)/esp32/test_heat | tee $(B)/esp32/test_heat.log
	@grep -q "TEST PASSED" $(B)/esp32/test_heat.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_gauge tests/esp32/test_gauge.c esp32/w1esp/w1_gauge.c
	./$(B)/esp32/test_gauge | tee $(B)/esp32/test_gauge.log
	@grep -q "TEST PASSED" $(B)/esp32/test_gauge.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_ppg tests/esp32/test_ppg.c esp32/w1esp/w1_ppg.c
	./$(B)/esp32/test_ppg | tee $(B)/esp32/test_ppg.log
	@grep -q "TEST PASSED" $(B)/esp32/test_ppg.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_temp tests/esp32/test_temp.c esp32/w1esp/w1_temp.c
	./$(B)/esp32/test_temp | tee $(B)/esp32/test_temp.log
	@grep -q "TEST PASSED" $(B)/esp32/test_temp.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_audio tests/esp32/test_audio.c esp32/w1esp/w1_audio.c -lm
	./$(B)/esp32/test_audio | tee $(B)/esp32/test_audio.log
	@grep -q "TEST PASSED" $(B)/esp32/test_audio.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_imgw tests/esp32/test_imgw.c esp32/w1esp/w1_imgw.c $(W1LINK_SRC) $(W1ESP_SRC)
	./$(B)/esp32/test_imgw | tee $(B)/esp32/test_imgw.log
	@grep -q "TEST PASSED" $(B)/esp32/test_imgw.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_gowin tests/esp32/test_gowin.c esp32/w1esp/w1_gowin.c
	./$(B)/esp32/test_gowin | tee $(B)/esp32/test_gowin.log
	@grep -q "TEST PASSED" $(B)/esp32/test_gowin.log
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined $(W1ESP_INC) \
	  -o $(B)/esp32/test_voice tests/esp32/test_voice.c esp32/w1esp/w1_voice.c esp32/w1esp/w1_gb.c
	./$(B)/esp32/test_voice $(B)/esp32/voice_req.txt | tee $(B)/esp32/test_voice.log
	@grep -q "TEST PASSED" $(B)/esp32/test_voice.log
	@python3 -c "import json,base64,sys; L=[json.loads(l) for l in open('$(B)/esp32/voice_req.txt')]; \
	  b=json.loads(L[0]['body']); assert len(base64.b64decode(b['ulaw']))==16000 and b['rate']==16000; \
	  assert json.loads(L[1]['body'])['text']=='make me a game' and L[2].get('method') is None; \
	  assert json.loads(L[3]['body'])=={'job':3}; print('voice requests: valid JSON for Gadgetbridge')"

NBT := $(B)/nand_boot
.PHONY: nand_boot_test
nand_boot_test:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) nand_boot_test
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(B)/soc/boot_nand.hex zephyr_fbq_test > /dev/null
	@mkdir -p $(NBT)
	python3 tools/w1_image.py $(B)/zephyr/w1_fbq_demo.bin -o $(NBT)/fw_a.nand --gen 7 --part 0xD00000 --bad 53
	python3 tools/w1_image.py $(B)/zephyr/w1_fbq_demo.bin -o $(NBT)/fw_a_bad.nand --gen 7 --part 0xD00000 --corrupt 300000
	verilator --binary --Wall --timing -O2 -DW1_SOC_V2 -DW1_HOME -DW1_ESP_LINK -DROM_HEX='"$(B)/soc/boot_nand.hex"' \
	  -DPASS_STR='"W1 FBQ PASS"' -DMAX_CYCLES=60000000 --Mdir $(NBT)/vlt -o zsim $(SOC_RTL) tb/sdram_model.sv \
	  tb/co5300_model.sv tb/spinand_model.sv tb/esp_link_model.sv tb/w1_soc_tb.sv > /dev/null
	./$(NBT)/vlt/zsim +nand_img=$(NBT)/fw_a.nand +nand_at=13631488 +bad=53 +panel_real \
	  +dump=$(NBT)/panel.dump > $(NBT)/boot.log
	@grep -E "NAND BOOT|#ESP|W1 FBQ|#NAND|spinand|TEST" $(NBT)/boot.log
	@grep -q "TEST PASSED" $(NBT)/boot.log
	python3 tools/fbq_check.py $(NBT)/panel.dump
	./$(NBT)/vlt/zsim +nand_img=$(NBT)/fw_a_bad.nand +nand_at=13631488 +pass="FAIL payload crc" > $(NBT)/bad.log
	@grep -E "NAND BOOT|TEST" $(NBT)/bad.log
	@grep -q "NAND BOOT FAIL payload crc" $(NBT)/bad.log && grep -q "TEST PASSED" $(NBT)/bad.log
	@echo "nand_boot_test: TEST PASSED"
endif

# `make clock_font`: W1 Clock's 96 px digits (Montserrat Medium from the
# LVGL module) rendered on the PC by tools/font_gen.c; the result is checked in.
LVGL_DIR ?= $(HOME)/tools/modules/lib/gui/lvgl
.PHONY: clock_font
clock_font:
	@mkdir -p $(B)
	cc -O2 -Wall -I$(LVGL_DIR)/src/libs/tiny_ttf -o $(B)/font_gen tools/font_gen.c -lm
	./$(B)/font_gen $(LVGL_DIR)/scripts/built_in_font/Montserrat-Medium.ttf 96 "0123456789:" \
	  w1_font_clock_96 > zephyr/apps/w1_clock/src/w1_font_clock_96.c

# `make save_host_test`: the `save` partition's record store
# (common/w1save) on the PC against a fake NAND that enforces in-order page
# programming, with a power cut at every step of a rewrite and a delete,
# uncorrectable pages, failing programs and wear.
.PHONY: save_host_test
save_host_test:
	@mkdir -p $(B)/save
	cc -std=c11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined -Icommon/w1save \
	  -o $(B)/save/test_save tests/save/test_save.c common/w1save/w1save.c
	./$(B)/save/test_save | tee $(B)/save/test_save.log
	@grep -q "TEST PASSED" $(B)/save/test_save.log

# `make esp32_build`: the ESP32-S3 firmware (esp32/, Zephyr) for the
# ESP32-S3-DevKitC-1 N8R8 until the watch board has a board definition.
# Needs the Zephyr SDK's Xtensa ESP32-S3 toolchain and the Espressif HAL
# (docs/watch1/ESP32.md). LC_ALL=C: under a Turkish locale the Xtensa
# assembler lower-cases "I" to a dotless "ı" and rejects register names.
ZEPHYR_SDK ?= $(HOME)/tools/zephyr-sdk-0.17.2
.PHONY: esp32_build
esp32_build:
	@mkdir -p $(B)
	. $(ZEPHYR_VENV)/bin/activate && LC_ALL=C ZEPHYR_BASE=$(ZEPHYR_BASE) ZEPHYR_TOOLCHAIN_VARIANT=zephyr \
	  ZEPHYR_SDK_INSTALL_DIR=$(ZEPHYR_SDK) west build -p auto -b esp32s3_devkitc/esp32s3/procpu -d $(B)/esp32 esp32 \
	  > $(B)/esp32.log 2>&1 || { tail -20 $(B)/esp32.log; exit 1; }
	@! grep -q "warning:" $(B)/esp32.log
	@echo "esp32_build: $(B)/esp32/zephyr/zephyr.bin, $$(stat -c %s $(B)/esp32/zephyr/zephyr.bin) bytes"

# `make esp32_patches`: the local patches the light sleep needs (src/sleep.c,
# CONFIG_PM in waveshare.conf and kut1.conf) on the Espressif HAL module:
# the BT controller's modem sleep, and no RTC memory segments in a simple-boot
# image (esp32/patches/). Applies once; a second run sees them in place.
HAL_ESPRESSIF ?= $(HOME)/tools/modules/hal/espressif
.PHONY: esp32_patches
esp32_patches:
	@for p in $(CURDIR)/esp32/patches/hal_espressif-*.patch; do \
	  if git -C $(HAL_ESPRESSIF) apply --reverse --check $$p 2>/dev/null; then echo "in place: $$(basename $$p)"; \
	  else git -C $(HAL_ESPRESSIF) apply $$p && echo "applied: $$(basename $$p)"; fi; done
	@for p in $(CURDIR)/esp32/patches/zephyr-*.patch; do \
	  if git -C $(ZEPHYR_BASE) apply --reverse --check $$p 2>/dev/null; then echo "in place: $$(basename $$p)"; \
	  else git -C $(ZEPHYR_BASE) apply $$p && echo "applied: $$(basename $$p)"; fi; done

# `make esp32_build_waveshare`: the same firmware for the Waveshare
# ESP32-S3-Touch-AMOLED-1.43 (no FPGA; its pins in
# esp32/boards/waveshare_amoled143.overlay; console on its USB-C port).
.PHONY: esp32_build_waveshare
esp32_build_waveshare: esp32_patches
	@mkdir -p $(B)
	. $(ZEPHYR_VENV)/bin/activate && LC_ALL=C ZEPHYR_BASE=$(ZEPHYR_BASE) ZEPHYR_TOOLCHAIN_VARIANT=zephyr \
	  ZEPHYR_SDK_INSTALL_DIR=$(ZEPHYR_SDK) west build -p auto -b esp32s3_devkitc/esp32s3/procpu -d $(B)/esp32_ws esp32 \
	  -- -DEXTRA_DTC_OVERLAY_FILE=boards/waveshare_amoled143.overlay -DEXTRA_CONF_FILE=waveshare.conf \
	  > $(B)/esp32_ws.log 2>&1 || { tail -20 $(B)/esp32_ws.log; exit 1; }
	@! grep -q "warning:" $(B)/esp32_ws.log
	@echo "esp32_build_waveshare: $(B)/esp32_ws/zephyr/zephyr.bin, $$(stat -c %s $(B)/esp32_ws/zephyr/zephyr.bin) bytes"

# `make esp32_build_kut1`: the firmware for KUT-1, the watch's own board
# (esp32/boards/kut1.overlay over the DevKitC overlay, with kut1.conf): the
# FPGA attached, Lite mode on its panel, the expander for the panel's reset
# and supply, the side button.
.PHONY: esp32_build_kut1
esp32_build_kut1: esp32_patches
	@mkdir -p $(B)
	. $(ZEPHYR_VENV)/bin/activate && LC_ALL=C ZEPHYR_BASE=$(ZEPHYR_BASE) ZEPHYR_TOOLCHAIN_VARIANT=zephyr \
	  ZEPHYR_SDK_INSTALL_DIR=$(ZEPHYR_SDK) west build -p auto -b esp32s3_devkitc/esp32s3/procpu -d $(B)/esp32_kut1 esp32 \
	  -- -DEXTRA_DTC_OVERLAY_FILE=boards/kut1.overlay -DEXTRA_CONF_FILE=kut1.conf \
	  > $(B)/esp32_kut1.log 2>&1 || { tail -20 $(B)/esp32_kut1.log; exit 1; }
	@! grep -q "warning:" $(B)/esp32_kut1.log
	@echo "esp32_build_kut1: $(B)/esp32_kut1/zephyr/zephyr.bin, $$(stat -c %s $(B)/esp32_kut1/zephyr/zephyr.bin) bytes"

# `make esp32_sspi_load`: the ESP32 loads the GW5A over SSPI on the sandbox
# (contract §8 step 5, D-4; BRINGUP.md step 10): esp32/tests/sspi_load with
# a test bitstream built in (SSPI_FS, blink by default, as raw bytes from
# tools/fs2bin.py). Flash it: west flash -d $(B)/esp32_sspi
SSPI_FS ?= $(B)/bringup/blink.fs
.PHONY: esp32_sspi_load
esp32_sspi_load: $(SSPI_FS)
	@mkdir -p $(B)
	python3 tools/fs2bin.py $(SSPI_FS) $(B)/sspi_load.bin
	. $(ZEPHYR_VENV)/bin/activate && LC_ALL=C ZEPHYR_BASE=$(ZEPHYR_BASE) ZEPHYR_TOOLCHAIN_VARIANT=zephyr \
	  ZEPHYR_SDK_INSTALL_DIR=$(ZEPHYR_SDK) west build -p auto -b esp32s3_devkitc/esp32s3/procpu -d $(B)/esp32_sspi \
	  esp32/tests/sspi_load -- -DW1_SSPI_BIN=$(abspath $(B))/sspi_load.bin \
	  -DW1_SSPI_SUM=$$(python3 tools/gowin_checksum.py $(SSPI_FS)) > $(B)/esp32_sspi.log 2>&1 \
	  || { tail -20 $(B)/esp32_sspi.log; exit 1; }
	@! grep -q "warning:" $(B)/esp32_sspi.log
	@echo "esp32_sspi_load: $(B)/esp32_sspi/zephyr/zephyr.bin, $$(stat -c %s $(B)/esp32_sspi/zephyr/zephyr.bin) bytes"

# `make esp32_devkit_game`: a sandbox game for the Waveshare board's HOME
# list (esp32/src/devkit_game.c): an FPGA design (DK_FS) and a game (DK_GAME)
# packed by tools/devkit_game.py and written to a slot of the ESP32's flash
# (DK_SLOT 0 at 4 MB, 1 at 6 MB), beside the firmware (make
# esp32_build_waveshare; west flash -d $(B)/esp32_ws). DK_KIND bal: the
# Balatro port (the default: its design and loader packet, kept outside this
# repository; slot 0). `make esp32_devkit_gb ROM=game.gbc`: a Game Boy game
# of your own on the devkit console (GBC_DEV_UART=esp), slot 1.
DK_SLOT ?= 0
DK_KIND ?= bal
DK_FS   ?= $(HOME)/agent-workspace/balatro-port/fpga_esp/w1_balatro_esp_s6.fs
DK_GAME ?= $(HOME)/agent-workspace/balatro-port/esp32/game_packet.bin
DK_PORT ?= /dev/ttyACM0
ESPTOOL ?= $(HOME)/tools/modules/hal/espressif/tools/esptool_py/esptool.py
.PHONY: esp32_devkit_game esp32_devkit_gb
esp32_devkit_game:
	@mkdir -p $(B)
	python3 tools/devkit_game.py --kind $(DK_KIND) $(DK_FS) $(DK_GAME) $(B)/devkit_game_$(DK_SLOT).bin
	$(ZEPHYR_VENV)/bin/python $(ESPTOOL) --chip esp32s3 --port $(DK_PORT) --baud 921600 \
	  write_flash $(if $(filter 1,$(DK_SLOT)),0x600000,0x400000) $(B)/devkit_game_$(DK_SLOT).bin
esp32_devkit_gb:
	@test -n "$(ROM)" || { echo "ROM=your_game.gbc (a dump of your own)"; exit 1; }
	$(MAKE) gbc_dev_bitstream GBC_DEV_UART=esp
	$(MAKE) esp32_devkit_game DK_SLOT=1 DK_KIND=gb DK_GAME=$(ROM) \
	  DK_FS=$(GDB)/gbc_dev_$(GBC_DEV_BAUD)$(if $(filter-out 0,$(GBC_DEV_RD_EXTRA)),_rd$(GBC_DEV_RD_EXTRA))_esp.fs

# `make amoled_test`: the ESP32's Lite-mode panel driver (esp32/w1esp/
# w1_amoled.c) against the CO5300 model as the real module: its quad-data
# transactions (the single-line header spelled out on D0) replayed on the
# panel's pins; no protocol errors, both frames counted, odd windows
# refused, and the picture right pixel for pixel. Twice: the CO5300 init
# against the model as the real module, the SH8601 init (the Waveshare
# board) against the model's generic CO5300-class panel.
.PHONY: amoled_test
amoled_test:
	@mkdir -p $(B)/amoled
	cc -std=c11 -O2 -Wall -Wextra -Werror -Iesp32/w1esp/include -c tb/amoled_drv.c -o $(B)/amoled/drv.o
	cc -std=c11 -O2 -Wall -Wextra -Werror -Iesp32/w1esp/include -c esp32/w1esp/w1_amoled.c -o $(B)/amoled/w1_amoled.o
	ar rcs $(B)/amoled/libamoled.a $(B)/amoled/drv.o $(B)/amoled/w1_amoled.o
	rm -rf $(B)/amoled/vlt                # Verilator does not track the library
	verilator --binary --Wall --timing -O2 --top-module amoled_tb --Mdir $(B)/amoled/vlt -o amoled_tb \
	  tb/co5300_model.sv tb/amoled_tb.sv $(CURDIR)/$(B)/amoled/libamoled.a > /dev/null
	./$(B)/amoled/vlt/amoled_tb +panel_real +dump=$(B)/amoled/panel.dump | tee $(B)/amoled/run.log
	@grep -q "TEST PASSED" $(B)/amoled/run.log
	python3 tools/amoled_check.py $(B)/amoled/panel.dump
	AMOLED_SH8601=1 ./$(B)/amoled/vlt/amoled_tb +dump=$(B)/amoled/panel_sh8601.dump | tee $(B)/amoled/run_sh8601.log
	@grep -q "TEST PASSED" $(B)/amoled/run_sh8601.log
	python3 tools/amoled_check.py $(B)/amoled/panel_sh8601.dump
	@echo "amoled_test: TEST PASSED"

# `make esp_cosim_test`: the watch's whole start-up, both ends of the link
# running their real code. The ESP32 firmware's FPGA logic
# (esp32/w1esp, through DPI-C: tb/esp_fw_dpi.sv, tb/esp_fw_sim.c)
# reads the NAND, picks slot A, streams its bitstream (a 1 MB stand-in) and
# answers the NAND boot ROM, which loads W1 Clock from fw_a past bad block 53.
# The clock's link driver (zephyr/drivers/link) says HELLO(1) and HELLO(2);
# the ESP32 marks the boot good and sends TIME_SYNC (2026-11-13 14:27:05 UTC,
# zone +60); a swipe on the touch panel must reach the app as TOUCH_EVENT
# swipe left. Then the phone (Gadgetbridge's lines through esp32/w1esp/w1_gb.c)
# sets 18:45 UTC, zone +3, which the face must show, sends a notification
# and the weather; the app's dismissal must reach the phone as Gadgetbridge
# JSON.
EST := $(B)/esp_cosim
.PHONY: esp_cosim_test
esp_cosim_test:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) esp_cosim_test
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(B)/soc/boot_nand.hex zephyr_clock_test > /dev/null
	@mkdir -p $(EST)
	python3 -c "import random; random.seed(1); open('$(EST)/bitstream.bin','wb').write(random.randbytes(1048576))"
	python3 tools/w1_image.py $(EST)/bitstream.bin -o $(EST)/nand.img --type 1 --id HOME --gen 7 --part 0x500000 --base 0x500000
	python3 tools/w1_image.py $(B)/zephyr/w1_clock.bin -o $(EST)/nand.img --gen 7 --part 0xD00000 --bad 53 --base 0x500000 --into
	@mkdir -p $(EST)/obj
	for f in tb/esp_fw_sim.c $(W1LINK_SRC) $(W1ESP_SRC); do \
	  cc -std=c11 -O2 -Wall -Wextra -Werror $(W1ESP_INC) -c $$f -o $(EST)/obj/$$(basename $$f .c).o || exit 1; done
	ar rcs $(EST)/libesp.a $(EST)/obj/*.o
	rm -rf $(EST)/vlt                     # Verilator does not track the library
	verilator --binary --Wall --timing -O2 -DW1_SOC_V2 -DW1_HOME -DW1_ESP_LINK -DW1_ESP_FW -DROM_HEX='"$(B)/soc/boot_nand.hex"' \
	  -DPASS_STR='"W1 CLOCK PASS"' -DMAX_CYCLES=250000000 --Mdir $(EST)/vlt -o zsim $(SOC_RTL) tb/sdram_model.sv \
	  tb/co5300_model.sv tb/spinand_model.sv tb/esp_fw_dpi.sv tb/w1_soc_tb.sv $(CURDIR)/$(EST)/libesp.a > /dev/null
	./$(EST)/vlt/zsim +nand_img=$(EST)/nand.img +nand_at=5242880 +bad=53 +panel_real +esp_swipe +esp_phone \
	  +dump=$(EST)/panel.dump > $(EST)/run.log
	@grep -E "NAND BOOT|#ESP|W1 CLOCK|no time|TEST" $(EST)/run.log | grep -v "HEARTBEAT"
	@grep -q "TEST PASSED" $(EST)/run.log
	@grep -q "#ESP state RUN" $(EST)/run.log
	@grep -q "W1 CLOCK shows 2026-11-13 21:45:" $(EST)/run.log
	@grep -q "W1 CLOCK touch swipe left" $(EST)/run.log
	@grep -q "W1 CLOCK notification 4242 from Signal: Ay.e" $(EST)/run.log
	@grep -q "W1 CLOCK weather 11.8 C, 71 % humidity, Istanbul" $(EST)/run.log
	@grep -q '#ESP to phone {"t":"notify","id":4242,"n":"DISMISS"}' $(EST)/run.log
	python3 tools/clock_check.py $(EST)/panel.dump $(EST)/w1_clock.png
	@echo "esp_cosim_test: TEST PASSED"
endif

.PHONY: sdram_test
sdram_test: $(B)/vlt_sdram/sdram_tb
	@./$(B)/vlt_sdram/sdram_tb | tee $(B)/vlt_sdram/sdram_test.log | grep -v "^- "
	@grep -q "TEST PASSED" $(B)/vlt_sdram/sdram_test.log

.PHONY: soc_lint soc_test
soc_lint:
	verilator --lint-only -Wall $(SOC_RTL) --top-module w1_soc

soc_test: $(B)/soc/soc_selftest.hex $(B)/vlt_soc/soc_tb
	@./$(B)/vlt_soc/soc_tb | tee $(B)/soc/soc_test.log | grep -v "^- "
	@grep -q "TEST PASSED" $(B)/soc/soc_test.log

# The test suite on the watch CPU (CPU=watch); only the tests listed in
# tools/watch_expected_fail.txt (atomics, S/U-mode, MMU) may differ from the ISS.
# WTEST_CPU=v2 runs the same check on the 7-stage core.
WTEST_CPU ?= watch
.PHONY: watch_test v2_test
v2_test:
	@$(MAKE) --no-print-directory WTEST_CPU=v2 B=$(B) watch_test
watch_test:
	@mkdir -p $(B); $(MAKE) --no-print-directory CPU=$(WTEST_CPU) B=$(B) test > $(B)/watch_test.log 2>&1 || true
	@bad=0; for f in $(B)/*.rtl.log $(B)/ui/logs/*.rtl.log $(B)/um/logs/*.rtl.log; do \
	  n=$$(basename $$f .rtl.log); \
	  python3 tools/cmp.py $$f $${f%.rtl.log}.iss.log > /dev/null 2>&1 && continue; \
	  grep -qx "$$n" tools/watch_expected_fail.txt && continue; \
	  [ "$(WTEST_CPU)" = v2 ] && grep -qx "$$n" tools/v2_expected_fail.txt && continue; \
	  echo "UNEXPECTED: $$n"; bad=$$((bad+1)); \
	done; [ $$bad -eq 0 ] && echo "watch_test: TEST PASSED (expected-fail list: tools/watch_expected_fail.txt)" || { echo "watch_test: $$bad unexpected failures"; exit 1; }

.PHONY: mdiu_gw5a_test
mdiu_gw5a_test: | $(B)
	@for d in "" -DGOWIN_DSP; do \
	  verilator --binary --Wall --timing -DGOWIN $$d --Mdir $(B)/vlt_mdiu$$d -o t rtl/mdiu_gw5a.sv tb/mdiu_gw5a_tb.sv > /dev/null || exit 1; \
	  ./$(B)/vlt_mdiu$$d/t | grep -q "TEST PASSED" || { echo "mdiu_gw5a_test FAILED ($$d)"; exit 1; }; \
	done; echo "mdiu_gw5a_test: TEST PASSED"


# ---- GFX (contract §5.7) on the v2 SoC, with the CO5300 panel model ----
# `make gfx_test`: physbench runs on the SoC while GFX renders the scene of
# tools/gfx_scene.py, TE-locked; the panel's frame memory must equal the
# golden image of tools/gfx_ref.py.  `make gfx_bench`: CoreMark and physbench
# on the SoC with GFX idle and rendering (CPU slowdown).
GFXB        := $(B)/gfxb
CM_SOC_ITER ?= 20
SOCB_CFLAGS = -march=rv32im_zba_zbb_zicsr -mabi=ilp32 -O2 -funroll-all-loops -finline-limit=600 \
              -static -nostartfiles -T bench/soc/ram.ld -Wl,-m,elf32lriscv --specs=picolibc.specs \
              -Iinclude -Ibench/soc -I$(GFXB) -DW1_SOC
SOCB_SRCS   = doom/crt0_rv32.S doom/exit_rv.S bench/soc/soc_bench.c
SOCB_DEPS   = $(SOCB_SRCS) bench/soc/soc_bench.h bench/soc/ram.ld include/w1/custom_isa.h
.PHONY: gfx_test gfx_bench gfx_skip_test
$(GFXB)/gfx_scene.h $(GFXB)/golden.hex: tools/gfx_scene.py tools/gfx_ref.py
	@mkdir -p $(GFXB)
	@python3 tools/gfx_scene.py $(GFXB)/gfx_scene.h $(GFXB)/golden.hex
$(GFXB)/b/gfx_scene.h $(GFXB)/b/golden.hex: tools/gfx_scene.py tools/gfx_ref.py
	@mkdir -p $(GFXB)/b
	@python3 tools/gfx_scene.py $(GFXB)/b/gfx_scene.h $(GFXB)/b/golden.hex b
$(GFXB)/physb_gfx.elf: $(SOCB_DEPS) bench/physics/physics.c $(GFXB)/b/gfx_scene.h
	$(CC) -I$(GFXB)/b $(SOCB_CFLAGS) -DUSE_XGAME -DGFX_LOAD=1 -DGFX_RUN=1 -o $@ $(SOCB_SRCS) bench/physics/physics.c
$(GFXB)/phys_skip.elf: $(SOCB_DEPS) bench/physics/physics.c $(GFXB)/gfx_scene.h
	$(CC) $(SOCB_CFLAGS) -DUSE_XGAME -DGFX_LOAD=1 -DGFX_RUN=1 -DGFX_SKIP=1 -o $@ $(SOCB_SRCS) bench/physics/physics.c
$(GFXB)/phys_%.elf: $(SOCB_DEPS) bench/physics/physics.c $(GFXB)/gfx_scene.h
	$(CC) $(SOCB_CFLAGS) -DUSE_XGAME -DGFX_LOAD=1 -DGFX_RUN=$(if $(filter gfx,$*),1,0) -o $@ $(SOCB_SRCS) bench/physics/physics.c
$(GFXB)/cm_%.elf: $(SOCB_DEPS) $(CM_SRCS) bench/coremark/core_portme.c bench/coremark/ee_printf.c $(GFXB)/gfx_scene.h
	$(CC) $(SOCB_CFLAGS) -DGFX_LOAD=1 -DGFX_RUN=$(if $(filter gfx,$*),1,0) -DITERATIONS=$(CM_SOC_ITER) -DPERFORMANCE_RUN=1 \
	  -DFLAGS_STR='"soc"' -I bench/coremark -I $(COREMARK_DIR) -o $@ $(SOCB_SRCS) $(CM_SRCS)
$(GFXB)/%.hex: $(GFXB)/%.elf
	$(OC) -O binary $< $(GFXB)/$*.bin && python3 tools/bin2hex.py $(GFXB)/$*.bin $@
$(GFXB)/vlt/zsim: $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv $(B)/soc/boot_ram.hex
	@mkdir -p $(GFXB)/vlt
	verilator --binary --Wall --timing -O2 $(SOC_VDEF) -DROM_HEX='"$(B)/soc/boot_ram.hex"' -DPASS_STR='"GFXBENCH DONE"' \
	  -DMAX_CYCLES=60000000 --Mdir $(GFXB)/vlt -o zsim $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
gfx_run = ./$(GFXB)/vlt/zsim +ram=$(GFXB)/$(1).hex +words=$$(wc -l < $(GFXB)/$(1).hex) +dump=$(GFXB)/$(1).gram > $(GFXB)/$(1).log
gfx_test:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) gfx_test
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(GFXB)/vlt/zsim $(GFXB)/phys_gfx.hex $(GFXB)/golden.hex \
	  $(GFXB)/physb_gfx.hex $(GFXB)/b/golden.hex
	@ok=1; for s in a b; do \
	  p=$$([ $$s = a ] && echo phys_gfx || echo physb_gfx); d=$$([ $$s = a ] && echo $(GFXB) || echo $(GFXB)/b); \
	  ./$(GFXB)/vlt/zsim +ram=$(GFXB)/$$p.hex +words=$$(wc -l < $(GFXB)/$$p.hex) +dump=$(GFXB)/$$p.gram > $(GFXB)/$$p.log; \
	  echo "scene $$s: $$(grep -E '^gfx: frames' $(GFXB)/$$p.log) $$(grep -E '#PANEL' $(GFXB)/$$p.log)"; \
	  python3 tools/gfx_check.py $(GFXB)/$$p.gram $$d/golden.hex \
	    $$(sed -n 's/#define SC_\(X0\|X1\|Y0\|Y1\) //p' $$d/gfx_scene.h | tr '\n' ' ') || ok=0; \
	  grep -q "TEST PASSED" $(GFXB)/$$p.log && grep -q "checks failed: 0" $(GFXB)/$$p.log \
	    && [ $$(sed -n 's/^#PANEL frames=\([0-9]*\).*/\1/p' $(GFXB)/$$p.log) -ge 2 ] || ok=0; \
	done; [ $$ok = 1 ] && echo "gfx_test: TEST PASSED" || { echo "gfx_test: TEST FAILED"; exit 1; }
endif
# `make gfx_skip_test`: the same scene with CTRL.SKIP. While physbench runs
# nothing is written, so exactly one frame goes out (without SKIP, one per
# TE); one VRAM word rewritten with its own value sends exactly one more,
# and the panel still holds the golden image.
gfx_skip_test:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) gfx_skip_test
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(GFXB)/vlt/zsim $(GFXB)/phys_skip.hex $(GFXB)/golden.hex
	@$(call gfx_run,phys_skip)
	@grep -E "^PHYSBENCH|^gfx: frames|#PANEL|#SLEEP" $(GFXB)/phys_skip.log
	@python3 tools/gfx_check.py $(GFXB)/phys_skip.gram $(GFXB)/golden.hex \
	  $$(sed -n 's/#define SC_\(X0\|X1\|Y0\|Y1\) //p' $(GFXB)/gfx_scene.h | tr '\n' ' ') \
	  && grep -q "TEST PASSED" $(GFXB)/phys_skip.log && grep -q "checks failed: 0" $(GFXB)/phys_skip.log \
	  && grep -q " gfx_frames=1$$" $(GFXB)/phys_skip.log && grep -q "^gfx: frames=2 " $(GFXB)/phys_skip.log \
	  && echo "gfx_skip_test: TEST PASSED" || { echo "gfx_skip_test: TEST FAILED"; exit 1; }
endif
gfx_bench:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) gfx_bench
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(GFXB)/vlt/zsim $(GFXB)/phys_idle.hex $(GFXB)/phys_gfx.hex \
	  $(GFXB)/cm_idle.hex $(GFXB)/cm_gfx.hex
	@rm -f $(GFXB)/*.log
	@for p in phys_idle phys_gfx cm_idle cm_gfx; do \
	  ./$(GFXB)/vlt/zsim +ram=$(GFXB)/$$p.hex +words=$$(wc -l < $(GFXB)/$$p.hex) +dump=$(GFXB)/$$p.gram > $(GFXB)/$$p.log & \
	done; wait
	@for p in phys_idle phys_gfx cm_idle cm_gfx; do \
	  echo "$$p: $$(grep -E '^(PHYSBENCH|COREMARK) cycles' $(GFXB)/$$p.log | sed 's/ result=[0-9]*//') \
	    $$(grep -E '^Total ticks' $(GFXB)/$$p.log) $$(grep -E '^\[0\]crcfinal' $(GFXB)/$$p.log) \
	    $$(grep -E '#PANEL' $(GFXB)/$$p.log) $$(grep -c 'TEST PASSED' $(GFXB)/$$p.log)"; done
endif

# ---- SoC timing gate (v2 SoC on the Primer 25K's GW5A-25) ----
# `make soc_timing`: synthesizes the SoC with the v2 core once, places and
# routes TIMING_SEEDS seeds (3 at a time) and fails unless the WORST seed
# reaches 75 MHz, LUT4 use is <= 75 % and BSRAM use is <= TIMING_MAX_BSRAM
# blocks (48 of 56 since phase 4 of the game-acceleration plan; 42 before).
# Results: $(B)/soc_timing/summary.txt.
TIMING_SEEDS ?= 5
TIMING_DEFS ?= -DW1_NO_HPM -DW1_NO_DOT4   # FPGA build: no event counters (they read 0; Zihpm
                                          # allows it), no DOT4 (docs/watch1/AI.md)
TIMING_MAX_BSRAM ?= 48
TIMING_MHZ ?= 75             # the clock the gate asks for (the Gen 3 image: 66)
SOC_SYNTH_OPTS ?=           # e.g. -nolutram (the Gen 3 image: its small memories in flip-flops)
.PHONY: soc_timing
# `make soc_timing_home`: the same gate for the HOME image (contract §13.1:
# DOT4 in, no GFX engine); `soc_timing` is the GAME image's build.
.PHONY: soc_timing_home
# `make watch_timing`: the watch board's FPGA (fpga/watch/watch_top.sv: HOME
# with the PSRAM, NAND, AMOLED, both UARTs) on its real package and pins
# (GW5A-LV25MG121, fpga/watch/watch.cst), place and route over
# TIMING_SEEDS seeds at 75 MHz.
WTB := $(B)/watch_timing
.PHONY: watch_timing
watch_timing:
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(B)/soc/boot_nand.hex > /dev/null
	@mkdir -p $(WTB)
	@printf '`define W1_ROM_HEX "%s"\n' $(CURDIR)/$(B)/soc/boot_nand.hex > $(WTB)/rom.vh
	$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) watch_timing_run
.PHONY: watch_timing_run
watch_timing_run:
	$(OSS_BIN)/yosys -q -l $(WTB)/syn.log -p 'read_verilog -sv -Irtl -DGOWIN_DSP -DW1_NO_HPM -DW1_HOME -DW1_RAM_PSRAM $(WTB)/rom.vh $(PS_RTL) fpga/watch/watch_top.sv; synth_gowin -family gw5a -top watch_top -json $(WTB)/watch.json' > /dev/null
	python3 tools/soc_timing.py $(WTB)/watch.json $(WTB) --seeds $(TIMING_SEEDS) --cst fpga/watch/watch.cst \
	  --sdc fpga/watch/watch.sdc --device GW5A-LV25MG121NC1/I0 --max-bsram 52 --max-lut-pct 80 | tee $(WTB)/summary.txt

.PHONY: watch_bitstream
watch_bitstream: watch_timing
	$(OSS_BIN)/gowin_pack -d GW5A-25A -o $(WTB)/watch.fs $(WTB)/seed1.pnr.json
	@ls -lh $(WTB)/watch.fs

soc_timing_home:
	@$(MAKE) --no-print-directory B=$(B)/home TIMING_DEFS="-DW1_NO_HPM -DW1_HOME" soc_timing
soc_timing:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) soc_timing
else
	@mkdir -p $(B)/soc_timing
	@$(OSS_BIN)/yosys -q -l $(B)/soc_timing/syn.log -p 'read_verilog -sv -Irtl -DGOWIN_DSP $(TIMING_DEFS) $(SOC_RTL) fpga/primer25k/primer25k_top.sv; synth_gowin -family gw5a $(SOC_SYNTH_OPTS) -top primer25k_top -json $(B)/soc_timing/soc.json' > /dev/null
	@python3 tools/soc_timing.py $(B)/soc_timing/soc.json $(B)/soc_timing --seeds $(TIMING_SEEDS) \
	  --max-bsram $(TIMING_MAX_BSRAM) --freq $(TIMING_MHZ) --min-mhz $(TIMING_MHZ) --nextpnr $(OSS_BIN)/nextpnr-himbaechel
endif

# ---- Board bring-up on the Tang Primer 25K + Dock (docs/watch1/BRINGUP.md) ----
# `make bringup STEP=blink|uart_hello|pll_check|ddr_loop` builds $(B)/bringup/STEP.fs;
# `make flash STEP=...` loads it into the FPGA over the Dock's USB-C port
# (lost at power-off; FLASH=1 writes the on-board SPI flash instead).
# The Dock's LEDs sit on the READY and DONE pins, hence the pack options.
STEP         ?= blink
BRINGUP_DIR  := fpga/primer25k/bringup
BRINGUP_PACK := --ready_as_gpio --done_as_gpio
# step 7 (ddr_loop) runs the watch PSRAM's PHY
BRINGUP_EXTRA_ddr_loop := rtl/soc/psram_phy.sv
.PHONY: bringup flash ddr_loop_test
.SECONDEXPANSION:
$(B)/bringup/%.fs: $(BRINGUP_DIR)/%.sv $(BRINGUP_DIR)/uart_bringup.sv $(BRINGUP_DIR)/bringup.cst $$(BRINGUP_EXTRA_$$*)
	@mkdir -p $(B)/bringup
	$(OSS_BIN)/yosys -q -l $(B)/bringup/$*_syn.log -p 'read_verilog -sv $(BRINGUP_DIR)/$*.sv $(BRINGUP_DIR)/uart_bringup.sv $(BRINGUP_EXTRA_$*); synth_gowin -family gw5a -top $* -json $(B)/bringup/$*.json'
	$(OSS_BIN)/nextpnr-himbaechel --json $(B)/bringup/$*.json --write $(B)/bringup/$*_pnr.json \
	  --device $(GOWIN_DEVICE) --vopt family=$(GOWIN_FAMILY) --vopt cst=$(BRINGUP_DIR)/bringup.cst \
	  --freq 75 > $(B)/bringup/$*_pnr.log 2>&1 || { tail -20 $(B)/bringup/$*_pnr.log; exit 1; }
	@grep -E "Max frequency" $(B)/bringup/$*_pnr.log | tail -2
	$(OSS_BIN)/gowin_pack -d $(GOWIN_FAMILY) $(BRINGUP_PACK) -o $@ $(B)/bringup/$*_pnr.json 2> /dev/null
# `make soc_bitstream` (step 4): the v2 SoC with the 75 MHz PLL and the board
# build of the boot-ROM self-test (UART0 at 115200 baud); `make flash_soc`
# loads it. SOC_MHZ=50 leaves the PLL out (50 MHz straight from the pin);
# SOC_MHZ=64 with LOADER_BAUD=2000000 gives a loader at exactly 2 Mbaud
# (UART divisor 2), a rate the Dock's USB chip handles (it locks up at 1 Mbaud).
# SOC_ROM=loader puts the serial boot loader in the boot ROM instead of the
# self-test (programs then come over USB: `make load`, below); SOC_ROM=probe
# the SDRAM probe (tests/soc/sdram_probe.S: 1 MB past the caches, from ROM).
# Placement occasionally fails on a full chip; another SOC_SEED fixes it.
SOC_MHZ  ?= 75
SOC_SEED ?= 1
SOC_ROM  ?= selftest
LOADER_BAUD ?= 115200
SOC_ROM_HEX = $(if $(filter loader,$(SOC_ROM)),$(B)/soc/boot_loader_$(LOADER_BAUD).hex,$(if $(filter probe,$(SOC_ROM)),$(B)/soc/sdram_probe.hex,$(B)/soc/soc_selftest_board$(SOC_MHZ).hex))
SOC_FS      = $(B)/socbit/w1_soc_$(SOC_MHZ)mhz$(if $(filter loader probe,$(SOC_ROM)),_$(SOC_ROM)).fs
SOC_DLL := $(if $(filter 50,$(SOC_MHZ)),27,$(if $(filter 64,$(SOC_MHZ)),35,41))
# The SDRAM module's DQ12 is on ball B2, one of the GW5A's I2C configuration
# pins: unless both nextpnr and gowin_pack release them, B2 floats and half
# of all words come back wrong (measured on the board, 2026-11-20).
PRIMER_PNR_PINS  := --vopt i2c_as_gpio
PRIMER_PACK_PINS := --ready_as_gpio --i2c_as_gpio
.PHONY: soc_bitstream flash_soc
# `make soc_bitstream_home`: the HOME image (contract §13.1: DOT4 and the
# framebuffer display streamer, no GFX engine) in $(B)/home/socbit.
.PHONY: soc_bitstream_home
soc_bitstream_home:
	@$(MAKE) --no-print-directory B=$(B)/home TIMING_DEFS="-DW1_NO_HPM -DW1_HOME" soc_bitstream
$(B)/soc/soc_selftest_board$(SOC_MHZ).hex: tests/soc/soc_selftest.S tests/soc/soc.ld tests/soc/platform.inc
	@mkdir -p $(B)/soc
	$(CC) $(CCFLAGS) -DBOARD -DUART_DLL=$(SOC_DLL) -nostdlib -T tests/soc/soc.ld -Wl,-m,elf32lriscv -o $(B)/soc/soc_selftest_board$(SOC_MHZ).elf $<
	riscv64-unknown-elf-objcopy -O binary $(B)/soc/soc_selftest_board$(SOC_MHZ).elf $(B)/soc/soc_selftest_board$(SOC_MHZ).bin
	python3 tools/bin2hex.py $(B)/soc/soc_selftest_board$(SOC_MHZ).bin $@
soc_bitstream:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) soc_bitstream
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(SOC_ROM_HEX)
	@mkdir -p $(B)/socbit
	@printf '`define W1_ROM_HEX "%s"\n`define W1_SYS_HZ %s_000_000\n%s\n%b\n' $(CURDIR)/$(SOC_ROM_HEX) $(SOC_MHZ) \
	  '$(if $(filter 50,$(SOC_MHZ)),,`define W1_USE_PLL)' \
	  '$(if $(filter 64,$(SOC_MHZ)),`define W1_PLL_IDIV 5\n`define W1_PLL_MDIV 96\n`define W1_PLL_ODIV 15)' > $(B)/socbit/board_defs.vh
	$(OSS_BIN)/yosys -q -l $(B)/socbit/syn.log -p 'read_verilog -sv -Irtl -DGOWIN_DSP $(TIMING_DEFS) $(B)/socbit/board_defs.vh $(SOC_RTL) fpga/primer25k/primer25k_top.sv; synth_gowin -family gw5a $(SOC_SYNTH_OPTS) -top primer25k_top -json $(B)/socbit/soc.json' > /dev/null
	$(OSS_BIN)/nextpnr-himbaechel --json $(B)/socbit/soc.json --write $(B)/socbit/soc_pnr.json \
	  --device $(GOWIN_DEVICE) --vopt family=$(GOWIN_FAMILY) --vopt cst=fpga/primer25k/primer25k_soc.cst $(PRIMER_PNR_PINS) \
	  --freq $(SOC_MHZ) --seed $(SOC_SEED) --router2-tmg-ripup > $(B)/socbit/pnr.log 2>&1 || { tail -5 $(B)/socbit/pnr.log; echo "try another SOC_SEED"; exit 1; }
	@grep -E "Max frequency" $(B)/socbit/pnr.log | tail -3
	$(OSS_BIN)/gowin_pack -d $(GOWIN_FAMILY) $(PRIMER_PACK_PINS) -o $(SOC_FS) $(B)/socbit/soc_pnr.json 2> /dev/null
	@echo "bitstream: $(SOC_FS)"
endif
flash_soc:
	$(OSS_BIN)/openFPGALoader -b tangprimer25k $(if $(FLASH),-f) $(SOC_FS)

# ---- Programs through the boot loader (docs/watch1/BRINGUP.md steps 5-6) ----
# `make board_progs` builds the SDRAM test and CoreMark for the board's clock
# (SOC_MHZ); `make load PROG=sdram_test|coremark` sends one to a board running
# the loader bitstream and shows its output (PORT, default /dev/ttyUSB1);
# `make load ELF=file.elf` sends any program linked for RAM, Zephyr images
# included.
# `make loader_test` runs the whole path in simulation: loader ROM, a packet
# from tools/w1load.py fed into UART0, the SDRAM test and CoreMark (2
# iterations, too short for CoreMark's own 10 s rule: the CRCs are checked).
PORT          ?= /dev/ttyUSB1
PROG          ?= sdram_test
CM_BOARD_ITER ?= 3100
BOARDB        := $(B)/board$(SOC_MHZ)
.PHONY: board_progs load loader_test
$(B)/soc/sdram_probe.hex: tests/soc/sdram_probe.S tests/soc/soc.ld tests/soc/platform.inc
	@mkdir -p $(B)/soc
	$(CC) -march=rv32im_zicsr -mabi=ilp32 -nostdlib -T tests/soc/soc.ld -Wl,-m,elf32lriscv -o $(B)/soc/sdram_probe.elf $<
	riscv64-unknown-elf-objcopy -O binary $(B)/soc/sdram_probe.elf $(B)/soc/sdram_probe.bin
	python3 tools/bin2hex.py $(B)/soc/sdram_probe.bin $@
$(B)/soc/boot_loader_%.hex: tests/soc/boot_loader.S tests/soc/soc.ld tests/soc/platform.inc
	@mkdir -p $(B)/soc
	$(CC) -march=rv32im_zicsr_zifencei -mabi=ilp32 -DLOADER_BAUD=$* -nostdlib -T tests/soc/soc.ld -Wl,-m,elf32lriscv -o $(B)/soc/boot_loader_$*.elf $<
	riscv64-unknown-elf-objcopy -O binary $(B)/soc/boot_loader_$*.elf $(B)/soc/boot_loader_$*.bin
	python3 tools/bin2hex.py $(B)/soc/boot_loader_$*.bin $@
$(BOARDB)/sdram_test.elf: bench/soc/sdram_test.c $(SOCB_DEPS)
	@mkdir -p $(BOARDB)
	$(CC) $(SOCB_CFLAGS) -DSOC_TICK_DIV=$(SOC_MHZ) -o $@ $(SOCB_SRCS) bench/soc/sdram_test.c
$(BOARDB)/coremark.elf: $(SOCB_DEPS) $(CM_SRCS) bench/coremark/core_portme.c bench/coremark/ee_printf.c
	@mkdir -p $(BOARDB)
	$(CC) $(SOCB_CFLAGS) -DSOC_TICK_DIV=$(SOC_MHZ) -DCPU_HZ=$(SOC_MHZ)000000 -DITERATIONS=$(CM_BOARD_ITER) \
	  -DCM_TIMER_US -DPERFORMANCE_RUN=1 -DFLAGS_STR='"board $(SOC_MHZ) MHz"' -I bench/coremark -I $(COREMARK_DIR) -o $@ $(SOCB_SRCS) $(CM_SRCS)
board_progs: $(BOARDB)/sdram_test.elf $(BOARDB)/coremark.elf
load: $(if $(ELF),,$(BOARDB)/$(PROG).elf)
	python3 tools/w1load.py $(or $(ELF),$(BOARDB)/$(PROG).elf) --port $(PORT) --baud $(LOADER_BAUD)
LTB := $(B)/loadtest
$(LTB)/sdram_test.elf: bench/soc/sdram_test.c $(SOCB_DEPS)
	@mkdir -p $(LTB)
	$(CC) $(SOCB_CFLAGS) -DSDRAM_TEST_KB=64 -o $@ $(SOCB_SRCS) bench/soc/sdram_test.c
$(LTB)/coremark.elf: $(SOCB_DEPS) $(CM_SRCS) bench/coremark/core_portme.c bench/coremark/ee_printf.c
	@mkdir -p $(LTB)
	$(CC) $(SOCB_CFLAGS) -DITERATIONS=2 -DPERFORMANCE_RUN=1 -DFLAGS_STR='"loader test"' \
	  -I bench/coremark -I $(COREMARK_DIR) -o $@ $(SOCB_SRCS) $(CM_SRCS)
$(LTB)/vlt/zsim: $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv $(B)/soc/boot_loader_4687500.hex
	@mkdir -p $(LTB)/vlt
	verilator --binary --Wall --timing -O2 $(SOC_VDEF) -DROM_HEX='"$(B)/soc/boot_loader_4687500.hex"' -DPASS_STR='"SDRAM PASS"' \
	  -DMAX_CYCLES=30000000 --Mdir $(LTB)/vlt -o zsim $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv > /dev/null
loader_test:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) loader_test
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) $(LTB)/vlt/zsim $(LTB)/sdram_test.elf $(LTB)/coremark.elf
	@ok=1; for p in sdram_test:SDRAM_PASS coremark:GFXBENCH_DONE; do \
	  n=$${p%%:*}; s=$$(echo $${p#*:} | tr _ ' '); \
	  python3 tools/w1load.py $(LTB)/$$n.elf --out $(LTB)/$$n.pkt 2> /dev/null; \
	  ./$(LTB)/vlt/zsim +uart_in=$(LTB)/$$n.pkt +uart_bit=16 "+pass=$$s" > $(LTB)/$$n.log 2>&1; \
	  echo "$$n: $$(grep -E '^OK|SDRAM PASS|SDRAM FAIL|Iterations/Sec|crcstate|BAD' $(LTB)/$$n.log | tr '\n' ' ')"; \
	  grep -q "TEST PASSED" $(LTB)/$$n.log || ok=0; \
	  [ $$n != coremark ] || [ $$(grep -cE 'crclist *: 0xe714|crcmatrix *: 0x1fd7|crcstate *: 0x8e3a' $(LTB)/$$n.log) = 3 ] || ok=0; \
	done; [ $$ok = 1 ] && echo "loader_test: TEST PASSED" || { echo "loader_test: TEST FAILED"; exit 1; }
endif

bringup: $(B)/bringup/$(STEP).fs
# `make ddr_loop_test`: step 7 in simulation, its jumper wires modelled as
# delays across two byte times, and with no wires (must report FAIL)
$(B)/vlt_ddr_loop/dltb: $(BRINGUP_DIR)/ddr_loop.sv $(BRINGUP_DIR)/uart_bringup.sv rtl/soc/psram_phy.sv tb/ddr_loop_tb.sv
	@mkdir -p $(B)/vlt_ddr_loop
	verilator --binary --timing -Wno-fatal -Wno-lint -Wno-style --timescale 1ns/1ps -O2 --Mdir $(B)/vlt_ddr_loop -o dltb \
	  $^ --top-module ddr_loop_tb > /dev/null
ddr_loop_test: $(B)/vlt_ddr_loop/dltb
	@ok=1; for w in 0.1 0.6 1.1 1.7; do r=$$(./$< +wire=$$w | grep -E "^DDR" | tail -1); echo "wire $$w: $$r"; \
	  echo "$$r" | grep -q "PASS$$" || ok=0; done; \
	r=$$(./$< +open | grep -E "^DDR" | tail -1); echo "no wires: $$r"; echo "$$r" | grep -q "FAIL$$" || ok=0; \
	[ $$ok = 1 ] && echo "ddr_loop_test: TEST PASSED" || { echo "ddr_loop_test: TEST FAILED"; exit 1; }
flash: $(B)/bringup/$(STEP).fs
	$(OSS_BIN)/openFPGALoader -b tangprimer25k $(if $(FLASH),-f) $<

# ---- Gowin timing flow with the OSS CAD Suite ----
# `make gowin_timing GOWIN_FREQ=75 GOWIN_SEED=1` prints post-route Fmax and use.
# GOWIN_BOARD=primer25k (default): GW5A-25, the watch's FPGA.
# GOWIN_BOARD=tangnano20k: GW2AR-18, the earlier sandbox.
OSS_BIN      ?= $(HOME)/tools/oss-cad-suite-20261027/bin
GOWIN_BOARD  ?= primer25k
ifeq ($(GOWIN_BOARD),tangnano20k)
GOWIN_DEVICE ?= GW2AR-LV18QN88C8/I7
GOWIN_FAMILY ?= GW2A-18C
GOWIN_SYNTH_FAMILY ?= gw2a
else
GOWIN_DEVICE ?= GW5A-LV25MG121NC1/I0
GOWIN_FAMILY ?= GW5A-25A
GOWIN_SYNTH_FAMILY ?= gw5a
endif
GOWIN_FREQ   ?= 75
GOWIN_SEED   ?= 1
GOWIN_RTL    := fpga/gowin/gowin_timing_top.sv $(FPGA_PIPE_RTL)

.PHONY: gowin_timing

$(B)/gowin/cpu.json: $(GOWIN_RTL) rtl/fpga_prog_init.sv | $(B)
	@mkdir -p $(B)/gowin
	@$(OSS_BIN)/yosys -q -l $(B)/gowin/syn.log -p 'read_verilog -sv -Irtl -DFPGA -DGOWIN -DGOWIN_DSP -DGOWIN_TIMING $(GOWIN_RTL); synth_gowin -family $(GOWIN_SYNTH_FAMILY) -top gowin_timing_top -json $@; stat' > /dev/null
	$(call yosys_conflict_check,$(B)/gowin/syn.log,$@)

gowin_timing: $(B)/gowin/cpu.json
	@$(OSS_BIN)/nextpnr-himbaechel --json $< --device $(GOWIN_DEVICE) --vopt family=$(GOWIN_FAMILY) --vopt cst=fpga/gowin/$(GOWIN_BOARD).cst --freq $(GOWIN_FREQ) --seed $(GOWIN_SEED) --report $(B)/gowin/report.json > $(B)/gowin/pnr.log 2>&1 || true
	@grep -E "Max frequency" $(B)/gowin/pnr.log | tail -1
	@grep -A12 "Device utilisation" $(B)/gowin/pnr.log | grep -E "LUT4|DFF|ALU|BSRAM|SSRAM|MULT" || true

# ---- AGB2D: the Gen 3 port's 2D engine (docs/watch1/AGB2D.md) ----
# `make agb2d_test`: scenes from tests/agb2d/gen.c drawn by the RTL behind
# a PSRAM-timed VRAM and compared pixel by pixel with the reference model
# (common/agb2d). Scenes 0-4 are random stress (busier than any game; a
# line that does not finish in time is dropped, every drawn one must
# match); 5 has scanline effects and VRAM writes between lines; 6 and 7
# are an overworld and a battle. 5-7 must never drop a line.
# AGB2D_SCENES: scene:seed pairs.
AGB2D_RTL    := rtl/agb2d/agb2d_mul12.sv rtl/agb2d/agb2d_cache.sv rtl/agb2d/agb2d.sv
AGB2D_B      := $(B)/agb2d
AGB2D_SCENES ?= 0:1 0:2 1:3 1:4 2:5 2:6 3:7 3:8 4:10 4:11 4:12 4:13 5:15 5:16 6:1 6:2 6:3 7:1 7:2 7:3
.PHONY: agb2d_test
$(AGB2D_B)/gen: tests/agb2d/gen.c common/agb2d/agb2d.c common/agb2d/agb2d.h
	@mkdir -p $(AGB2D_B)
	cc -std=c11 -O2 -Wall -Wextra -Werror -Icommon/agb2d -o $@ tests/agb2d/gen.c common/agb2d/agb2d.c -lm
$(AGB2D_B)/v/agb2d_tb: $(AGB2D_RTL) tb/agb2d_tb.sv
	@rm -rf $(AGB2D_B)/v && mkdir -p $(AGB2D_B)
	verilator --binary --timing --timescale 1ns/1ps -O2 -Wno-fatal -Wno-lint -Wno-style -Wno-UNOPTFLAT \
	  --top-module agb2d_tb --Mdir $(AGB2D_B)/v -o agb2d_tb $(AGB2D_RTL) tb/agb2d_tb.sv \
	  > $(AGB2D_B)/v.log 2>&1 || { grep -m8 -i error $(AGB2D_B)/v.log; exit 1; }
agb2d_test: $(AGB2D_B)/gen $(AGB2D_B)/v/agb2d_tb
	@for t in $(AGB2D_SCENES); do d=$(AGB2D_B)/s$${t%%:*}_$${t#*:}; mkdir -p $$d; \
	  $(AGB2D_B)/gen $${t%%:*} $${t#*:} 2 $$d && \
	  $(AGB2D_B)/v/agb2d_tb +dir=$$d +frames=2 $$([ $${t%%:*} -lt 5 ] && echo +late_ok) > $$d/log; \
	  printf "scene %s seed %-3s " $${t%%:*} $${t#*:}; grep agb2d_tb $$d/log; \
	  grep -q "AGB2D PASS" $$d/log || { head -12 $$d/log; exit 1; }; done
	@echo "agb2d_test: TEST PASSED"

# ---- the Gen 3 port on the PC (docs/watch1/POKEMON.md, step 2) ----
# `make pokeport POKE=~/src/pokeemerald`: the user's own checkout of a pret
# decompilation built as a 32-bit x86 Linux program, with the port layer
# (common/agbport) in place of the GBA's hardware and AGB2D's model drawing
# the frames. Nothing of the game enters this repository: its objects stay
# in $(POKE)/build/pc, the program goes to $(B)/pokeport.
# The first build unpacks a 32-bit libc and libpng's headers into
# $(POKE_SYSROOT) (no root needed; see common/agbport/build/sysroot.sh).
POKE         ?= $(HOME)/src/pokeemerald
POKE_SYSROOT ?= deps/sysroot32
POKE_B       := $(B)/pokeport
POKE_TOOLS   := bin2c gbafix gbagfx jsonproc mapjson mid2agb preproc ramscrgen rsfont scaninc wav2agb
POKE_PORT    := common/agbport/port_hw.c common/agbport/port_dma.c common/agbport/port_timer.c common/agbport/port_fault.c common/agbport/bios.c common/agbport/save_rtc.c \
  common/agbport/m4a_mix.c common/agbport/m4a_seq.c common/agbport/port_wav.c common/agbport/port_live.c common/agbport/misc.c common/agbport/png.c common/agb2d/agb2d.c
.PHONY: pokeport pokeport_frames
$(POKE_SYSROOT)/gcc32:
	common/agbport/build/sysroot.sh $(POKE_SYSROOT)
pokeport: $(POKE_SYSROOT)/gcc32
	@test -f $(POKE)/Makefile || { echo "no decompilation in POKE=$(POKE)"; exit 1; }
	@G=$$(cd $(POKE_SYSROOT) && pwd)/gcc32; A=$$(pwd)/common/agbport; \
	for t in $(POKE_TOOLS); do PKG_CONFIG_PATH=$$(dirname $$G)/pc $(MAKE) -s -C $(POKE)/tools/$$t || exit 1; done; \
	GCC32=$$G $(MAKE) -s -C $(POKE) -f $$A/build/port.mk -j$$(nproc) pc-objs MODERN=1 OBJ_DIR=build/pc \
	  CPP="$$G -E -iquote $$A/include" CC1=$$A/build/cc1-x86 AS=$$A/build/as-x86 LIBPATH= PREFIX=none- MODERNCC=true
	@mkdir -p $(POKE_B)
	@G=$$(cd $(POKE_SYSROOT) && pwd)/gcc32; cd $(POKE) && $$G -static -O2 -o $(CURDIR)/$(POKE_B)/pokeemerald \
	  $$(cat build/pc/objs.txt) $(addprefix $(CURDIR)/,$(POKE_PORT)) -iquote include -I$(CURDIR)/common/agb2d -I$(CURDIR)/common/agbport \
	  -DMODERN=1 -fcommon -fwrapv -fno-strict-aliasing -w -lm \
	  -Wl,-Ttext-segment=0x40000000 -Wl,--section-start=ewram_data=0x02000000 -Wl,--defsym=gNumMusicPlayers=4 -Wl,--defsym=gMaxLines=0
	@echo "pokeport: $(POKE_B)/pokeemerald"
# `make pokeport_play`: play it in a window (common/agbport/viewer/pokeview.c,
# SDL2): X = A, Z = B, Return = START, Backspace = SELECT, arrows, A = L,
# S = R, Escape quits. The save is $(POKE_B)/emerald.sav.
.PHONY: pokeport_play
$(POKE_B)/pokeview: common/agbport/viewer/pokeview.c common/agbport/port_live.h
	@mkdir -p $(POKE_B)
	cc -std=gnu11 -O2 -Wall -Icommon/agbport -o $@ $< -lSDL2
pokeport_play: pokeport $(POKE_B)/pokeview
	cd $(POKE_B) && W1_SAVE=$(CURDIR)/$(POKE_B)/emerald.sav ./pokeview ./pokeemerald --quiet

# `make pokeport_rv_objs`: the same checkout's objects for RV32 (step 3), into
# $(POKE)/build/rv: the game's addresses moved by common/agbport/rv/include
# and a generated io_reg.h (docs/watch1/POKEMON.md). Not linked yet.
.PHONY: pokeport_rv_objs
pokeport_rv_objs: $(POKE_SYSROOT)/gcc32
	@G=$$(cd $(POKE_SYSROOT) && pwd)/gcc32; for t in $(POKE_TOOLS); do PKG_CONFIG_PATH=$$(dirname $$G)/pc $(MAKE) -s -C $(POKE)/tools/$$t || exit 1; done
	@A=$$(pwd)/common/agbport; R="$(MAKE) -s -C $(POKE) -f $$A/build/port_rv.mk MODERN=1 OBJ_DIR=build/rv MODERNCC=true LIBPATH= PREFIX=none-"; \
	$$R rv-io-reg && $$R -j$$(nproc) pc-objs CC1=$$A/build/cc1-rv AS=$$A/build/as-rv \
	  CPP="riscv64-unknown-elf-gcc -march=rv32im_zicsr -mabi=ilp32 --specs=picolibc.specs -E -iquote build/rv/include -iquote $$A/rv/include"
	@echo "pokeport_rv_objs: $$(wc -w < $(POKE)/build/rv/objs.txt) objects in $(POKE)/build/rv"
# `make pokeport_rv`: linked for the Gen 3 image (common/agbport/rv/gen3.ld),
# with the RV32 port layer and the input script compiled in;
# $(POKE_B)/rv/pokeemerald.elf and .hex (one word a line, for the testbench's
# RAM preload). POKE_RV_FRAMES: halt after that many frames (0: never).
POKE_RV_FRAMES ?= 0
POKE_RV_CC := riscv64-unknown-elf-gcc -march=rv32im_zicsr -mabi=ilp32 --specs=picolibc.specs -O2 -DPORT_RV
POKE_RV_PORT := common/agbport/rv/port_rv.c common/agbport/port_dma.c common/agbport/port_timer.c \
  common/agbport/bios.c common/agbport/save_rtc.c common/agbport/misc.c common/agbport/m4a_mix.c common/agbport/m4a_seq.c
.PHONY: pokeport_rv
pokeport_rv: pokeport_rv_objs
	@mkdir -p $(POKE_B)/rv
	python3 common/agbport/build/input2c.py common/agbport/emerald_newgame.txt > $(POKE_B)/rv/input.c
	cd $(POKE) && $(POKE_RV_CC) -DPORT_FRAMES=$(POKE_RV_FRAMES) -nostartfiles -static -T $(CURDIR)/common/agbport/rv/gen3.ld \
	  -Wl,-m,elf32lriscv -Wl,--wrap=SoundMain -Wl,--defsym=gNumMusicPlayers=4 -Wl,--defsym=gMaxLines=0 -Wl,-Map=$(CURDIR)/$(POKE_B)/rv/pokeemerald.map \
	  -iquote build/rv/include -iquote $(CURDIR)/common/agbport/rv/include -iquote include \
	  -I$(CURDIR)/common/agbport -I$(CURDIR)/common/agbport/rv/include -DMODERN=1 -fcommon -w \
	  -o $(CURDIR)/$(POKE_B)/rv/pokeemerald.elf $(CURDIR)/common/agbport/rv/crt0.S $$(cat build/rv/objs.txt) \
	  $(addprefix $(CURDIR)/,$(POKE_RV_PORT)) $(CURDIR)/$(POKE_B)/rv/input.c -lm
	riscv64-unknown-elf-objcopy -O binary $(POKE_B)/rv/pokeemerald.elf $(POKE_B)/rv/pokeemerald.bin
	python3 tools/bin2hex.py $(POKE_B)/rv/pokeemerald.bin $(POKE_B)/rv/pokeemerald.hex
	@riscv64-unknown-elf-size $(POKE_B)/rv/pokeemerald.elf
# `make pokeport_rv_sim`: that image on the Gen 3 SoC (the v2 core, AGB2D, its
# lines through DISP_QSPI to the panel model) in Verilator, at about 1 M
# cycles a second; 1.25 M cycles a frame. POKE_RV_CYCLES: when to stop; the
# panel's picture every 60 frames to $(POKE_B)/rv/sim/panel_NNNNN.png.
POKE_RV_CYCLES ?= 1000000000
$(POKE_B)/rv/vlt/zsim: $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv tb/spinand_model.sv tb/w1_soc_tb.sv $(B)/soc/boot_ram.hex
	@mkdir -p $(POKE_B)/rv/vlt
	verilator --binary --timing -O3 -Wno-fatal -Wno-lint -Wno-style -DW1_SOC_V2 -DW1_GEN3 -DROM_HEX='"$(B)/soc/boot_ram.hex"' \
	  -DMAX_CYCLES=$(POKE_RV_CYCLES) --Mdir $(POKE_B)/rv/vlt -o zsim $(SOC_RTL) tb/sdram_model.sv tb/co5300_model.sv \
	  tb/spinand_model.sv tb/w1_soc_tb.sv > $(POKE_B)/rv/vlt.log 2>&1 || { grep -m8 -iE "error|%Warn" $(POKE_B)/rv/vlt.log; exit 1; }
.PHONY: pokeport_rv_sim
pokeport_rv_sim:
ifneq ($(SOC_CPU),v2)
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) pokeport_rv_sim
else
	@$(MAKE) --no-print-directory SOC_CPU=v2 B=$(B) pokeport_rv $(POKE_B)/rv/vlt/zsim
	@rm -rf $(POKE_B)/rv/sim && mkdir -p $(POKE_B)/rv/sim
	./$(POKE_B)/rv/vlt/zsim +ram=$(POKE_B)/rv/pokeemerald.hex +words=$$(wc -l < $(POKE_B)/rv/pokeemerald.hex) +panel_real \
	  +dump_every=60 +dump_prefix=$(POKE_B)/rv/sim/panel +dump=$(POKE_B)/rv/sim/last.dump | tee $(POKE_B)/rv/sim/log
	@for d in $(POKE_B)/rv/sim/*.dump; do python3 tools/panel_png.py $$d $${d%.dump}.png > /dev/null; done
endif
# `make pokeport_frames`: a new game from a blank save, played by
# common/agbport/emerald_newgame.txt at twice the GBA's speed (about two
# minutes), every 200th frame to $(POKE_B)/frames: the intro, the title, Birch,
# the van, Littleroot Town from about frame 9200.
pokeport_frames: pokeport
	@rm -rf $(POKE_B)/frames && mkdir -p $(POKE_B)/frames
	W1_SAVE=$(POKE_B)/frames/blank.sav $(POKE_B)/pokeemerald --frames 14000 --period-us 8000 --quiet \
	  --input common/agbport/emerald_newgame.txt --dump $(POKE_B)/frames --dump-every 200

# ---- the two brothers (docs/watch1/AGENT.md) ----
# `make agent_test`: the PC gateway (agent/pc/brother.py: the small and the
# big brother) and the phone's relay (agent/phone/relay.py) against
# stand-ins for both models and opencode; nothing touches the real models.
.PHONY: agent_test
agent_test:
	@timeout 300 python3 tests/agent/test_brother.py
