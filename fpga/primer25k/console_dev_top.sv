// console_dev_top.sv — the GBC console on the Tang Primer 25K + Dock, played
// from a PC over the Dock's USB-C serial port (rtl/gbc/gbc_dev.sv,
// tools/gbc_dev.py). Pins: console_dev.cst. A PLLA makes 36 MHz (50 x 18 /
// 25); the design is held in reset until it locks and while S2 is pressed.
// GBC_DEV_BAUD_DIV: clocks per bit (18: 2 Mbaud, 12: 3, 9: 4, 6: 6 Mbaud).
`ifndef GBC_DEV_BAUD_DIV
`define GBC_DEV_BAUD_DIV 18
`endif
`default_nettype none
module console_dev_top (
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
  inout  wire [15:0] sdram_dq
);
  wire clk, lock;
  /* verilator lint_off PINCONNECTEMPTY */
  PLLA #(.FCLKIN("50"), .IDIV_SEL(1), .FBDIV_SEL(1), .MDIV_SEL(18), .ODIV0_SEL(25),
         .CLKOUT0_EN("TRUE")) PLL(
    .CLKIN(clk_50), .CLKFB(1'b0), .RESET(1'b0), .PLLPWD(1'b0), .RESET_I(1'b0), .RESET_O(1'b0),
    .PSSEL(3'd0), .PSDIR(1'b0), .PSPULSE(1'b0), .SSCPOL(1'b0), .SSCON(1'b0), .SSCMDSEL(7'd0),
    .SSCMDSEL_FRAC(3'd0), .MDCLK(1'b0), .MDOPC(2'd0), .MDAINC(1'b0), .MDWDI(8'd0), .MDRDO(),
    .LOCK(lock), .CLKOUT0(clk), .CLKOUT1(), .CLKOUT2(), .CLKOUT3(), .CLKOUT4(), .CLKOUT5(),
    .CLKOUT6(), .CLKFBOUT());
  /* verilator lint_on PINCONNECTEMPTY */

  reg [6:0] por = 7'd0;
  reg [1:0] bs = 2'b00;
  always @(posedge clk) begin
    bs  <= {bs[0], !reset_btn && lock};
    por <= !bs[1] ? 7'd0 : (por[6] ? por : por + 7'd1);
  end
  wire rst = !por[6];

  // SDRAM clock = inverted clk through an output DDR register
  ODDR SDCLK(.Q0(sdram_clk), .Q1(), .D0(1'b0), .D1(1'b1), .TX(1'b0), .CLK(clk));
  wire [15:0] dq_o;
  wire        dq_oe;
  assign sdram_dq = dq_oe ? dq_o : 16'hzzzz;

`ifndef GBC_SD_RD_EXTRA
`define GBC_SD_RD_EXTRA 0
`endif
  gbc_dev #(.CLK_HZ(36_000_000), .BAUD_DIV(`GBC_DEV_BAUD_DIV), .SD_RD_EXTRA(`GBC_SD_RD_EXTRA)) DEV(
    .clk, .rst, .txd(uart_txd), .rxd(uart_rxd), .led,
    .sd_cs_n(sdram_cs_n), .sd_ras_n(sdram_ras_n), .sd_cas_n(sdram_cas_n), .sd_we_n(sdram_we_n),
    .sd_ba(sdram_ba), .sd_a(sdram_a), .sd_dqm(sdram_dqm), .sd_dq_o(dq_o), .sd_dq_oe(dq_oe),
    .sd_dq_i(sdram_dq));
endmodule
`default_nettype wire
