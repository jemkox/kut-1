// watch_top.sv — the watch board's FPGA: GW5A-LV25MG121 (6 x 6 mm BGA-121),
// the HOME image (contract §13.1) with the 64 MB Octal DDR PSRAM, the SPI
// NAND, the AMOLED through the framebuffer streamer, UART1 to the ESP32 and
// UART0 on test pads. Pins and banks in watch.cst (docs/watch1/PCB_PLAN.md).
// Clock: a 25 MHz oscillator, PLL to 75 MHz (and 75 MHz at 90 degrees for
// the PSRAM's CK). No reset button: the PLL's lock releases reset.
`ifndef W1_ROM_HEX
`define W1_ROM_HEX "build/soc/boot_nand.hex"
`endif
`default_nettype none
module watch_top (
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
  wire clk, clk90, lock;
  /* verilator lint_off PINCONNECTEMPTY */
  PLLA #(.FCLKIN("25"), .IDIV_SEL(1), .FBDIV_SEL(1), .MDIV_SEL(36), .ODIV0_SEL(12),
         .ODIV1_SEL(12), .CLKOUT0_EN("TRUE"), .CLKOUT1_EN("TRUE"), .CLKOUT1_PE_COARSE(3)) PLL(
    .CLKIN(clk_25), .CLKFB(1'b0), .RESET(1'b0), .PLLPWD(1'b0), .RESET_I(1'b0), .RESET_O(1'b0),
    .PSSEL(3'd0), .PSDIR(1'b0), .PSPULSE(1'b0), .SSCPOL(1'b0), .SSCON(1'b0), .SSCMDSEL(7'd0),
    .SSCMDSEL_FRAC(3'd0), .MDCLK(1'b0), .MDOPC(2'd0), .MDAINC(1'b0), .MDWDI(8'd0), .MDRDO(),
    .LOCK(lock), .CLKOUT0(clk), .CLKOUT1(clk90), .CLKOUT2(), .CLKOUT3(), .CLKOUT4(), .CLKOUT5(),
    .CLKOUT6(), .CLKFBOUT());
  /* verilator lint_on PINCONNECTEMPTY */

  reg [6:0] por = 7'd0;
  reg [1:0] ls = 2'b00;
  always @(posedge clk) begin
    ls  <= {ls[0], lock};
    por <= !ls[1] ? 7'd0 : (por[6] ? por : por + 7'd1);
  end
  wire rst = !por[6];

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
  w1_soc #(.SYS_CLK_HZ(32'd75_000_000), .TICK_DIV(75), .HAS_DISP_DMA(1'b0), .HAS_NAND(1'b1),
           .HAS_GFX(1'b0), .ROM_HEX(`W1_ROM_HEX)) SOC(
    .clk(clk), .clk90(clk90), .rst(rst),
    .uart0_txd(uart0_txd), .uart0_rxd(uart0_rxd), .uart1_txd(uart1_txd), .uart1_rxd(uart1_rxd),
    .lcd_sclk(), .lcd_mosi(), .lcd_cs_n(), .lcd_dc(),
    .disp_sclk(disp_sclk), .disp_cs_n(disp_cs_n), .disp_d(disp_d), .disp_te(disp_te),
    .leds(),
    .nand_sck(n_sck), .nand_cs_n(n_cs_n), .nand_ctl_oe(n_ctl_oe), .nand_io_o(n_io_o),
    .nand_io_oe(n_io_oe), .nand_io_i(n_io_i),
    .ps_ce_n(ps_ce_n), .ps_ck(ps_ck), .ps_dq_o(dq_o), .ps_dq_oen(dq_oen), .ps_dq_i(dq_i),
    .ps_dqs_o(dqs_o), .ps_dqs_oen(dqs_oen), .ps_dqs_i(dqs_i),
    .halt(), .uart0_tap_valid(), .uart0_tap_byte());
  /* verilator lint_on PINCONNECTEMPTY */
endmodule
`default_nettype wire
