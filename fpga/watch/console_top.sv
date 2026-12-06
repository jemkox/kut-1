// console_top.sv — the watch board's FPGA (GW5A-LV25MG121) with the GBC
// console image (contract §13.1, §13.5): the W1 shell around Watch 1's own
// Game Boy Color core (rtl/gbc/gbc_shell.sv, docs/watch1/GBC.md). Same pins
// as the HOME image (watch.cst); UART0 is not used.
// Clocks: a 25 MHz oscillator, PLL VCO at 900 MHz: 75 MHz (and 75 MHz at 90
// degrees for the PSRAM's CK) for the shell, 33.33 MHz for the core.
`ifndef GBC_FW_HEX
`define GBC_FW_HEX "build/gbc/fw/gbc_shell.hex"
`endif
`default_nettype none
module console_top (
  input  wire       clk_25,
  // ESP32 link and test pads
  output wire       uart0_txd,
  input  wire       uart0_rxd,
  output wire       uart1_txd,
  input  wire       uart1_rxd,
  // AMOLED (through the bus switch, contract §7.3)
  output wire       disp_sclk, disp_cs_n,
  output wire [3:0] disp_d,
  input  wire       disp_te,
  // SPI NAND, shared with the ESP32 until CTRL.BUS_EN (contract §7.2)
  inout  wire       nand_sck, nand_cs_n,
  inout  wire [3:0] nand_io,
  // 64 MB Octal DDR PSRAM (1.8 V)
  output wire       ps_ce_n, ps_ck,
  inout  wire [7:0] ps_dq,
  inout  wire       ps_dqs
);
  wire clk, clk90, clk_g, lock;
  /* verilator lint_off PINCONNECTEMPTY */
  PLLA #(.FCLKIN("25"), .IDIV_SEL(1), .FBDIV_SEL(1), .MDIV_SEL(36), .ODIV0_SEL(12),
         .ODIV1_SEL(12), .ODIV2_SEL(27), .CLKOUT0_EN("TRUE"), .CLKOUT1_EN("TRUE"), .CLKOUT2_EN("TRUE"),
         .CLKOUT1_PE_COARSE(3)) PLL(
    .CLKIN(clk_25), .CLKFB(1'b0), .RESET(1'b0), .PLLPWD(1'b0), .RESET_I(1'b0), .RESET_O(1'b0),
    .PSSEL(3'd0), .PSDIR(1'b0), .PSPULSE(1'b0), .SSCPOL(1'b0), .SSCON(1'b0), .SSCMDSEL(7'd0),
    .SSCMDSEL_FRAC(3'd0), .MDCLK(1'b0), .MDOPC(2'd0), .MDAINC(1'b0), .MDWDI(8'd0), .MDRDO(),
    .LOCK(lock), .CLKOUT0(clk), .CLKOUT1(clk90), .CLKOUT2(clk_g), .CLKOUT3(), .CLKOUT4(), .CLKOUT5(),
    .CLKOUT6(), .CLKFBOUT());
  /* verilator lint_on PINCONNECTEMPTY */

  reg [6:0] por = 7'd0;
  reg [1:0] ls = 2'b00;
  always @(posedge clk) begin
    ls  <= {ls[0], lock};
    por <= !ls[1] ? 7'd0 : (por[6] ? por : por + 7'd1);
  end
  wire rst = !por[6];
  // the core's reset, brought into its clock
  reg [2:0] rg = 3'b111;
  always @(posedge clk_g) rg <= {rg[1:0], rst};
  wire rst_g = rg[2];
  assign uart0_txd = 1'b1;

  // PSRAM data and strobe
  wire [7:0] dq_o, dq_oen, dq_i;
  wire       dqs_o, dqs_oen, dqs_i;
  genvar i;
  generate for (i = 0; i < 8; i = i + 1) begin : g_ps
    IOBUF B(.I(dq_o[i]), .OEN(dq_oen[i]), .IO(ps_dq[i]), .O(dq_i[i]));
  end endgenerate
  IOBUF BS(.I(dqs_o), .OEN(dqs_oen), .IO(ps_dqs), .O(dqs_i));

  // NAND: high-Z until CTRL.BUS_EN (nand_ctl_oe), IO lines per controller
  wire       n_sck, n_cs_n, n_ctl_oe;
  wire [3:0] n_io_o, n_io_oe, n_io_i;
  /* verilator lint_off PINCONNECTEMPTY */
  IOBUF NSCK(.I(n_sck), .OEN(!n_ctl_oe), .IO(nand_sck), .O());
  IOBUF NCS(.I(n_cs_n), .OEN(!n_ctl_oe), .IO(nand_cs_n), .O());
  /* verilator lint_on PINCONNECTEMPTY */
  generate for (i = 0; i < 4; i = i + 1) begin : g_nand
    IOBUF B(.I(n_io_o[i]), .OEN(!n_io_oe[i]), .IO(nand_io[i]), .O(n_io_i[i]));
  end endgenerate

  /* verilator lint_off PINCONNECTEMPTY */
  gbc_shell #(.CLK_HZ(75_000_000), .GB_HZ(33_333_333), .FW_HEX(`GBC_FW_HEX)) SHELL(
    .clk(clk), .clk90(clk90), .rst(rst), .clk_g(clk_g), .rst_g(rst_g),
    .uart1_txd(uart1_txd), .uart1_rxd(uart1_rxd),
    .nand_sck(n_sck), .nand_cs_n(n_cs_n), .nand_ctl_oe(n_ctl_oe), .nand_io_o(n_io_o),
    .nand_io_oe(n_io_oe), .nand_io_i(n_io_i),
    .q_sclk(disp_sclk), .q_cs_n(disp_cs_n), .q_d(disp_d), .te(disp_te),
    .ps_ce_n(ps_ce_n), .ps_ck(ps_ck), .ps_dq_o(dq_o), .ps_dq_oen(dq_oen), .ps_dq_i(dq_i),
    .ps_dqs_o(dqs_o), .ps_dqs_oen(dqs_oen), .ps_dqs_i(dqs_i),
    .tohost_we(), .tohost());
  /* verilator lint_on PINCONNECTEMPTY */
endmodule
`default_nettype wire
