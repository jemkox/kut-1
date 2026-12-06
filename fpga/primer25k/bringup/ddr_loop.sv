// ddr_loop.sv — bring-up step 7: the watch PSRAM's DDR pins on real silicon.
// Runs rtl/soc/psram_phy.sv, the PHY of the watch's RAM, against two jumper
// wires on the Dock's PMOD header J4:
//   pin 1 (G11, DDR data out) -> pin 2 (D11, data in, sampled like DQ)
//   pin 3 (B11, CK out)       -> pin 4 (C11, sampled like DQS)
// The data pin sends a pseudo-random bit stream, two bits a cycle through
// the ODDR; CK is the 90-degree PLL clock through its ODDR. For each sample
// pair the PHY offers ((0, 180) and (90, 270) degrees) the design looks for
// the delay, in half cycles, at which the bits read back match the bits
// sent with no errors over 2^20 cycles. Once a second it prints:
//   DDR p0 D=05 err=00000 hits=1 ck=00/FF  p1 D=06 err=00000 hits=1 ck=7F/80  PASS
// D: the delay found; err: errors at that delay; hits: delays with no error
// (1 is right: exactly one); ck: how often each of the cycle's two samples
// saw CK high (FF = always, 00 = never, in between = on an edge).
// PASS needs a clean delay in at least one sample pair, which is what the
// PSRAM calibration needs. READY blinks while it passes, DONE while not.
`default_nettype none
module ddr_loop (
  input  wire clk_50,
  input  wire btn,
  input  wire uart_rxd,
  output wire uart_txd,
  output wire led_ready,
  output wire led_done,
  inout  wire lp_dq_out,             // through an IOBUF, so the ODDR packs into the I/O logic
  input  wire lp_dq_in,
  output wire lp_ck_out,
  input  wire lp_ck_in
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
  /* verilator lint_off UNUSEDSIGNAL */
  wire unused = uart_rxd ^ btn;
  /* verilator lint_on UNUSEDSIGNAL */

  wire dq_o, dq_oen, dq_i;
  IOBUF DQB(.I(dq_o), .OEN(dq_oen), .IO(lp_dq_out), .O(dq_i));
  ddr_loop_core #(.WIN_LOG2(20), .UART_DIV(651)) CORE(
    .clk(clk), .clk90(clk90), .run(lock), .dq_o(dq_o), .dq_oen(dq_oen), .dq_i(lp_dq_in),
    .ck_o(lp_ck_out), .ck_i(lp_ck_in), .txd(uart_txd), .led_pass(led_ready), .led_fail(led_done));
  /* verilator lint_off UNUSEDSIGNAL */
  wire unused_i = dq_i;
  /* verilator lint_on UNUSEDSIGNAL */
endmodule

// the test itself, clocked by clk / clk90 (separate so it can be simulated
// without the PLL)
module ddr_loop_core #(
  parameter int WIN_LOG2 = 20,           // cycles per measurement: 2^WIN_LOG2
  parameter int UART_DIV = 651,          // 75 MHz / 115200
  parameter int REPORT   = 75_000_000    // cycles between report lines
) (
  input  wire clk,
  input  wire clk90,
  input  wire run,
  output wire dq_o,
  output wire dq_oen,
  input  wire dq_i,
  output wire ck_o,
  input  wire ck_i,
  output wire txd,
  output reg  led_pass,
  output reg  led_fail
);
  localparam int ND = 30;                // delays searched, in half cycles

  // PRBS7, two bits a cycle (first, second)
  reg  [6:0] lfsr = 7'h5A;
  wire       b0 = lfsr[6] ^ lfsr[5];
  wire       b1 = lfsr[5] ^ lfsr[4];
  always @(posedge clk) lfsr <= {lfsr[4:0], b0, b1};

  reg        phase = 1'b0;
  wire [7:0] rq0, rq1;
  wire       rs0, rs1;
  /* verilator lint_off PINCONNECTEMPTY */
  wire [7:0] dq_oen8;
  wire [7:0] dq_o8;
  wire       dqs_o, dqs_oen, ce_n;
  psram_phy PHY(.clk(clk), .clk90(clk90), .ce_n(1'b0), .ck_en(1'b1),
    .dq0({7'd0, b0}), .dq1({7'd0, b1}), .dq_oe(1'b1), .dqs0(1'b0), .dqs1(1'b0), .dqs_oe(1'b0),
    .phase(phase), .rq0(rq0), .rq1(rq1), .rs0(rs0), .rs1(rs1),
    .ps_ce_n(ce_n), .ps_ck(ck_o), .ps_dq_o(dq_o8), .ps_dq_oen(dq_oen8), .ps_dq_i({7'd0, dq_i}),
    .ps_dqs_o(dqs_o), .ps_dqs_oen(dqs_oen), .ps_dqs_i(ck_i));
  /* verilator lint_on PINCONNECTEMPTY */
  assign dq_o   = dq_o8[0];
  assign dq_oen = dq_oen8[0];
  /* verilator lint_off UNUSEDSIGNAL */
  wire unused = ^dq_o8[7:1] ^ ^dq_oen8[7:1] ^ dqs_o ^ dqs_oen ^ ce_n ^ ^rq0[7:1] ^ ^rq1[7:1];
  /* verilator lint_on UNUSEDSIGNAL */

  // bits sent, newest first: h[0] = this cycle's second bit, h[1] its first
  reg [ND+1:0] h = '0;
  always @(posedge clk) h <= {h[ND-1:0], b0, b1};

  // per delay d: the cycle's samples (rq0 earlier, rq1 later) against the
  // bits sent d and d + 1 half cycles before
  reg  [19:0] err [ND];
  reg  [WIN_LOG2-1:0] n = '0;
  reg  [WIN_LOG2-1:0] ck1a = '0, ck1b = '0;       // CK seen high, per sample
  reg  [4:0]  settle = 5'd0;
  // results, per phase: delay, its errors, how many clean delays, CK duty
  reg  [4:0]  r_d   [2];
  reg  [19:0] r_err [2];
  reg  [4:0]  r_hit [2];
  reg  [7:0]  r_cka [2], r_ckb [2];
  reg         r_new = 1'b0;

  // after each window the counters are scanned one a cycle (no long
  // comparison chain): the delay with the fewest errors, and how many
  // delays had none
  reg         scan = 1'b0;
  reg  [4:0]  si = '0, best_d = '0, hits = '0;
  reg  [19:0] best_e = '0;

  always @(posedge clk) begin
    r_new <= 1'b0;
    if (!run) begin
      n <= '0; settle <= 5'd0; scan <= 1'b0;
      for (int d = 0; d < ND; d++) err[d] <= '0;
    end else if (scan) begin
      if (err[si] < best_e) begin best_e <= err[si]; best_d <= si; end
      if (err[si] == 20'd0) hits <= hits + 5'd1;
      if (si == 5'(ND - 1)) begin
        scan <= 1'b0;
        r_d[phase] <= (err[si] < best_e) ? si : best_d;
        r_err[phase] <= (err[si] < best_e) ? err[si] : best_e;
        r_hit[phase] <= hits + 5'(err[si] == 20'd0);
        r_cka[phase] <= ck1a[WIN_LOG2-1 -: 8]; r_ckb[phase] <= ck1b[WIN_LOG2-1 -: 8];
        phase <= !phase; settle <= 5'd0;
        if (phase) r_new <= 1'b1;
      end else si <= si + 5'd1;
    end else if (settle != 5'd31) begin
      settle <= settle + 5'd1;           // let the pipeline fill after a switch
      for (int d = 0; d < ND; d++) err[d] <= '0;
      n <= '0; ck1a <= '0; ck1b <= '0;
    end else begin
      for (int d = 0; d < ND; d++)
        if ((rq1[0] != h[d] || rq0[0] != h[d+1]) && err[d] != 20'hFFFFF) err[d] <= err[d] + 20'd1;
      if (rs0 && ck1a != '1) ck1a <= ck1a + 1'b1;   // saturate: FF = always
      if (rs1 && ck1b != '1) ck1b <= ck1b + 1'b1;
      n <= n + 1'b1;
      if (n == '1) begin                 // window over: scan the counters
        scan <= 1'b1; si <= '0; best_d <= '0; best_e <= 20'hFFFFF; hits <= '0;
      end
    end
  end

  wire pass0 = r_err[0] == 20'd0 && r_hit[0] == 5'd1;
  wire pass1 = r_err[1] == 20'd0 && r_hit[1] == 5'd1;
  wire pass  = pass0 || pass1;
  reg [25:0] blink = '0;
  always @(posedge clk) begin
    blink <= blink + 1'b1;
    led_pass <= pass && blink[25];
    led_fail <= !pass && blink[25];
  end

  // ---- the report line, once both phases have a result ----
  function automatic [7:0] hex(input [3:0] x);
    hex = (x < 4'd10) ? 8'h30 + {4'd0, x} : 8'h37 + {4'd0, x};
  endfunction
  // one phase's field: "pN D=dd err=eeeee hits=h ck=aa/bb  " (36 characters)
  function automatic [7:0] fld(input [5:0] k, input p, input [4:0] d, input [19:0] e,
                               input [4:0] hh, input [7:0] ca, input [7:0] cb);
    case (k)
      0: fld = "p"; 1: fld = p ? "1" : "0"; 2: fld = " "; 3: fld = "D"; 4: fld = "=";
      5: fld = hex({3'd0, d[4]}); 6: fld = hex(d[3:0]); 7: fld = " ";
      8: fld = "e"; 9: fld = "r"; 10: fld = "r"; 11: fld = "=";
      12: fld = hex(e[19:16]); 13: fld = hex(e[15:12]); 14: fld = hex(e[11:8]);
      15: fld = hex(e[7:4]); 16: fld = hex(e[3:0]); 17: fld = " ";
      18: fld = "h"; 19: fld = "i"; 20: fld = "t"; 21: fld = "s"; 22: fld = "=";
      23: fld = (hh > 5'd9) ? "+" : hex(hh[3:0]); 24: fld = " ";
      25: fld = "c"; 26: fld = "k"; 27: fld = "=";
      28: fld = hex(ca[7:4]); 29: fld = hex(ca[3:0]); 30: fld = "/";
      31: fld = hex(cb[7:4]); 32: fld = hex(cb[3:0]); 33: fld = " "; 34: fld = " ";
      default: fld = " ";
    endcase
  endfunction
  // "DDR " + p0 field (35) + p1 field (35) + "PASS"/"FAIL" + CR LF = 4 + 70 + 6
  localparam int LEN = 80;
  function automatic [7:0] line_ch(input [6:0] i, input ps);
    if (i < 7'd4) line_ch = (i == 7'd2) ? "R" : (i == 7'd3) ? " " : "D";
    else if (i < 7'd39) line_ch = fld(6'(i - 7'd4), 1'b0, r_d[0], r_err[0], r_hit[0], r_cka[0], r_ckb[0]);
    else if (i < 7'd74) line_ch = fld(6'(i - 7'd39), 1'b1, r_d[1], r_err[1], r_hit[1], r_cka[1], r_ckb[1]);
    else case (i)
      7'd74: line_ch = ps ? "P" : "F"; 7'd75: line_ch = ps ? "A" : "A";
      7'd76: line_ch = ps ? "S" : "I"; 7'd77: line_ch = ps ? "S" : "L";
      7'd78: line_ch = 8'h0D; default: line_ch = 8'h0A;
    endcase
  endfunction
  wire       busy;
  reg        go = 1'b0;
  reg  [7:0] ch = 8'd0;
  reg  [6:0] i = 7'd0;
  reg        sending = 1'b0;
  reg  [26:0] sec = '0;
  reg        due = 1'b0;
  uart_tx #(.DIV(UART_DIV)) TX(.clk(clk), .go(go), .d(ch), .busy(busy), .txd(txd));
  always @(posedge clk) begin
    go <= 1'b0;
    sec <= (sec == 27'(REPORT - 1)) ? '0 : sec + 1'b1;
    if (sec == '0) due <= 1'b1;
    if (due && r_new && !sending) begin sending <= 1'b1; i <= '0; due <= 1'b0; end
    if (sending && !busy && !go) begin
      ch <= line_ch(i, pass);
      go <= 1'b1;
      if (i == 7'(LEN - 1)) sending <= 1'b0; else i <= i + 1'b1;
    end
  end
endmodule
`default_nettype wire
