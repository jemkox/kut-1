// disp_dma_tb.sv — self-checking testbench for disp_dma: a Wishbone register
// driver, a memory slave with random wait states and ERR injection, and an
// SPI monitor that decodes what the panel receives. Tests a–h of the DMA spec.
// The full-frame test writes the received image as a PPM (+ppm=<path>).
/* verilator lint_off BLKSEQ */
/* verilator lint_off UNUSEDSIGNAL */
module disp_dma_tb;
  logic clk = 0, rst = 1;
  always #5 clk = ~clk;

  logic [7:0]  s_adr = 0;
  logic [31:0] s_dat_i = 0, s_dat_o;
  logic        s_we = 0, s_cyc = 0, s_stb = 0, s_ack;
  logic [31:0] m_adr, m_dat_i = 0;
  logic [3:0]  m_sel;
  logic        m_we, m_cyc, m_stb, m_ack = 0, m_err = 0;
  logic [2:0]  m_cti;
  logic [1:0]  m_bte;
  logic        sclk, mosi, cs_n, dc, lcd_rst_n, bl_en, irq;

  disp_dma dut(.clk, .rst, .s_adr, .s_sel(4'hF), .s_dat_i, .s_dat_o, .s_we, .s_cyc, .s_stb, .s_ack,
               .m_adr, .m_dat_i, .m_sel, .m_we, .m_cyc, .m_stb, .m_cti, .m_bte, .m_ack, .m_err,
               .lcd_sclk(sclk), .lcd_mosi(mosi), .lcd_cs_n(cs_n), .lcd_dc(dc),
               .lcd_rst_n(lcd_rst_n), .lcd_bl_en(bl_en), .irq);

  // ---------------- memory slave ----------------
  localparam logic [31:0] BASE = 32'h8000_0000;
  logic [31:0] mem [65536];
  int          lat_max = 0, waitc = 0;
  logic        err_en = 0;
  logic [31:0] err_adr = 0;
  always @(posedge clk) begin
    m_ack <= 0; m_err <= 0;
    if (m_cyc && m_stb && !m_ack && !m_err) begin
      if (waitc > 0) waitc <= waitc - 1;
      else begin
        if (err_en && m_adr == err_adr) m_err <= 1;
        else begin m_ack <= 1; m_dat_i <= mem[16'((m_adr - BASE) >> 2)]; end
        waitc <= (lat_max > 0) ? int'($urandom_range(lat_max, 0)) : 0;
      end
    end
  end

  // bus rule checks: burst length, read-only, CTI on the last beat
  int   beats = 0, max_burst = 0, bus_errs = 0;
  logic cyc_d = 0;
  always @(posedge clk) begin
    cyc_d <= m_cyc;
    if (m_cyc && !cyc_d) beats = 0;
    if (m_cyc && m_we) bus_errs++;
    // the beat that ends a normal burst must be tagged end-of-burst
    if (m_cyc && m_ack && dut.beats_left == 4'd1 && m_cti != 3'b111) bus_errs++;
    if (m_ack) begin
      beats++;
      if (beats > max_burst) max_burst = beats;
    end
  end

  // ---------------- SPI monitor ----------------
  byte    rx[$];
  bit     rxdc[$];
  int     nbits = 0, dc_glitch = 0, partial = 0, cs_rises = 0;
  logic [7:0] shreg = 0;
  logic   dc_first = 0;
  longint cyc = 0, last_rise = -1, last_fall = 0, cs_fall_t = 0;
  int     min_gap = 1 << 30, max_gap = 0, setup_min = 1 << 30, hold_min = 1 << 30;
  bit     track_gaps = 0, first_after_cs = 0;
  always @(posedge clk) cyc++;
  always @(posedge sclk) if (!cs_n) begin
    if (first_after_cs) begin
      if (int'(cyc - cs_fall_t) < setup_min) setup_min = int'(cyc - cs_fall_t);
      first_after_cs = 0;
    end
    if (nbits == 0) dc_first = dc; else if (dc != dc_first) dc_glitch++;
    shreg = {shreg[6:0], mosi};
    nbits++;
    if (nbits == 8) begin rx.push_back(shreg); rxdc.push_back(dc_first); nbits = 0; end
    if (track_gaps && last_rise >= 0) begin
      if (int'(cyc - last_rise) < min_gap) min_gap = int'(cyc - last_rise);
      if (int'(cyc - last_rise) > max_gap) max_gap = int'(cyc - last_rise);
    end
    last_rise = cyc;
  end
  always @(negedge sclk) last_fall = cyc;
  always @(negedge cs_n) begin cs_fall_t = cyc; first_after_cs = 1; end
  always @(posedge cs_n) if (!rst) begin
    cs_rises++;
    if (int'(cyc - last_fall) < hold_min) hold_min = int'(cyc - last_fall);
    if (nbits != 0) begin partial++; nbits = 0; end
  end

  // ---------------- register driver ----------------
  task automatic wb_wr(input logic [7:0] a, input logic [31:0] d);
    @(posedge clk); #1;
    s_adr = a; s_dat_i = d; s_we = 1; s_cyc = 1; s_stb = 1;
    do begin @(posedge clk); #1; end while (!s_ack);
    s_cyc = 0; s_stb = 0; s_we = 0;
  endtask
  task automatic wb_rd(input logic [7:0] a, output logic [31:0] d);
    @(posedge clk); #1;
    s_adr = a; s_we = 0; s_cyc = 1; s_stb = 1;
    do begin @(posedge clk); #1; end while (!s_ack);
    d = s_dat_o; s_cyc = 0; s_stb = 0;
  endtask
  task automatic wait_idle(input int max_cycles, inout int errs, input string what);
    int n = 0;
    while (dut.busy && n < max_cycles) begin @(posedge clk); n++; end
    repeat (4) @(posedge clk);
    if (dut.busy) begin $display("  %s: still busy after %0d cycles", what, max_cycles); errs++; end
  endtask

  // CTRL bits
  localparam int START = 1, DC = 2, SWAP = 4, IRQEN = 8, CSHOLD = 16, ABORT = 32;

  task automatic dma(input logic [31:0] src, input int len, input int ctrl, input int div);
    wb_wr(8'h10, div);
    wb_wr(8'h08, src);
    wb_wr(8'h0C, len);
    wb_wr(8'h00, ctrl | START);
  endtask

  function automatic byte exp_byte(input logic [31:0] src, input int k, input bit swap);
    logic [31:0] w;
    int idx, j;
    w = mem[16'(((src - BASE) >> 2) + (k >> 2))];
    idx = k & 3;
    j = swap ? (idx ^ 1) : idx;
    return w[j*8 +: 8];
  endfunction

  function automatic int check_rx(input logic [31:0] src, input int n, input bit swap, input bit dcv, input string what);
    int bad = 0;
    if (rx.size() != n) begin $display("  %s: got %0d bytes, expected %0d", what, rx.size(), n); return 1; end
    for (int k = 0; k < n; k++) begin
      if (rx[k] != exp_byte(src, k, swap) || rxdc[k] != dcv) begin
        if (bad < 4) $display("  %s: byte %0d = %02x dc=%0d, expected %02x dc=%0d", what, k, rx[k], rxdc[k], exp_byte(src, k, swap), dcv);
        bad++;
      end
    end
    return bad == 0 ? 0 : 1;
  endfunction

  function automatic int check_prefix(input logic [31:0] src, input bit swap, input string what);
    for (int k = 0; k < rx.size(); k++)
      if (rx[k] != exp_byte(src, k, swap)) begin $display("  %s: prefix mismatch at byte %0d", what, k); return 1; end
    return 0;
  endfunction

  task automatic report(input string name, input int e);
    if (e == 0) $display("PASS %s", name); else $display("FAIL %s (%0d errors)", name, e);
  endtask

  // ---------------- tests ----------------
  int total = 0;
  initial begin
    string ppm;
    logic [31:0] st;
    if (!$value$plusargs("ppm=%s", ppm)) ppm = "build/disp_dma/frame.ppm";
    // 240x240 RGB565 test image: red ramps across, green ramps down, blue checks
    for (int y = 0; y < 240; y++)
      for (int x = 0; x < 240; x += 2) begin
        logic [15:0] p0, p1;
        p0 = {5'(x * 31 / 239), 6'(y * 63 / 239), 5'((((x >> 4) ^ (y >> 4)) & 1) * 31)};
        p1 = {5'((x + 1) * 31 / 239), 6'(y * 63 / 239), 5'(((((x + 1) >> 4) ^ (y >> 4)) & 1) * 31)};
        mem[16'((y * 240 + x) / 2)] = {p1, p0};
      end
    for (int i = 28800; i < 65536; i++) mem[16'(i)] = $urandom;
    repeat (5) @(posedge clk);
    rst = 0;

    begin : t_gpio
      int e = 0;
      wb_wr(8'h18, 3);
      @(posedge clk);
      if (lcd_rst_n !== 1 || bl_en !== 1) e++;
      wb_rd(8'h10, st); if (st != 3) e++;        // CLKDIV reset value
      total += e; report("gpio and reset values", e);
    end

    begin : t_a
      int e = 0, rises0;
      rx.delete(); rxdc.delete(); rises0 = cs_rises;
      wb_wr(8'h14, 32'h0000_002A); wait_idle(1000, e, "a");
      wb_wr(8'h14, 32'h0000_015A); wait_idle(1000, e, "a");
      if (rx.size() != 2 || rx[0] != 8'h2A || rx[1] != 8'h5A || rxdc[0] != 0 || rxdc[1] != 1) e++;
      if (cs_rises - rises0 != 2 || cs_n !== 1) e++;
      wb_rd(8'h04, st); if (st[1]) e++;           // PIO never sets DONE
      total += e; report("a PIO command and data bytes", e);
    end

    begin : t_b
      int e = 0, f;
      rx.delete(); rxdc.delete(); lat_max = 3;
      dma(BASE, 115200, DC | SWAP | IRQEN, 1);
      wait_idle(5_000_000, e, "b");
      e += check_rx(BASE, 115200, 1, 1, "b");
      wb_rd(8'h04, st); if (!st[1] || st[2] || !irq) e++;
      wb_wr(8'h04, 2); wb_rd(8'h04, st); if (st[1] || irq) e++;
      f = $fopen(ppm, "w");
      if (f != 0 && rx.size() == 115200) begin
        $fwrite(f, "P3\n240 240\n255\n");
        for (int i = 0; i < 57600; i++) begin
          logic [15:0] px;
          px = {rx[2*i], rx[2*i+1]};
          $fwrite(f, "%0d %0d %0d\n", px[15:11] * 255 / 31, px[10:5] * 255 / 63, px[4:0] * 255 / 31);
        end
        $fclose(f);
      end
      total += e; report("b full 240x240 frame with SWAP16", e);
    end

    begin : t_c
      int e = 0;
      rx.delete(); rxdc.delete(); lat_max = 2;
      dma(BASE + 32'h100, 7, 0, 1);
      wait_idle(10000, e, "c7");
      e += check_rx(BASE + 32'h100, 7, 0, 0, "c7");
      rx.delete(); rxdc.delete();
      dma(BASE, 115199, SWAP, 0);
      wait_idle(5_000_000, e, "c115199");
      e += check_rx(BASE, 115199, 1, 0, "c115199");
      total += e; report("c odd lengths 7 and 115199", e);
    end

    begin : t_d
      int e = 0;
      rx.delete(); rxdc.delete(); lat_max = 7;
      dma(BASE + 32'h2_0000, 4096, DC, 1);
      wait_idle(1_000_000, e, "d");
      e += check_rx(BASE + 32'h2_0000, 4096, 0, 1, "d");
      total += e; report("d random memory stalls 0-7 cycles", e);
    end

    begin : t_e
      int e = 0;
      wb_wr(8'h04, 6);                            // clear DONE/BUS_ERR left by earlier tests
      rx.delete(); rxdc.delete(); lat_max = 1; err_en = 1; err_adr = BASE + 32'h400;
      dma(BASE, 8192, IRQEN, 1);
      wait_idle(1_000_000, e, "e");
      wb_rd(8'h04, st);
      if (!st[2] || st[1] || !irq || cs_n !== 1) begin $display("  e: status %b irq %0d cs_n %0d", st[3:0], irq, cs_n); e++; end
      if (rx.size() > 1024) begin $display("  e: %0d bytes sent past the bad word", rx.size()); e++; end
      e += check_prefix(BASE, 0, "e");
      wb_wr(8'h04, 4); wb_rd(8'h04, st); if (st[2]) e++;
      err_en = 0;
      total += e; report("e bus error mid-transfer", e);
    end

    begin : t_f
      int e = 0, n = 0;
      wb_wr(8'h04, 6);
      rx.delete(); rxdc.delete(); lat_max = 2;
      dma(BASE, 16384, 0, 3);
      while (rx.size() < 100 && n < 100000) begin @(posedge clk); n++; end
      wb_wr(8'h00, ABORT);
      wait_idle(10000, e, "f");
      wb_rd(8'h04, st);
      if (st[1] || st[0] || cs_n !== 1 || rx.size() >= 16384) begin $display("  f: status %b cs_n %0d bytes %0d", st[3:0], cs_n, rx.size()); e++; end
      e += check_prefix(BASE, 0, "f");
      rx.delete(); rxdc.delete();                 // the next transfer still works
      dma(BASE, 64, 0, 1);
      wait_idle(100000, e, "f-after");
      e += check_rx(BASE, 64, 0, 0, "f-after");
      wb_wr(8'h04, 2);
      total += e; report("f ABORT mid-transfer", e);
    end

    begin : t_g
      int e = 0, rises0;
      rx.delete(); rxdc.delete(); lat_max = 1; rises0 = cs_rises;
      dma(BASE, 64, CSHOLD, 1);
      wait_idle(100000, e, "g1");
      dma(BASE + 64, 64, CSHOLD, 1);
      wait_idle(100000, e, "g2");
      if (cs_rises != rises0 || cs_n !== 0) e++;
      e += check_rx(BASE, 128, 0, 0, "g");
      wb_wr(8'h00, 0);
      repeat (4) @(posedge clk);
      if (cs_rises != rises0 + 1 || cs_n !== 1) e++;
      wb_wr(8'h04, 2);
      total += e; report("g back-to-back with CS_HOLD", e);
    end

    begin : t_h
      int e = 0;
      rx.delete(); rxdc.delete(); lat_max = 0;
      min_gap = 1 << 30; max_gap = 0; setup_min = 1 << 30; hold_min = 1 << 30; last_rise = -1; track_gaps = 1;
      dma(BASE, 2048, 0, 0);
      wait_idle(100000, e, "h");
      track_gaps = 0;
      e += check_rx(BASE, 2048, 0, 0, "h");
      if (min_gap != 2 || max_gap != 2) begin $display("  h: sclk period %0d..%0d cycles, expected 2", min_gap, max_gap); e++; end
      if (setup_min < 2 || hold_min < 2) begin $display("  h: CS setup %0d, hold %0d cycles", setup_min, hold_min); e++; end
      wb_wr(8'h04, 2);
      total += e; report("h full speed at DIV=0, no gaps", e);
    end

    begin : t_rules
      int e = 0;
      if (max_burst > 8) begin $display("  burst of %0d beats", max_burst); e++; end
      if (bus_errs != 0) begin $display("  %0d bus rule violations", bus_errs); e++; end
      if (dc_glitch != 0) begin $display("  D/C changed inside a byte %0d times", dc_glitch); e++; end
      if (partial != 0) begin $display("  CS rose mid-byte %0d times", partial); e++; end
      total += e; report("bus and SPI rules over all tests", e);
    end

    if (total == 0) $display("TEST PASSED");
    else $display("TEST FAILED: %0d errors", total);
    $finish;
  end

  initial begin
    #500_000_000;
    $display("TEST FAILED: timeout");
    $finish;
  end
endmodule
