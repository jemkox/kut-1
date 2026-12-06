// psram_tb.sv — psram_ctrl against aps_psram_model through a Wishbone
// master: random word writes with byte masks, classic reads, 8-word bursts
// (some ended early, some across a 2 KB page), addresses past 64 MB (ERR),
// all checked against a shadow copy. The system clock period is 2 time units
// (one CK period: a byte is 1 unit); +t_out= sets the PSRAM's CK-to-data
// delay (board included), +t_settle= how long each byte is unusable, and
// +push_every= how often a refresh doubles the read latency.
// Prints "PSRAM PASS ..." / "PSRAM FAIL ...".
`default_nettype none
/* verilator lint_off BLKSEQ */
module psram_tb;
  logic clk = 1'b0, rst = 1'b1;
  always #1 clk = ~clk;
  logic clk90;
  assign #0.5 clk90 = clk;                  // the PLL's 90-degree output

  logic        stb = 0, we = 0, ack, err, ready;
  logic [31:0] adr = 0, dat_w = 0, dat_r;
  logic [3:0]  sel = 0;
  logic [2:0]  cti = 0;
  logic [1:0]  cal_ok;
  logic        ce_n, ck, dqs_oen, m_dq_oe, m_dqs_oe, m_dqs, dqs_o;
  logic [7:0]  dq_o, dq_oen, m_dq;
  logic        dq_oe, dqs_oe;
  assign dq_oe  = !dq_oen[0];
  assign dqs_oe = !dqs_oen;
  int          m_err, m_rd, m_wr, m_push;
  wire  [7:0]  dq  = dq_oe ? dq_o : m_dq_oe ? m_dq : 8'h00;
  wire         dqs = dqs_oe ? dqs_o : m_dqs_oe ? m_dqs : 1'b0;

  psram_ctrl #(.CLK_HZ(75_000_000), .INIT_US(2)) DUT(
    .clk(clk), .clk90(clk90), .rst(rst), .stb(stb), .we(we), .adr(adr), .dat_w(dat_w), .sel(sel), .cti(cti),
    .ack(ack), .err(err), .dat_r(dat_r), .ready(ready), .cal_ok(cal_ok),
    .ps_ce_n(ce_n), .ps_ck(ck), .ps_dq_o(dq_o), .ps_dq_oen(dq_oen), .ps_dq_i(dq),
    .ps_dqs_o(dqs_o), .ps_dqs_oen(dqs_oen), .ps_dqs_i(dqs));
  aps_psram_model #(.T_RST(40.0)) MEM(
    .ce_n(ce_n), .ck(ck), .dq_i(dq), .dq_host_oe(dq_oe), .dq_o(m_dq), .dq_oe(m_dq_oe),
    .dqs_i(dqs), .dqs_host_oe(dqs_oe), .dqs_o(m_dqs), .dqs_oe(m_dqs_oe),
    .errors(m_err), .reads(m_rd), .writes(m_wr), .pushouts(m_push));

  logic [31:0] shadow [int];
  int          fails = 0, nchk = 0;
  longint      cyc = 0;
  always @(posedge clk) cyc++;

  // the master samples ACK / ERR on the falling edge and changes its outputs
  // just after the rising edge that ends the acknowledged cycle
  task automatic wb_write(input logic [31:0] a, input logic [31:0] d, input logic [3:0] s);
    logic [31:0] old;
    if ($test$plusargs("v")) $display("%0d W %h %h %b", cyc, a, d, s);
    @(posedge clk); #0.1;
    stb = 1; we = 1; adr = a; dat_w = d; sel = s; cti = 3'b000;
    do @(negedge clk); while (!ack);
    @(posedge clk); #0.1;
    stb = 0; we = 0;
    old = shadow.exists(int'(a)) ? shadow[int'(a)] : 32'h0;
    for (int b = 0; b < 4; b++) if (s[b]) old[8 * b +: 8] = d[8 * b +: 8];
    shadow[int'(a)] = old;
  endtask

  // read n words from a (n > 1: a burst); stop early after `take` words
  task automatic wb_read(input logic [31:0] a, input int n, input int take);
    int got = 0;
    if ($test$plusargs("v")) $display("%0d R %h n=%0d take=%0d", cyc, a, n, take);
    @(posedge clk); #0.1;
    stb = 1; we = 0; adr = a; cti = n > 1 ? (take == 1 ? 3'b111 : 3'b010) : 3'b000;
    while (got < take) begin
      @(negedge clk);
      if (err) begin $display("PSRAM FAIL unexpected ERR at %h", adr); fails++; break; end
      if (ack) begin
        logic [31:0] want = shadow.exists(int'(adr)) ? shadow[int'(adr)] : 32'hXXXXXXXX;
        nchk++;
        if (dat_r !== want) begin
          if (fails < 8) $display("PSRAM FAIL read %h: got %h want %h", adr, dat_r, want);
          fails++;
        end
        got++;
        @(posedge clk); #0.1;
        adr = adr + 4;
        if (got == take - 1 && n > 1) cti = 3'b111;
      end
    end
    if (got == take) stb = 0;
    else begin @(posedge clk); #0.1; stb = 0; end
    cti = 3'b000;
  endtask

  initial begin
    int unsigned seed = 1;
    logic [31:0] base [8];
    repeat (4) @(posedge clk);
    rst = 0;
    while (!ready) @(posedge clk);
    $display("psram: ready after %0d cycles, calibration phase 0/180=%0d 90/270=%0d, using %s",
             cyc, cal_ok[0], cal_ok[1], DUT.phase ? "90/270" : "0/180");
    // a few regions: low, a page end, the top of 64 MB, the second die
    base = '{32'h0000_1000, 32'h0000_07E0, 32'h03FF_FF00, 32'h0200_0000,
             32'h0123_4560, 32'h0000_0800, 32'h02AB_CDE0, 32'h0001_0000};
    for (int r = 0; r < 8; r++)
      for (int i = 0; i < 24; i++)
        wb_write(base[r] + 4 * i, $urandom(seed + r * 100 + i), 4'hF);
    for (int i = 0; i < 200; i++) begin
      int r = $urandom_range(7, 0), w = $urandom_range(23, 0);
      case ($urandom_range(3, 0))
        0: wb_write(base[r] + 4 * w, $urandom, 4'($urandom_range(15, 1)));
        1: wb_read(base[r] + 4 * w, 1, 1);
        2: wb_read(base[r] + 4 * (w & ~7), 8, 8);
        default: wb_read(base[r] + 4 * (w & 15), 8, $urandom_range(8, 1));
      endcase
    end
    // a burst across the 2 KB page (0x7F8: 2 words in this page, 6 in the next)
    wb_read(32'h0000_07F8, 8, 8);
    // past 64 MB: ERR
    @(posedge clk); #0.1; stb = 1; we = 0; adr = 32'h0400_0000; cti = 3'b000;
    do @(negedge clk); while (!ack && !err);
    if (!err) begin $display("PSRAM FAIL no ERR above 64 MB"); fails++; end
    @(posedge clk); #0.1;
    stb = 0;
    repeat (20) @(posedge clk);
    if (fails == 0 && m_err == 0 && cal_ok != 2'b00)
      $display("PSRAM PASS %0d reads checked, model: %0d reads (%0d refresh pushouts), %0d writes, 0 protocol errors, %0d cycles",
               nchk, m_rd, m_push, m_wr, cyc);
    else
      $display("PSRAM FAIL %0d data errors, %0d protocol errors, calibration %b", fails, m_err, cal_ok);
    $finish;
  end
  initial begin
    #4_000_000;
    $display("PSRAM FAIL timeout");
    $finish;
  end
endmodule
`default_nettype wire
