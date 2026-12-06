# console.sdc — clock targets of the GBC console image (console_top.sv), for
# nextpnr, by the names its timing report gives the PLL's output nets: 75 MHz
# for the shell, 33.33 MHz for the core
create_clock -period 13.333 [get_nets SHELL.FBQ.clk]
create_clock -period 30.000 [get_nets SHELL.CORE.clk]
