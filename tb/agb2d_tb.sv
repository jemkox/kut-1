// agb2d_tb.sv — AGB2D (rtl/agb2d) against the reference model
// (`make agb2d_test`): a scene from tests/agb2d/gen.c played in, the
// frames it draws compared pixel by pixel with the model's.
//   +dir=DIR      vram.hex, cmds.txt, expect.hex (gen.c)
//   +frames=N     frames to compare
// VRAM sits behind a Wishbone slave with the PSRAM's timing at 75 MHz: the
// first word 12 cycles after the request, then one every 2 cycles.
`default_nettype none
/* verilator lint_off BLKSEQ */
/* verilator lint_off UNUSEDSIGNAL */
/* verilator lint_off WIDTHTRUNC */
/* verilator lint_off WIDTHEXPAND */
module agb2d_tb;
  localparam logic [31:0] VB = 32'h8100_0000;
  localparam int HBL = 4500;
  parameter int LCYC = 5507;            // cycles a line (75 MHz)
  logic clk = 1'b0, rst = 1'b1;
  always #1 clk = ~clk;
  int cyc = 0;
  always @(posedge clk) begin cyc <= cyc + 1; if (cyc == 10) rst <= 1'b0; end

  logic        stb = 1'b0, we = 1'b0, ack;
  logic [13:0] adr = '0;
  logic [3:0]  sel = '0;
  logic [31:0] dat_w = '0, dat_r;
  logic        m_cyc, m_stb, m_ack;
  logic [31:0] m_adr, m_dat;
  logic [2:0]  m_cti;
  logic        sn_v = 1'b0;
  logic [31:0] sn_adr = '0;
  logic        px_v, irq;
  logic [7:0]  px_x, px_y;
  logic [14:0] px_c;
  agb2d #(.VRAM_BASE(VB), .HBL_CYC(HBL), .LINE_CYC(LCYC)) DUT(
    .clk, .rst, .stb, .we, .adr, .sel, .dat_w, .ack, .dat_r,
    .m_cyc, .m_stb, .m_adr, .m_cti, .m_ack, .m_dat, .sn_v, .sn_adr,
    .px_v, .px_x, .px_y, .px_c, .lw_v(), .lw_a(), .lw_d(), .ld_v(), .ld_y(), .irq);

  // ---- VRAM: the PSRAM's timing ----
  logic [31:0] vram [24576];
  int lat = 0;
  logic in_burst = 1'b0;
  int reads = 0;
  always @(posedge clk) begin
    m_ack <= 1'b0;
    if (m_cyc && m_stb && !m_ack) begin
      if (!in_burst) begin in_burst <= 1'b1; lat <= 11; reads++; end
      else if (lat > 0) lat <= lat - 1;
      else begin
        m_ack <= 1'b1;
        m_dat <= vram[(m_adr - VB) >> 2];
        lat <= 1;
        if (m_cti == 3'b111) in_burst <= 1'b0;
      end
    end
  end

  // ---- the slave ----
  task automatic wr(input logic [13:0] a, input logic [3:0] s, input logic [31:0] d);
    @(posedge clk);
    stb <= 1'b1; we <= 1'b1; adr <= a; sel <= s; dat_w <= d;
    do @(posedge clk); while (!ack);
    stb <= 1'b0; we <= 1'b0;
  endtask
  task automatic wr16(input logic [13:0] a, input logic [15:0] d);
    wr({a[13:2], 2'b00}, a[1] ? 4'b1100 : 4'b0011, a[1] ? {d, 16'h0} : {16'h0, d});
  endtask

  // ---- the scene ----
  int nc = 0;
  int ck[8192], cl[8192];
  logic [31:0] ca[8192], cv[8192];
  logic [14:0] expect_px [8 * 160 * 240];
  int frames = 2;
  string dir;
  initial begin
    int fd, k, l;
    logic [31:0] a, v;
    if (!$value$plusargs("dir=%s", dir)) begin $display("+dir= needed"); $finish; end
    void'($value$plusargs("frames=%d", frames));
    $readmemh({dir, "/vram.hex"}, vram);
    $readmemh({dir, "/expect.hex"}, expect_px);
    fd = $fopen({dir, "/cmds.txt"}, "r");
    while ($fscanf(fd, "%h %h %h %h", k, l, a, v) == 4) begin
      ck[nc] = k; cl[nc] = l; ca[nc] = a; cv[nc] = v; nc++;
    end
    $fclose(fd);
    @(negedge rst);
    repeat (300) @(posedge clk);                // the clear sweeps
    for (int i = 0; i < nc; i++)
      case (ck[i])
        0: wr16(14'(ca[i]), 16'(cv[i]));
        1: wr16(14'h1000 + 14'(ca[i] * 2), 16'(cv[i]));
        2: wr16(14'h2000 + 14'(ca[i] * 2), 16'(cv[i]));
        default: ;
      endcase
    // a palette and an OAM read back
    @(posedge clk); stb <= 1'b1; we <= 1'b0; adr <= 14'h1008;
    do @(posedge clk); while (!ack);
    stb <= 1'b0;
    if (dat_r[15:0] !== 16'(cv[nc_pal(4)])) $display("palette read back: %h", dat_r);
    wr(14'h3000, 4'b0001, 32'd1);               // RUN
  end
  function automatic int nc_pal(input int idx);
    for (int i = 0; i < nc; i++) if (ck[i] == 1 && ca[i] == idx) return i;
    return 0;
  endfunction

  // the HBlank before line L: its writes (every frame)
  // (a line that was not drawn may have had no HBlank: its writes go with
  // the next one's)
  logic hbl_d = 1'b0;
  int wl = 0;                                   // the next line whose writes are due
  always @(posedge clk) begin
    hbl_d <= DUT.hbl;
    if (!rst && DUT.hbl && !hbl_d) begin
      int target;
      target = DUT.vcount == 8'd227 ? 0 : DUT.vcount + 1;
      for (int nl = wl; ; nl = nl == 227 ? 0 : nl + 1) begin
      for (int i = 0; i < nc; i++)
        if (cl[i] == nl && ck[i] == 3) begin
          // straight into the registers, as the CPU's writes would land
          // (the slave's own path is checked by the set-up writes)
          force_reg(ca[i], cv[i]);
        end else if (cl[i] == nl && ck[i] == 4) begin
          vram[(ca[i]) >> 2] = cv[i];
          snoops.push_back(VB + ca[i]);
        end
        if (nl == target) break;
      end
      wl = target == 227 ? 0 : target + 1;
    end
  end
  logic [31:0] snoops [$];
  always @(posedge clk) begin
    sn_v <= 1'b0;
    if (snoops.size() > 0) begin sn_v <= 1'b1; sn_adr <= snoops.pop_front(); end
  end
  // a line write through the slave port, queued (the bus is free in HBlank)
  logic [31:0] lq_a [$], lq_v [$];
  task automatic force_reg(input logic [31:0] a, input logic [31:0] v);
    lq_a.push_back(a); lq_v.push_back(v);
  endtask
  initial begin
    forever begin
      @(posedge clk);
      if (lq_a.size() > 0 && !stb) begin
        logic [31:0] a, v;
        a = lq_a.pop_front(); v = lq_v.pop_front();
        wr16(14'(a), 16'(v));
      end
    end
  end

  // ---- where a line's cycles go (+prof) ----
  int pw = 0, pp = 0, pc = 0, po = 0, pm = 0, plines = 0;
  // (the states by number: naming them through the hierarchy crashes Verilator 5)
  always @(posedge clk) if (DUT.busy) begin
    if (DUT.es == 14) pw++;                     // E_WAIT
    else if (DUT.es == 13) pp++;                // E_PIX
    else if (DUT.es >= 19 && DUT.es <= 22) pc++;  // E_C0-E_C3
    else if (DUT.es >= 2 && DUT.es <= 4) po++;    // E_OAM0-E_OAM2
    else pm++;
    if (DUT.es == 23) plines++;                 // E_DONE
  end
  final if ($test$plusargs("prof"))
    $display("per line: wait %0d, pixel %0d, compose %0d, OAM %0d, other %0d",
             pw / plines, pp / plines, pc / plines, po / plines, pm / plines);

  function automatic bit frame_end(input int f);
    return f >= frames - 1;
  endfunction

  always @(posedge clk) if (DUT.drop && $test$plusargs("drops")) $display("dropped line %0d", DUT.vcount);

  // ---- the pixels ----
  int frame = -1, bad = 0, seen = 0;
  always @(posedge clk) begin
    if (DUT.run && DUT.vcount == 8'd0 && DUT.cyc == 0) frame++;
    if (px_v) begin
      if (frame >= 0 && frame < frames) begin
        int k;
        k = (frame * 160 + px_y) * 240 + px_x;
        seen++;
        if (px_c !== expect_px[k]) begin
          bad++;
          if (bad <= 10) $display("frame %0d (%0d,%0d): %h, want %h", frame, px_x, px_y, px_c, expect_px[k]);
        end
      end
    end
    if (frame >= 0 && DUT.vcount == 8'd200 && DUT.cyc == 0 && frame_end(frame)) begin
      begin
        $display("agb2d_tb: %0d pixels, %0d wrong; longest line %0d cycles of %0d before HBlank, %0d late; %0d VRAM bursts",
                 seen, bad, DUT.maxcyc, HBL, DUT.late, reads);
        if (bad == 0 && (DUT.late == 0 || $test$plusargs("late_ok"))) $display("AGB2D PASS");
        $finish;
      end
    end
    if (cyc > 40_000_000) begin $display("agb2d_tb: timeout, frame %0d", frame); $finish; end
  end
endmodule
`default_nettype wire
