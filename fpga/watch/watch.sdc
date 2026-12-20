# watch.sdc: clock targets of the watch image (watch_top.sv), for nextpnr, by the net names the
# PLL outputs get in the synthesized netlist (as console.sdc does for the console image).
# Checked on 2026-12-18 with oss-cad-suite 20261027 (make watch_timing; then soc_timing.py with --sdc):
# the image places and routes at 80.54 MHz against the 75.01 MHz target (PASS), 16902 LUT4 (73.4 %),
# 50 of 56 BSRAM. The paths from the 90 degree clock into the core clock are 1.0 to 1.1 ns.
# 25 MHz oscillator -> PLLA (VCO 25 x 36 = 900 MHz, divider 12) -> 75 MHz core clock, and the same
# 75 MHz shifted 90 degrees for the PSRAM's CK.
# nextpnr reads only create_clock. What is NOT expressed here (needs Gowin's own tools or a
# different checker):
#  - the 90 degree phase of the PSRAM clock (nextpnr times it as a second 75 MHz clock);
#  - the PSRAM read window: the part drives DQ and DQS 2 to 6.5 ns after CK (docs/watch1/PSRAM.md),
#    sampled four times a cycle by the controller;
#  - the PSRAM's setup and hold times at its pins (TODO: from its datasheet);
#  - the UART and display-sync inputs, which are slow and asynchronous.
create_clock -period 40.000 [get_nets clk_25_IBUF_I_O]
create_clock -period 13.333 [get_nets SOC.BUS.clk]
create_clock -period 13.333 [get_nets SOC.RAM.PHY.clk90]
