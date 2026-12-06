// primer25k_top.sv — Watch 1 SoC on the Tang Primer 25K + Dock (contract §15).
// Pins: primer25k_soc.cst (checked against Sipeed's examples and LiteX's
// Dock definition). Timing runs (`make soc_timing`) clock the SoC straight
// from the 50 MHz pin with nextpnr told 75 MHz. The board build (`make
// soc_bitstream`) defines W1_USE_PLL: a PLLA makes 75 MHz (50 x 18 / 12),
// or 64 MHz (50 / 5 x 96 / 15, SOC_MHZ=64: UART divisor 2 is exactly 2 Mbaud)
// from W1_PLL_IDIV/MDIV/ODIV, and the SoC is held in reset until it locks.
// W1_ROM_HEX picks the boot ROM image, W1_SYS_HZ the clock the SoC is told
// about.
`ifndef W1_ROM_HEX
`define W1_ROM_HEX "build/soc/soc_selftest.hex"
`endif
`ifndef W1_SYS_HZ
`define W1_SYS_HZ 75_000_000
`endif
`ifndef W1_PLL_IDIV
`define W1_PLL_IDIV 1
`define W1_PLL_MDIV 18
`define W1_PLL_ODIV 12
`endif
`default_nettype none
module primer25k_top (
  input  wire        clk_50,
  input  wire        reset_btn,           // Dock button S2, high while pressed
  output wire        uart_txd,            // USB-UART (BL616)
  input  wire        uart_rxd,
  output wire        led,
  // SDRAM module on the 40-pin header
  output wire        sdram_clk,
  output wire        sdram_cs_n, sdram_ras_n, sdram_cas_n, sdram_we_n,
  output wire [1:0]  sdram_ba,
  output wire [12:0] sdram_a,
  output wire [1:0]  sdram_dqm,
  inout  wire [15:0] sdram_dq,
  // AMOLED (QSPI) from GFX, and its TE output (pins TBC with the panel wiring)
  output wire        disp_sclk, disp_cs_n,
  output wire [3:0]  disp_d,
  input  wire        disp_te
);
  wire clk, lock;
`ifdef W1_USE_PLL
  /* verilator lint_off PINCONNECTEMPTY */
  PLLA #(.FCLKIN("50"), .IDIV_SEL(`W1_PLL_IDIV), .FBDIV_SEL(1), .MDIV_SEL(`W1_PLL_MDIV), .ODIV0_SEL(`W1_PLL_ODIV),
         .CLKOUT0_EN("TRUE")) PLL(
    .CLKIN(clk_50), .CLKFB(1'b0), .RESET(1'b0), .PLLPWD(1'b0), .RESET_I(1'b0), .RESET_O(1'b0),
    .PSSEL(3'd0), .PSDIR(1'b0), .PSPULSE(1'b0), .SSCPOL(1'b0), .SSCON(1'b0), .SSCMDSEL(7'd0),
    .SSCMDSEL_FRAC(3'd0), .MDCLK(1'b0), .MDOPC(2'd0), .MDAINC(1'b0), .MDWDI(8'd0), .MDRDO(),
    .LOCK(lock), .CLKOUT0(clk), .CLKOUT1(), .CLKOUT2(), .CLKOUT3(), .CLKOUT4(), .CLKOUT5(),
    .CLKOUT6(), .CLKFBOUT());
  /* verilator lint_on PINCONNECTEMPTY */
`else
  assign clk = clk_50;
  assign lock = 1'b1;
`endif

  // reset: held for 64 cycles after configuration and while S2 is pressed;
  // with the PLL also until it locks (contract §2: synchronous, at least 16
  // cycles). The timing build keeps the original one-register form: on this
  // nearly full chip even a two-flop change reshuffles the placement.
  reg [6:0] por = 7'd0;
`ifdef W1_USE_PLL
  reg [1:0] bs = 2'b00;
  always @(posedge clk) begin
    bs  <= {bs[0], !reset_btn && lock};
    por <= !bs[1] ? 7'd0 : (por[6] ? por : por + 7'd1);
  end
`else
  always @(posedge clk) por <= reset_btn ? 7'd0 : (por[6] ? por : por + 7'd1);
`endif
  wire rst = !por[6];

  // SDRAM clock = inverted sys_clk through an output DDR register
  ODDR SDCLK(.Q0(sdram_clk), .Q1(), .D0(1'b0), .D1(1'b1), .TX(1'b0), .CLK(clk));

  wire [15:0] dq_o;
  wire        dq_oe;
  assign sdram_dq = dq_oe ? dq_o : 16'hzzzz;

  wire [5:0] leds;
  /* verilator lint_off PINCONNECTEMPTY */
  // no GC9A01 on this board: DISP_DMA left out (the display is GFX's)
  w1_soc #(.SYS_CLK_HZ(32'(`W1_SYS_HZ)), .TICK_DIV(`W1_SYS_HZ / 1_000_000), .HAS_DISP_DMA(1'b0), .HAS_NAND(1'b0),
`ifdef W1_HOME
    .HAS_GFX(1'b0),                     // HOME image: no GFX engine (contract §13.1)
`endif
`ifdef W1_GEN3
`ifdef W1_GEN3_DEV
    // the Gen 3 image on the devkit: UART0 kept, for the loader and the
    // picture; UART1 (nothing on its pins here) out, to make room
    .HAS_GFX(1'b0), .HAS_AGB(1'b1), .HAS_UART1(1'b0),
`else
    .HAS_GFX(1'b0), .HAS_AGB(1'b1), .HAS_UART0(1'b0),   // Gen 3 image (docs/watch1/AGB2D.md)
`endif
`endif
           .ROM_HEX(`W1_ROM_HEX)) SOC(
    .clk(clk), .rst(rst),
    .uart0_txd(uart_txd), .uart0_rxd(uart_rxd), .uart1_txd(), .uart1_rxd(1'b1),
    .lcd_sclk(), .lcd_mosi(), .lcd_cs_n(), .lcd_dc(), .leds(leds),
    .nand_sck(), .nand_cs_n(), .nand_ctl_oe(), .nand_io_o(), .nand_io_oe(), .nand_io_i(4'hF),
    .disp_sclk(disp_sclk), .disp_cs_n(disp_cs_n), .disp_d(disp_d), .disp_te(disp_te),
    .sd_cke(), .sd_cs_n(sdram_cs_n), .sd_ras_n(sdram_ras_n), .sd_cas_n(sdram_cas_n),
    .sd_we_n(sdram_we_n), .sd_ba(sdram_ba), .sd_a(sdram_a), .sd_dqm(sdram_dqm),
    .sd_dq_o(dq_o), .sd_dq_oe(dq_oe), .sd_dq_i(sdram_dq),
    .halt(), .uart0_tap_valid(), .uart0_tap_byte());
  /* verilator lint_on PINCONNECTEMPTY */
  assign led = leds[0];
endmodule
`default_nettype wire
