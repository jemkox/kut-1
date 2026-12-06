// pll_check.sv — bring-up step 3: the PLL makes 75 MHz.
// A PLLA turns the 50 MHz oscillator into the SoC clock. Once a second
// (timed by the 50 MHz clock) it prints how many 75 MHz cycles happened,
// in hex: 047868C0 is exactly 75 000 000. READY blinks at 1 Hz from the
// 75 MHz clock and DONE at 1 Hz from 50 MHz: they stay in step if the PLL
// is right. Divider settings: VCO = 50 x 18 = 900 MHz, / 12 = 75 MHz.
`default_nettype none
module pll_check (
  input  wire clk_50,
  input  wire btn,
  input  wire uart_rxd,
  output wire uart_txd,
  output wire led_ready,
  output wire led_done
);
  wire clk75, lock;
  /* verilator lint_off PINCONNECTEMPTY */
  PLLA #(.FCLKIN("50"), .IDIV_SEL(1), .FBDIV_SEL(1), .MDIV_SEL(18), .ODIV0_SEL(12),
         .CLKOUT0_EN("TRUE")) PLL(
    .CLKIN(clk_50), .CLKFB(1'b0), .RESET(1'b0), .PLLPWD(1'b0), .RESET_I(1'b0), .RESET_O(1'b0),
    .PSSEL(3'd0), .PSDIR(1'b0), .PSPULSE(1'b0), .SSCPOL(1'b0), .SSCON(1'b0), .SSCMDSEL(7'd0),
    .SSCMDSEL_FRAC(3'd0), .MDCLK(1'b0), .MDOPC(2'd0), .MDAINC(1'b0), .MDWDI(8'd0), .MDRDO(),
    .LOCK(lock), .CLKOUT0(clk75), .CLKOUT1(), .CLKOUT2(), .CLKOUT3(), .CLKOUT4(), .CLKOUT5(),
    .CLKOUT6(), .CLKFBOUT());
  /* verilator lint_on PINCONNECTEMPTY */

  // 75 MHz side: count cycles; on each toggle of `gate` keep the count and restart
  reg [31:0] n75 = 32'd0, snap = 32'd0;
  reg [2:0]  gs = 3'd0;
  reg [26:0] b75 = 27'd0;
  reg        gate = 1'b0;
  always @(posedge clk75) begin
    gs <= {gs[1:0], gate};
    b75 <= (b75 == 27'd74_999_999) ? 27'd0 : b75 + 27'd1;
    if (gs[2] != gs[1]) begin snap <= n75; n75 <= 32'd1; end
    else n75 <= n75 + 32'd1;
  end
  assign led_ready = b75 < 27'd37_500_000;

  // 50 MHz side: one-second gate, then print the count (stable by then)
  reg [25:0] sec = 26'd0;
  always @(posedge clk_50) begin
    sec <= (sec == 26'd49_999_999) ? 26'd0 : sec + 26'd1;
    if (sec == 26'd0) gate <= ~gate;
  end
  assign led_done = sec < 26'd25_000_000;

  localparam integer DIV = 434;
  wire busy;
  reg  go = 1'b0;
  reg  [7:0] d = 8'd0;
  uart_tx #(.DIV(DIV)) TX(.clk(clk_50), .go(go), .d(d), .busy(busy), .txd(uart_txd));
  /* verilator lint_off UNUSEDSIGNAL */
  wire unused = uart_rxd ^ btn;
  /* verilator lint_on UNUSEDSIGNAL */

  // "PLL 75 MHz: XXXXXXXX (want 047868C0) lock=L\r\n"
  reg [31:0] v = 32'd0;                               // snapshot copy (quasi-static)
  reg [5:0]  i = 6'd0;
  reg        line = 1'b0;
  function automatic [7:0] hex(input [3:0] h);
    hex = (h < 4'd10) ? 8'h30 + {4'd0, h} : 8'h37 + {4'd0, h};
  endfunction
  function automatic [7:0] ch(input [5:0] k, input [31:0] x, input l);
    case (k)
      0: ch = "P"; 1: ch = "L"; 2: ch = "L"; 3: ch = " "; 4: ch = "7"; 5: ch = "5"; 6: ch = " ";
      7: ch = "M"; 8: ch = "H"; 9: ch = "z"; 10: ch = ":"; 11: ch = " ";
      12: ch = hex(x[31:28]); 13: ch = hex(x[27:24]); 14: ch = hex(x[23:20]); 15: ch = hex(x[19:16]);
      16: ch = hex(x[15:12]); 17: ch = hex(x[11:8]);  18: ch = hex(x[7:4]);   19: ch = hex(x[3:0]);
      20: ch = " "; 21: ch = "("; 22: ch = "w"; 23: ch = "a"; 24: ch = "n"; 25: ch = "t"; 26: ch = " ";
      27: ch = "0"; 28: ch = "4"; 29: ch = "7"; 30: ch = "8"; 31: ch = "6"; 32: ch = "8"; 33: ch = "C";
      34: ch = "0"; 35: ch = ")"; 36: ch = " "; 37: ch = "l"; 38: ch = "o"; 39: ch = "c"; 40: ch = "k";
      41: ch = "="; 42: ch = l ? "1" : "0"; 43: ch = 8'h0D; 44: ch = 8'h0A;
      default: ch = " ";
    endcase
  endfunction
  reg l_q = 1'b0;
  always @(posedge clk_50) begin
    go <= 1'b0;
    l_q <= lock;
    if (sec == 26'd25_000_000 && !line) begin v <= snap; line <= 1'b1; i <= 6'd0; end
    if (line && !busy && !go) begin
      d <= ch(i, v, l_q); go <= 1'b1;
      if (i == 6'd44) line <= 1'b0; else i <= i + 6'd1;
    end
  end
endmodule
`default_nettype wire
