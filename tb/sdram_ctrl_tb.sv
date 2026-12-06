// sdram_ctrl_tb.sv — sdram_ctrl against sdram_model (`make sdram_test`).
// Behaves like the SoC's masters (address advances on ACK, CTI 111 once the
// second-to-last beat is acknowledged): random single writes with byte masks,
// single reads, 8-word line bursts, and 1..8-word bursts from any word address
// (some crossing a 1 KB row). Every read is checked against a reference copy;
// the run is long enough to need hundreds of refreshes.
`default_nettype none
/* verilator lint_off BLKSEQ */
/* verilator lint_off INITIALDLY */
module sdram_ctrl_tb;
  logic clk = 1'b0, rst = 1'b1;
  always #1 clk <= ~clk;

  logic        stb = 1'b0, we = 1'b0, ack, rdy;
  logic [31:0] adr = 32'h0, dat_w = 32'h0, dat_r;
  logic [3:0]  sel = 4'h0;
  logic [2:0]  cti = 3'b000;
  logic        cke, cs_n, ras_n, cas_n, we_n, dq_oe;
  logic [1:0]  ba, dqm;
  logic [12:0] a;
  logic [15:0] dq_o, dq_i;
  int          errors, refreshes;

  sdram_ctrl #(.CLK_HZ(75_000_000), .CL(2), .INIT_US(2)) DUT(
    .clk(clk), .rst(rst), .stb(stb), .we(we), .adr(adr), .dat_w(dat_w), .sel(sel), .cti(cti),
    .ack(ack), .dat_r(dat_r), .ready(rdy),
    .sd_cke(cke), .sd_cs_n(cs_n), .sd_ras_n(ras_n), .sd_cas_n(cas_n), .sd_we_n(we_n),
    .sd_ba(ba), .sd_a(a), .sd_dqm(dqm), .sd_dq_o(dq_o), .sd_dq_oe(dq_oe), .sd_dq_i(dq_i));
  sdram_model M(.clk(clk), .cke(cke), .cs_n(cs_n), .ras_n(ras_n), .cas_n(cas_n), .we_n(we_n),
    .ba(ba), .a(a), .dqm(dqm), .dq_i(dq_o), .dq_oe(dq_oe), .dq_o(dq_i),
    .errors(errors), .refreshes(refreshes));

  // reference: a 64 KB window at the start and one across a row boundary
  localparam int WIN = 16384;               // words
  logic [31:0] ref_m [0:WIN-1];
  int bad = 0, nwr = 0, nrd = 0, nbu = 0;

  function automatic logic [31:0] waddr(int w);  // word index -> byte address
    return 32'(w) << 2;
  endfunction

  task automatic wr(int w, logic [31:0] d, logic [3:0] s);
    @(posedge clk); stb <= 1; we <= 1; adr <= waddr(w); dat_w <= d; sel <= s; cti <= 3'b000;
    do @(posedge clk); while (!ack);
    stb <= 0; we <= 0;
    for (int b = 0; b < 4; b++) if (s[b]) ref_m[w][8*b +: 8] = d[8*b +: 8];
    nwr++;
  endtask

  // n-beat read; n == 1 classic
  task automatic rd(int w, int n);
    int got = 0;
    @(posedge clk); stb <= 1; we <= 0; adr <= waddr(w); sel <= 4'hF;
    cti <= (n == 1) ? 3'b000 : 3'b010;
    while (got < n) begin
      @(posedge clk);
      if (ack) begin
        if (dat_r !== ref_m[w + got]) begin
          bad++;
          if (bad < 10) $display("MISMATCH word %0d: got %08x want %08x (burst %0d)", w + got, dat_r, ref_m[w + got], n);
        end
        got++;
        if (got == n) begin stb <= 0; cti <= 3'b000; end
        else begin
          adr <= adr + 32'd4;
          if (got == n - 1 && n > 1) cti <= 3'b111;
        end
      end
    end
    nrd += n; if (n > 1) nbu++;
  endtask

  initial begin
    repeat (4) @(posedge clk); rst = 0;
    while (!rdy) @(posedge clk);
    // fill the window with known data through the controller
    for (int w = 0; w < 512; w++) wr(w, 32'hA000_0000 ^ (w * 32'h0101_0107), 4'hF);
    for (int w = 248; w < 264; w++) wr(w, 32'h5A5A_0000 + w, 4'hF);          // around word 256 = 1 KB row edge
    for (int i = 0; i < 6000; i++) begin
      int k = $urandom_range(0, 9);
      int w = $urandom_range(0, 511 - 8);
      if (k < 3) wr(w, $urandom, 4'($urandom_range(1, 15)));
      else if (k < 5) rd(w, 1);
      else if (k < 7) rd(w & ~7, 8);                                          // cache line
      else if (k < 9) rd(w, $urandom_range(1, 8));                            // DMA-like
      else begin                                                              // idle: refreshes
        repeat ($urandom_range(0, 40)) @(posedge clk);
      end
      if (i % 500 == 0) rd(252, 8);                                           // crosses the row edge
    end
    repeat (50) @(posedge clk);
    $display("#SDRAM writes=%0d reads=%0d bursts=%0d mismatches=%0d model_errors=%0d refreshes=%0d",
             nwr, nrd, nbu, bad, errors, refreshes);
    if (bad == 0 && errors == 0 && refreshes > 50) $display("TEST PASSED");
    else $display("TEST FAILED");
    $finish;
  end
endmodule
/* verilator lint_on INITIALDLY */
/* verilator lint_on BLKSEQ */
`default_nettype wire
