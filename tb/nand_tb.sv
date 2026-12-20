// nand_tb.sv — nand_ctrl against spinand_model through Wishbone: pins high-Z
// until BUS_EN, reset, ID, unprotect, ECC and buffer mode, factory bad-block
// mark (in the pair's second chip block), erase, whole logical page (two
// chip pages) program and read back on one line and on four, ECC status,
// program into a locked block (FAIL), the interrupt, SCK dividers and late
// sampling. Prints "NAND PASS ..." or "NAND FAIL ...".
`default_nettype none
/* verilator lint_off BLKSEQ */
module nand_tb;
  logic clk = 1'b0, rst = 1'b1;
  always #1 clk = ~clk;

  logic        stb = 0, we = 0, ack, irq;
  logic [31:0] adr = 0, dat_w = 0, dat_r;
  logic [3:0]  sel = 4'hF;
  logic        sck, cs_n, ctl_oe;
  logic [3:0]  io_o, io_oe, m_o, m_oe, io;
  int          m_err, n_rd, n_pg, n_er;
  always_comb for (int i = 0; i < 4; i++)
    io[i] = io_oe[i] ? io_o[i] : m_oe[i] ? m_o[i] : 1'b1;   // pull-ups

  nand_ctrl #(.CLK_HZ(75_000_000)) DUT(.clk(clk), .rst(rst), .stb(stb), .we(we), .adr(adr),
    .dat_w(dat_w), .sel(sel), .ack(ack), .dat_r(dat_r), .irq(irq),
    .nand_sck(sck), .nand_cs_n(cs_n), .nand_ctl_oe(ctl_oe), .nand_io_o(io_o),
    .nand_io_oe(io_oe), .nand_io_i(io));
  // the NAND sees SCK and CS# only while the controller drives them
  logic m_sck, m_cs;
  assign m_sck = ctl_oe ? sck : 1'b0;
  assign m_cs  = ctl_oe ? cs_n : 1'b1;
  spinand_model NAND(.clk(clk), .sck(m_sck), .cs_n(m_cs), .io_i(io), .host_oe(io_oe),
    .io_o(m_o), .io_oe(m_oe), .errors(m_err), .n_read(n_rd), .n_prog(n_pg), .n_erase(n_er));

  int fails = 0;
  task automatic check(input bit ok, input string what);
    if (!ok) begin fails++; if (fails < 10) $display("NAND FAIL %s", what); end
  endtask

  localparam logic [31:0] R = 32'h1000_3000, BUF = 32'h1000_8000;
  task automatic wr(input logic [31:0] a, input logic [31:0] d);
    @(posedge clk); #0.1 stb = 1; we = 1; adr = a; dat_w = d;
    do @(negedge clk); while (!ack);
    @(posedge clk); #0.1 stb = 0; we = 0;
  endtask
  task automatic rd(input logic [31:0] a, output logic [31:0] d);
    @(posedge clk); #0.1 stb = 1; we = 0; adr = a;
    do @(negedge clk); while (!ack);
    d = dat_r;
    @(posedge clk); #0.1 stb = 0;
  endtask
  // run a command, wait for DONE, return STATUS
  task automatic op(input int c, output logic [31:0] st);
    logic [31:0] s;
    wr(R + 32'h08, c);
    do rd(R + 32'h04, s); while (s[0] || !s[1]);
    st = s;
    wr(R + 32'h04, 32'h0E);              // clear DONE, FAIL, TIMEOUT
  endtask
  task automatic feat_set(input logic [7:0] a, input logic [7:0] v);
    logic [31:0] st;
    wr(R + 32'h10, {16'h0, v, a}); op(6, st);
  endtask
  task automatic feat_get(input logic [7:0] a, output logic [7:0] v);
    logic [31:0] st, f;
    wr(R + 32'h10, {24'h0, a}); op(5, st); rd(R + 32'h10, f); v = f[23:16];
  endtask
  function automatic logic [31:0] pat(input int row, input int w);
    pat = {row[7:0], 8'(w >> 8), 8'(w), 8'(row * 7 + w * 13)};
  endfunction
  // fill the page buffer: data words 0..1023 at NAND_BUF, spare 0..63 at +0x100
  task automatic fill(input int row);
    for (int w = 0; w < 1024; w++) wr(BUF + 4 * w, pat(row, w));
    for (int w = 0; w < 64; w++) wr(R + 32'h100 + 4 * w, pat(row, 1024 + w));
  endtask
  task automatic verify(input int row, input string how);
    logic [31:0] d;
    int bad = 0;
    for (int w = 0; w < 1024; w++) begin rd(BUF + 4 * w, d); if (d != pat(row, w)) bad++; end
    for (int w = 0; w < 64; w++) begin rd(R + 32'h100 + 4 * w, d); if (d != pat(row, 1024 + w)) bad++; end
    check(bad == 0, $sformatf("%s: %0d of 1088 words differ", how, bad));
  endtask

  initial begin
    logic [31:0] st, d;
    logic [7:0]  v;
    repeat (4) @(posedge clk);
    rst = 0;
    // 1. high-Z until BUS_EN; a command then fails at once
    wr(R + 32'h08, 32'd4);
    rd(R + 32'h04, st);
    check(st[1] && st[2] && !ctl_oe && io_oe == 4'b0, "command without BUS_EN");
    wr(R + 32'h04, 32'h0E);
    // 2. bus on, SCK = sys / 2; reset, ID
    wr(R, 32'h0000_0001);
    op(7, st); check(!st[2], "reset");
    op(4, st); rd(R + 32'h14, d); check(d[15:0] == 16'hAAEF, $sformatf("ID %h", d[15:0]));
    // 3. the array starts protected; unprotect; ECC on, buffer read mode
    feat_get(8'hA0, v); check(v == 8'h7C, $sformatf("protection after power-up %h", v));
    feat_set(8'hA0, 8'h00); feat_get(8'hA0, v); check(v == 8'h00, "unprotect");
    feat_set(8'hB0, 8'h18); feat_get(8'hB0, v); check(v == 8'h18, "ECC-E and BUF");
    // 4. factory bad-block mark (+bad=5: chip block 11, the second half of
    // logical block 5): spare byte 128 of logical page 0; byte 0 is block 10's
    wr(R + 32'h0C, 5 * 64); op(1, st); rd(R + 32'h100, d);
    check(d[7:0] == 8'hFF, "chip block 10 good");
    rd(R + 32'h180, d);
    check(d[7:0] == 8'h00, "bad-block mark of chip block 11");
    wr(R + 32'h0C, 6 * 64); op(1, st); rd(R + 32'h100, d); rd(R + 32'h180, v);
    check(d[7:0] == 8'hFF && v == 8'hFF, "logical block 6 good");
    // 5. erase, program on one line, read back on four
    wr(R + 32'h0C, 7 * 64 + 3); op(3, st); check(!st[2], "erase");
    fill(7 * 64 + 3); op(2, st); check(!st[2], "program x1");
    for (int w = 0; w < 1024; w++) wr(BUF + 4 * w, 32'h0);      // clear the buffer
    wr(R, 32'h0000_0003); op(1, st); verify(7 * 64 + 3, "x1 program, x4 read");
    check(st[7:4] == 4'd1, $sformatf("ECCS %h on the page whose second half is +ecc_row", st[7:4]));
    // 6. program on four lines, read back on one, with SCK = sys / 4
    wr(R + 32'h0C, 7 * 64 + 4); fill(7 * 64 + 4); op(2, st); check(!st[2], "program x4");
    wr(R, 32'h0000_0101); op(1, st); verify(7 * 64 + 4, "x4 program, x1 read, DIV 1");
    check(st[7:4] == 4'd0, $sformatf("ECCS %h on an unmarked page", st[7:4]));
    // 7. late sampling, SCK = sys / 8, four lines (logical page 451's second
    // half, chip page 963, is +ecc_row: ECCS 1)
    wr(R, 32'h0000_030B); wr(R + 32'h0C, 7 * 64 + 3); op(1, st);
    verify(7 * 64 + 3, "late sampling, DIV 3");
    // 9. protected again: program fails, P-FAIL in the status byte
    wr(R, 32'h0000_0003);
    feat_set(8'hA0, 8'h7C);
    wr(R + 32'h0C, 7 * 64 + 9); op(2, st);
    check(st[2] && st[11], "program into a locked block fails");
    // 10. the interrupt
    wr(R, 32'h0000_0007); wr(R + 32'h08, 32'd4);
    do @(posedge clk); while (!irq);
    wr(R + 32'h04, 32'h02); @(posedge clk); @(posedge clk);
    check(!irq, "interrupt clears with DONE");
    repeat (50) @(posedge clk);
    if (fails == 0 && m_err == 0)
      $display("NAND PASS: model saw %0d page reads, %0d programs, %0d erases, 0 protocol errors",
               n_rd, n_pg, n_er);
    else $display("NAND FAIL: %0d checks failed, %0d protocol errors in the model", fails, m_err);
    $finish;
  end
  initial begin #20_000_000; $display("NAND FAIL timeout"); $finish; end
endmodule
`default_nettype wire
