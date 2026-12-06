// psram_timing_top.sv — timing check of psram_ctrl alone on the GW5A-25
// (make psram_timing): a PLLA makes 75 MHz and the same clock 90 degrees
// later (VCO 900 MHz: output 1 starts 3 of the 12 VCO periods late), the
// pins go through IOBUFs so the ODDRs pack into the I/O logic, and an LFSR
// sends pseudo-random reads, bursts and writes; the read data is folded onto
// one pin so nothing is optimised away.
`default_nettype none
module psram_timing_top (
  input  wire       clk_50,
  input  wire       rst_btn,             // Dock button S2, high while pressed
  output wire       ps_ce_n, ps_ck,
  inout  wire [7:0] ps_dq,
  inout  wire       ps_dqs,
  output reg        led
);
  wire clk, clk90, lock;
  /* verilator lint_off PINCONNECTEMPTY */
  PLLA #(.FCLKIN("50"), .IDIV_SEL(1), .FBDIV_SEL(1), .MDIV_SEL(18), .ODIV0_SEL(12),
         .ODIV1_SEL(12), .CLKOUT0_EN("TRUE"), .CLKOUT1_EN("TRUE"), .CLKOUT1_PE_COARSE(3)) PLL(
    .CLKIN(clk_50), .CLKFB(1'b0), .RESET(1'b0), .PLLPWD(1'b0), .RESET_I(1'b0), .RESET_O(1'b0),
    .PSSEL(3'd0), .PSDIR(1'b0), .PSPULSE(1'b0), .SSCPOL(1'b0), .SSCON(1'b0), .SSCMDSEL(7'd0),
    .SSCMDSEL_FRAC(3'd0), .MDCLK(1'b0), .MDOPC(2'd0), .MDAINC(1'b0), .MDWDI(8'd0), .MDRDO(),
    .LOCK(lock), .CLKOUT0(clk), .CLKOUT1(clk90), .CLKOUT2(), .CLKOUT3(), .CLKOUT4(), .CLKOUT5(),
    .CLKOUT6(), .CLKFBOUT());
  /* verilator lint_on PINCONNECTEMPTY */

  reg  [2:0]  rs = 3'b000;
  wire        rst = !rs[2];
  always @(posedge clk) rs <= (!rst_btn && lock) ? {rs[1:0], 1'b1} : 3'b000;

  reg  [31:0] lfsr = 32'h1;
  reg         stb = 1'b0, we = 1'b0;
  reg  [31:0] adr = 0, dat_w = 0;
  reg  [3:0]  sel = 0;
  reg  [2:0]  cti = 0;
  wire        ack, err, ready;
  wire [31:0] dat_r;
  wire [1:0]  cal_ok;
  wire [7:0]  dq_o, dq_oen, dq_i;
  wire        dqs_o, dqs_oen, dqs_i;
  genvar i;
  generate for (i = 0; i < 8; i = i + 1) begin : g_io
    IOBUF B(.I(dq_o[i]), .OEN(dq_oen[i]), .IO(ps_dq[i]), .O(dq_i[i]));
  end endgenerate
  IOBUF BS(.I(dqs_o), .OEN(dqs_oen), .IO(ps_dqs), .O(dqs_i));

  psram_ctrl #(.CLK_HZ(75_000_000)) RAM(
    .clk(clk), .clk90(clk90), .rst(rst), .stb(stb), .we(we), .adr(adr), .dat_w(dat_w), .sel(sel),
    .cti(cti), .ack(ack), .err(err), .dat_r(dat_r), .ready(ready), .cal_ok(cal_ok),
    .ps_ce_n(ps_ce_n), .ps_ck(ps_ck), .ps_dq_o(dq_o), .ps_dq_oen(dq_oen), .ps_dq_i(dq_i),
    .ps_dqs_o(dqs_o), .ps_dqs_oen(dqs_oen), .ps_dqs_i(dqs_i));

  always @(posedge clk) begin
    lfsr <= {lfsr[30:0], lfsr[31] ^ lfsr[21] ^ lfsr[1] ^ lfsr[0]};
    if (ack || err) led <= led ^ (^dat_r) ^ (^cal_ok);
    if (rst || !ready) begin
      stb <= 1'b0;
    end else if (!stb) begin
      stb <= lfsr[0]; we <= lfsr[1]; adr <= {5'b0, lfsr[26:2], 2'b00};
      dat_w <= lfsr; sel <= lfsr[7:4]; cti <= lfsr[2] ? 3'b010 : 3'b000;
    end else if (ack || err) begin
      if (cti == 3'b010 && !we && lfsr[3]) adr <= adr + 4;
      else begin stb <= 1'b0; cti <= 3'b000; end
    end
  end
endmodule
`default_nettype wire
