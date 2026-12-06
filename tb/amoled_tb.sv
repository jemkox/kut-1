// amoled_tb.sv — the ESP32's Lite-mode panel driver (esp32/w1esp/w1_amoled.c,
// through tb/amoled_drv.c) against the CO5300 model as the real module
// (+panel_real: QSPI mode, RGB565, TEON, even windows, column offset 6):
// its quad-data transactions replayed on SCLK / CS# / D[3:0], two nibbles a
// byte, high first. Prints the model's counts and dumps the frame for
// tools/amoled_check.py.  `make amoled_test`
`default_nettype none
/* verilator lint_off BLKSEQ */
module amoled_tb;
  import "DPI-C" function void amoled_tb_init();
  import "DPI-C" function int  amoled_tb_byte(output int last);
  import "DPI-C" function int  amoled_tb_refused();

  logic clk = 1'b0;
  always #1 clk = ~clk;
  logic sclk = 1'b0, cs_n = 1'b1;
  logic [3:0] d = 4'h0;
  /* verilator lint_off UNUSEDSIGNAL */
  logic te;
  /* verilator lint_on UNUSEDSIGNAL */
  int frames, errors, cmds;
  co5300_model #(.TE_PERIOD(100000), .TE_WIDTH(16)) PANEL(.clk(clk), .sclk(sclk), .cs_n(cs_n),
    .d(d), .te(te), .frames(frames), .errors(errors), .cmds(cmds));

  initial begin
    int b, last;
    string f;
    amoled_tb_init();
    repeat (10) @(posedge clk);
    forever begin
      b = amoled_tb_byte(last);
      if (b < 0) break;
      if (cs_n) begin cs_n = 1'b0; @(posedge clk); end
      for (int k = 1; k >= 0; k--) begin
        d = 4'((b >> (4 * k)) & 15);
        @(posedge clk); sclk = 1'b1;
        @(posedge clk); sclk = 1'b0;
      end
      if (last != 0) begin @(posedge clk); cs_n = 1'b1; repeat (4) @(posedge clk); end
    end
    repeat (10) @(posedge clk);
    $display("#AMOLED frames=%0d commands=%0d errors=%0d", frames, cmds, errors);
    if ($value$plusargs("dump=%s", f)) PANEL.dump(f);
    if (errors == 0 && frames == 2 && amoled_tb_refused() != 0) $display("TEST PASSED");
    else $display("TEST FAILED");
    $finish;
  end
endmodule
