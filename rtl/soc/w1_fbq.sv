// w1_fbq.sv — DISP_QSPI (contract §5.6, rev 1.16): the HOME image's display
// output. Streams a window of an RGB565 framebuffer in RAM to the CO5300
// panel over QSPI, with the same panel protocol and, where the meaning is the
// same, the same registers as the GFX engine (§5.7), so one driver serves
// both. The CPU (or a UI library such as LVGL) draws into RAM; a frame here
// reads the window line by line with Wishbone bursts into a 16-word FIFO and
// sends it: CASET / RASET (with PANEL_OFS), the pixel header, then the
// pixels on four lines, high byte first. Two pixels a word, the left one in
// bits [15:0].
//
// Registers (32-bit, word access):
//   0x000 CTRL      [0] EN, [1] TE_SYNC (start on a TE rising edge), [2] CONT
//                   (frames back to back), [3] IRQ_EN, [4] SCALE2: every
//                   framebuffer pixel twice across and every line twice down
//                   (the window is the panel's, so the framebuffer holds half
//                   its width and height; the GBC console's 2x, §13.5),
//                   [5] LINE_SRC: pixels from the line ring (below) instead
//                   of RAM, [6] SCALE32: 240 x 160 shown at 3 / 2 (a
//                   360 x 240 window: every second pixel twice across,
//                   every even line twice down)
//   0x004 START     write 1: send one frame (with EN)
//   0x008 STATUS    [0] BUSY (RO), [1] DONE (W1C), [4] BUS_ERR (W1C)
//   0x00C WIN_X     [8:0] x0, [24:16] x1    (inclusive; x0 and the width even)
//   0x010 WIN_Y     [8:0] y0, [24:16] y1    (y0 and the height even)
//   0x018 FB_ADDR   byte address of pixel (x0, y0) in RAM, word aligned; [26:2]
//                   are kept (the RAM window), write only
//   0x01C FB_STRIDE bytes from one framebuffer line to the next: [15:2], write only
//   0x02C PANEL_OFS [8:0] column, [24:16] row offset, added in CASET / RASET;
//                   write only
//   0x034 FRAME     [15:0] frames sent (RO)
//   0x038 DCLK      [7:0] DIV: SCLK = sys_clk / (2 (DIV + 1)), at most 50 MHz;
//                   write only
//   0x050 CMD       panel command [7:0] with [10:8] parameter bytes from CMD_P
//   0x054 CMD_P     parameter bytes, [7:0] first
//   0x058 OPS       [7:0] command opcode (reset 02h), [15:8] pixel opcode (32h)
// irq (PLIC source 6, the DISP_QSPI source): DONE with IRQ_EN.
// The line ring (rev 1.26, the Gen 3 image): AGB2D writes each finished
// line, 120 words of RGB565 pixel pairs, into slot (line mod 4) of a
// 4-line ring here (lw_*), then reports it (ld_*). With LINE_SRC a frame
// starts when line 0 is reported and each output line waits until its
// source line has been; nothing is read from RAM.
// If RAM cannot keep up, SCLK pauses; a bus error ends the frame early with
// BUS_ERR set.
`default_nettype none
module w1_fbq #(
  // RAM_SRC = 0 (the Gen 3 image): the line ring only; the framebuffer
  // fetch from RAM is left out and LINE_SRC reads as set
  parameter bit RAM_SRC = 1'b1
) (
  input  logic        clk,
  input  logic        rst,
  // Wishbone slave: registers
  input  logic        stb, we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,
  input  logic [3:0]  sel,
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] dat_w,
  output logic        ack,
  output logic [31:0] dat_r,
  // Wishbone master: framebuffer reads
  output logic        m_cyc, m_stb,
  output logic [31:0] m_adr,              // always in RAM: 0x8000_0000 + [26:0]
  output logic [2:0]  m_cti,
  input  logic        m_ack, m_err,
  input  logic [31:0] m_dat,
  // panel
  output logic        q_sclk, q_cs_n,
  output logic [3:0]  q_d,
  input  logic        te,
  // the line ring (LINE_SRC)
  input  logic        lw_v,
  input  logic [8:0]  lw_a,
  input  logic [31:0] lw_d,
  input  logic        ld_v,
  input  logic [7:0]  ld_y,
  output logic        irq
);
  // ---- registers ----
  logic        en, te_sync, cont, irq_en, done, berr;
  logic [8:0]  x0, x1, y0, y1, ofs_x, ofs_y;
  logic [26:2] fb_addr;                     // the framebuffer is in RAM (0x8000_0000, 128 MB)
  logic [15:2] fb_stride;
  logic [7:0]  div, cmd_op, pix_op;
  logic [10:0] cmd;
  logic [31:0] cmd_p;
  logic [15:0] frame_n;
  logic        start_req, cmd_req, frame_end;
  logic        scale2, line_src_r, scale32, line_src;
  assign line_src = line_src_r || !RAM_SRC;
  logic        o_busy;
  assign irq = irq_en && done;

  always_ff @(posedge clk) begin
    ack <= 1'b0; start_req <= 1'b0; cmd_req <= 1'b0;
    if (rst) begin
      en <= 1'b0; te_sync <= 1'b0; cont <= 1'b0; irq_en <= 1'b0; done <= 1'b0; berr <= 1'b0;
      scale2 <= 1'b0; line_src_r <= 1'b0; scale32 <= 1'b0;
      x0 <= 9'd0; x1 <= 9'd465; y0 <= 9'd0; y1 <= 9'd465; ofs_x <= 9'd0; ofs_y <= 9'd0;
      fb_addr <= '0; fb_stride <= 14'(932 / 4); div <= 8'd0; cmd_op <= 8'h02; pix_op <= 8'h32;
    end else begin
      if (stb && !ack) begin
        ack <= 1'b1;
        if (we) case (adr[11:2])
          10'h000: begin en <= dat_w[0]; te_sync <= dat_w[1]; cont <= dat_w[2]; irq_en <= dat_w[3];
                         scale2 <= dat_w[4]; line_src_r <= dat_w[5]; scale32 <= dat_w[6]; end
          10'h001: start_req <= dat_w[0];
          10'h002: begin if (dat_w[1]) done <= 1'b0; if (dat_w[4]) berr <= 1'b0; end
          10'h003: begin x0 <= dat_w[8:0]; x1 <= dat_w[24:16]; end
          10'h004: begin y0 <= dat_w[8:0]; y1 <= dat_w[24:16]; end
          10'h006: fb_addr <= dat_w[26:2];
          10'h007: fb_stride <= dat_w[15:2];
          10'h00B: begin ofs_x <= dat_w[8:0]; ofs_y <= dat_w[24:16]; end
          10'h00E: div <= dat_w[7:0];
          10'h014: begin cmd <= dat_w[10:0]; cmd_req <= 1'b1; end
          10'h015: cmd_p <= dat_w;
          10'h016: begin cmd_op <= dat_w[7:0]; pix_op <= dat_w[15:8]; end
          default: ;
        endcase
        else case (adr[11:2])
          10'h000: dat_r <= {25'h0, scale32, line_src, scale2, irq_en, cont, te_sync, en};
          10'h002: dat_r <= {27'h0, berr, 2'b00, done, o_busy};
          10'h003: dat_r <= {7'h0, x1, 7'h0, x0};
          10'h004: dat_r <= {7'h0, y1, 7'h0, y0};
          10'h00D: dat_r <= {16'h0, frame_n};
          default: dat_r <= 32'h0;
        endcase
      end
      if (frame_end) done <= 1'b1;
      if (m_cyc && m_err) berr <= 1'b1;
    end
  end

  // ---- framebuffer fetch: the window line by line, bursts of up to 8 ----
  // (the FIFO is one block RAM: the core leaves no distributed RAM free,
  // and in flip-flops it crowds placement; a running address and per-line
  // counters, no multiplier: the frame is over when the fetch is done and
  // the FIFO is empty, a word being two pixels)
  (* ram_style = "block" *) logic [31:0] fifo [16];
  logic [4:0]  wp, rp;                      // one bit more than the index
  logic [4:0]  level;
  assign level = wp - rp;
  logic        f_go, f_on;                  // frame fetch started / running
  logic [8:0]  f_lines;                     // lines left after this one
  logic [7:0]  f_left;                      // words left in this line
  logic [26:2] f_line;                      // this line's first word
  logic [26:2] ma;                          // the next word
  assign m_adr = {5'b10000, ma, 2'b00};
  logic [3:0]  b_left;                      // beats left in the burst
  logic [7:0]  wpl;                         // words per line: (x1 - x0 + 1) / 2, a half with
                                            // SCALE2, the 240 pixels' 120 with SCALE32
  logic        f_rep;                       // SCALE2 / SCALE32: this line is the second showing
  logic        f_odd;                       // SCALE32: the source line is odd (shown once)
  assign wpl = scale32 ? 8'd120 : scale2 ? 8'((10'(x1) - 10'(x0) + 10'd1) >> 2)
                                         : 8'((10'(x1) - 10'(x0) + 10'd1) >> 1);
  // the ring (LINE_SRC): one block RAM; avail counts the source lines
  // reported in this frame
  (* ram_style = "block" *) logic [31:0] ring [512];
  logic [31:0] ring_q;
  logic [8:0]  ring_ra;
  logic [7:0]  r_line, avail;               // the source line being sent
  logic [6:0]  r_word;
  logic        r_pend;                      // a ring word read last cycle
  always_ff @(posedge clk) begin
    if (lw_v) ring[lw_a] <= lw_d;
    ring_q <= ring[ring_ra];
  end
  assign ring_ra = {r_line[1:0], r_word};
  always_ff @(posedge clk)
    if (rst) avail <= 8'd0;
    else if (ld_v) avail <= ld_y + 8'd1;
  always_ff @(posedge clk) begin
    if (rst || f_go) begin
      m_cyc <= 1'b0; m_stb <= 1'b0; f_on <= f_go && !rst; wp <= 5'd0;
      ma <= fb_addr; f_line <= fb_addr; f_left <= wpl; f_lines <= y1 - y0; f_rep <= 1'b0;
      f_odd <= 1'b0; r_line <= 8'd0; r_word <= 7'd0; r_pend <= 1'b0;
    end else if (line_src) begin
      // the ring: a word a cycle while the FIFO has room and the line is in
      r_pend <= 1'b0;
      if (r_pend) begin fifo[wp[3:0]] <= ring_q; wp <= wp + 5'd1; end
      if (f_on) begin
        if (f_left == 8'd0) begin
          if (f_lines == 9'd0) f_on <= 1'b0;
          else begin
            f_lines <= f_lines - 9'd1; f_left <= wpl; r_word <= 7'd0;
            if ((scale2 || (scale32 && !f_odd)) && !f_rep) f_rep <= 1'b1;
            else begin f_rep <= 1'b0; f_odd <= !f_odd; r_line <= r_line + 8'd1; end
          end
        end else if (level < 5'd14 && r_line < avail) begin
          r_pend <= 1'b1; r_word <= r_word + 7'd1; f_left <= f_left - 8'd1;
        end
      end
    end else if (m_cyc) begin
      if (m_err) begin m_cyc <= 1'b0; m_stb <= 1'b0; f_on <= 1'b0; end
      else if (m_ack) begin
        fifo[wp[3:0]] <= m_dat; wp <= wp + 5'd1;
        ma <= ma + 25'd1; f_left <= f_left - 8'd1;
        b_left <= b_left - 4'd1;
        if (b_left == 4'd2) m_cti <= 3'b111;
        if (b_left == 4'd1) begin m_cyc <= 1'b0; m_stb <= 1'b0; end
      end
    end else if (f_on) begin
      if (f_left == 8'd0) begin                 // line done: the next one
        if (f_lines == 9'd0) f_on <= 1'b0;
        else begin
          f_lines <= f_lines - 9'd1; f_left <= wpl;
          if ((scale2 || (scale32 && !f_odd)) && !f_rep) begin f_rep <= 1'b1; ma <= f_line; end   // the same line again
          else begin
            f_rep <= 1'b0; f_odd <= !f_odd;
            f_line <= f_line + 25'(fb_stride); ma <= f_line + 25'(fb_stride);
          end
        end
      end else if (level <= 5'd8) begin        // room for a burst of 8
        logic [3:0] n;
        n = f_left >= 8'd8 ? 4'd8 : 4'(f_left);
        m_cyc <= 1'b1; m_stb <= 1'b1; b_left <= n;
        m_cti <= (n == 4'd1) ? 3'b111 : 3'b010;
      end
    end
  end

  // ---- serializer: commands on one line, pixels on four ----
  typedef enum logic [3:0] {O_IDLE, O_TE, O_CAS, O_RAS, O_HDR, O_PIX, O_CMD, O_GAP, O_FEND} o_t;
  o_t          os, o_next;
  logic [63:0] sr;
  logic [6:0]  nbits;
  logic        quad, run, ph, go_pend, half;  // half: the word's second pixel is next
  logic        dup;                           // SCALE2: the pixel just sent goes once more
  logic [7:0]  hc;
  logic [8:0]  gc;
  logic [2:0]  te_s;
  logic        te_rise;
  logic [8:0]  cx0, cx1, cy0, cy1;
  assign cx0 = x0 + ofs_x;
  assign cx1 = x1 + ofs_x;
  assign cy0 = y0 + ofs_y;
  assign cy1 = y1 + ofs_y;
  assign te_rise = te_s[1] && !te_s[2];
  assign o_busy = os != O_IDLE;
  always_ff @(posedge clk) te_s <= {te_s[1:0], te};

  logic slot_end;
  assign slot_end = run && ph && hc == div;
  always_ff @(posedge clk) begin
    if (rst || !run) begin hc <= 8'd0; ph <= 1'b0; end
    else if (hc == div) begin hc <= 8'd0; ph <= ~ph; end
    else hc <= hc + 8'd1;
  end
  assign q_sclk = ph;
  assign q_d    = quad ? sr[63:60] : {3'b000, sr[63]};

  function automatic logic [63:0] cmd_bits(input logic [7:0] op, input logic [7:0] c,
                                           input logic [31:0] p);
    cmd_bits = {op, 8'h00, c, 8'h00, p[7:0], p[15:8], p[23:16], p[31:24]};
  endfunction

  // the next pixel: the FIFO's output word (ow, valid with ov). The block
  // RAM reads in one cycle, so a word comes two cycles after the last one
  // is used up (pop); the serializer needs it a pixel (8+ cycles) later.
  logic [31:0] rdata, ow;
  logic        ov, rd_pend, pop;
  always_ff @(posedge clk) rdata <= fifo[rp[3:0]];
  always_ff @(posedge clk) begin
    if (rst || f_go) begin rp <= 5'd0; ov <= 1'b0; rd_pend <= 1'b0; end
    else begin
      rd_pend <= 1'b0;
      if (rd_pend) begin ow <= rdata; ov <= 1'b1; end
      else if (pop) ov <= 1'b0;
      else if (!ov && level != 5'd0) begin rd_pend <= 1'b1; rp <= rp + 5'd1; end
    end
  end
  logic        px_ok;
  logic [15:0] px;
  assign px_ok = ov && !pop;
  assign px    = half ? ow[31:16] : ow[15:0];
  logic        fetched;                     // every word of the frame is in (or the fetch failed)
  assign fetched = !f_go && !f_on && !m_cyc && !r_pend && level == 5'd0 && !rd_pend;

  always_ff @(posedge clk) begin
    f_go <= 1'b0; frame_end <= 1'b0; pop <= 1'b0;
    if (rst) begin
      os <= O_IDLE; q_cs_n <= 1'b1; run <= 1'b0; quad <= 1'b0; sr <= '0; frame_n <= 16'd0;
      go_pend <= 1'b0; nbits <= 7'd0; half <= 1'b0; dup <= 1'b0;
    end else begin
      if (start_req) go_pend <= 1'b1;
      case (os)
        O_IDLE: begin
          q_cs_n <= 1'b1; quad <= 1'b0;
          if (cmd_req) begin
            sr <= cmd_bits(cmd_op, cmd[7:0], cmd_p); nbits <= 7'(32 + 8 * cmd[10:8]);
            q_cs_n <= 1'b0; run <= 1'b1; os <= O_CMD;
          end else if (en && go_pend) begin go_pend <= 1'b0; os <= O_TE; end
        end
        O_TE: if (line_src ? (ld_v && ld_y == 8'd0) : (!te_sync || te_rise)) begin
          f_go <= 1'b1; half <= 1'b0; dup <= 1'b0;
          sr <= cmd_bits(cmd_op, 8'h2A, {cx1[7:0], 7'h0, cx1[8], cx0[7:0], 7'h0, cx0[8]});
          nbits <= 7'd64; q_cs_n <= 1'b0; run <= 1'b1; os <= O_CAS;
        end
        O_CAS, O_RAS, O_CMD, O_HDR: if (slot_end) begin
          sr <= {sr[62:0], 1'b0}; nbits <= nbits - 7'd1;
          if (nbits == 7'd1) begin
            run <= 1'b0;
            if (os == O_HDR) begin quad <= 1'b1; nbits <= 7'd0; os <= O_PIX; end
            else begin
              o_next <= (os == O_CAS) ? O_RAS : (os == O_RAS) ? O_HDR : O_IDLE;
              gc <= 9'd0; os <= O_GAP;
            end
          end
        end
        O_GAP: begin
          q_cs_n <= 1'b1; quad <= 1'b0;
          if (gc == {div, 1'b1}) begin
            if (o_next == O_RAS) begin
              sr <= cmd_bits(cmd_op, 8'h2B, {cy1[7:0], 7'h0, cy1[8], cy0[7:0], 7'h0, cy0[8]});
              nbits <= 7'd64; q_cs_n <= 1'b0; run <= 1'b1; os <= O_RAS;
            end else if (o_next == O_HDR) begin
              sr <= {pix_op, 8'h00, 8'h2C, 8'h00, 32'h0}; nbits <= 7'd32;
              q_cs_n <= 1'b0; run <= 1'b1; os <= O_HDR;
            end else os <= o_next;
          end else gc <= gc + 9'd1;
        end
        O_PIX: begin
          // a pixel is four slots; the next one goes in at the last slot's
          // end, or SCLK pauses until the FIFO has it
          if (slot_end) begin
            if (nbits == 7'd1) begin
              if (px_ok) begin
                sr[63:48] <= px; nbits <= 7'd4;
                if ((scale2 || (scale32 && !half)) && !dup) dup <= 1'b1;
                else begin dup <= 1'b0; half <= ~half; pop <= half; end
              end else begin nbits <= 7'd0; run <= 1'b0; end
            end else begin sr <= {sr[59:0], 4'h0}; nbits <= nbits - 7'd1; end
          end else if (nbits == 7'd0) begin
            if (px_ok) begin
              sr[63:48] <= px; nbits <= 7'd4; run <= 1'b1;
              if ((scale2 || (scale32 && !half)) && !dup) dup <= 1'b1;
              else begin dup <= 1'b0; half <= ~half; pop <= half; end
            end else if (fetched || berr) begin
              run <= 1'b0; quad <= 1'b0; gc <= 9'd0; o_next <= O_FEND; os <= O_GAP;
            end
          end
        end
        O_FEND: begin
          frame_end <= 1'b1; frame_n <= frame_n + 16'd1; os <= O_IDLE;
          if (cont) go_pend <= 1'b1;
        end
        default: os <= O_IDLE;
      endcase
    end
  end
endmodule
`default_nettype wire
