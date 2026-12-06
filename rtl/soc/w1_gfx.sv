// w1_gfx.sv — GFX: line-compositing tile / sprite engine with the AMOLED
// QSPI output (contract §5.7). Registers at 0x1000_6000, VRAM at 0x1100_0000
// (one Wishbone slave port, told apart by adr[24]); a read-only Wishbone
// master for the VRAM DMA; QSPI pins and the panel's TE input.
//
// Per display line the compositor writes one half of a ping-pong line
// buffer: BG0 (opaque, KEY shows BACKDROP), BG1, then sprites, one pixel
// per cycle after each 16-pixel span's map entry and tile row are read.
// The serializer streams the other half to the panel. Everything it reads
// is on chip: VRAM (8 KB), palette, line buffer, each a block RAM read
// through an output register (2 cycles).
`default_nettype none
module w1_gfx #(
  parameter int VW = 11                      // VRAM words: 2^VW (8 KB)
) (
  input  logic        clk,
  input  logic        rst,
  // slave: registers (adr[24] = 0) and VRAM (adr[24] = 1)
  input  logic        stb, we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [3:0]  sel,
  input  logic [31:0] dat_w,
  output logic        ack, err,
  output logic [31:0] dat_r,
  // master: VRAM DMA (reads RAM in bursts of up to 8)
  output logic        m_cyc, m_stb,
  output logic [31:0] m_adr,
  output logic [2:0]  m_cti,
  input  logic        m_ack, m_err,
  input  logic [31:0] m_dat,
  // panel
  output logic        q_sclk, q_cs_n,
  output logic [3:0]  q_d,
  input  logic        te,
  output logic        irq
);
  // ====================================================================
  // registers
  // ====================================================================
  logic        en, te_sync, cont, irq_en, spr_en, bg0_en, bg1_en;
  // SKIP: with CONT, a frame goes out only when something it draws from has
  // been written since the last one started (dirty); the panel shows the
  // frame in its own memory meanwhile, so the picture is the same
  logic        skip, dirty;
  logic        done, dma_done, dma_err;
  logic [8:0]  x0, x1, y0, y1, sx0, sy0, sx1, sy1;
  // PANEL_OFS (rev 1.10): where the panel's pixels start in the driver's
  // memory, added to the window only in CASET / RASET (the 1.43" CO5300
  // module starts at column 6)
  logic [8:0]  ofs_x, ofs_y, cx0, cx1, cy0, cy1;
  assign cx0 = x0 + ofs_x;
  assign cx1 = x1 + ofs_x;
  assign cy0 = y0 + ofs_y;
  assign cy1 = y1 + ofs_y;
  logic [15:0] backdrop;
  // maps on 512-word boundaries, the sprite table on a 128-word one; a tile
  // number is its VRAM slot (32 words): addresses are concatenations
  logic [VW-10:0] map0, map1;
  logic [VW-8:0]  oam_b;
  logic [6:0]  spr_n;
  logic [3:0]  key;
  logic [15:0] frame_n;
  logic [7:0]  div, cmd_op, pix_op;
  logic [31:0] dma_src, cmd_p;
  logic [VW-1:0] dma_dst;
  logic [11:0] dma_len;
  logic [10:0] cmd;
  logic        start_req, cmd_req, dma_go;

  // ====================================================================
  // memories: VRAM (byte writes; one read port), palette, line buffer
  // ====================================================================
  logic [31:0]   vram [1 << VW];
  logic [31:0]   vr_q, vr_q2;
  logic [VW-1:0] vr_ra, vr_wa;
  logic [31:0]   vr_wd;
  logic [3:0]    vr_be;
  always_ff @(posedge clk) begin
    for (int b = 0; b < 4; b++) if (vr_be[b]) vram[vr_wa][8*b +: 8] <= vr_wd[8*b +: 8];
    vr_q  <= vram[vr_ra];
    vr_q2 <= vr_q;
  end
  logic [15:0] pal [256];
  logic [15:0] pal_q, pal_q2;
  logic [7:0]  pal_ra, pal_wa;
  logic        pal_we;
  logic [15:0] pal_wd;
  always_ff @(posedge clk) begin
    if (pal_we) pal[pal_wa] <= pal_wd;
    pal_q  <= pal[pal_ra];
    pal_q2 <= pal_q;
  end
  logic [15:0] lb [1024];
  logic [15:0] lb_q, lb_q2, lb_wd;
  logic [9:0]  lb_ra, lb_wa;
  logic        lb_we;
  always_ff @(posedge clk) begin
    if (lb_we) lb[lb_wa] <= lb_wd;
    lb_q  <= lb[lb_ra];
    lb_q2 <= lb_q;
  end

  // ====================================================================
  // VRAM ports: reads by the bus (first) or the compositor; writes by the
  // DMA (first) or the bus
  // ====================================================================
  logic          c_rq, c_gnt;
  logic [VW-1:0] c_ra;
  logic [1:0]    c_dst;
  logic          b_rd, b_rd_go;              // bus VRAM read waiting / issued now
  logic          dw_v;                       // DMA write this cycle
  logic [VW-1:0] dw_a;
  logic [31:0]   dw_d;
  logic          b_wr, b_wr_go;              // bus VRAM write waiting / done now
  logic          s_vram, s_pop, s_new;
  logic [1:0]    rt_b, rt_c;                 // read returns: bus / compositor, by stage
  logic [3:0]    rt_d;                       // compositor destination, by stage
  assign s_vram  = adr[24];
  assign s_pop   = adr[23:VW+2] == '0;
  assign b_rd_go = b_rd;
  assign c_gnt   = c_rq && !b_rd_go;
  assign vr_ra   = b_rd_go ? adr[VW+1:2] : c_ra;
  assign b_wr_go = b_wr && !dw_v;
  always_comb begin
    vr_wa = dw_v ? dw_a : adr[VW+1:2];
    vr_wd = dw_v ? dw_d : dat_w;
    vr_be = dw_v ? 4'hF : (b_wr_go ? sel : 4'h0);
  end
  always_ff @(posedge clk) begin
    rt_b <= {rt_b[0], b_rd_go};
    rt_c <= {rt_c[0], c_gnt};
    rt_d <= {rt_d[1:0], c_dst};
  end

  // ====================================================================
  // bus slave
  // ====================================================================
  logic s_busy;                              // a request is being served
  assign s_new = stb && !s_busy && !ack && !err;
  always_ff @(posedge clk) begin
    ack <= 1'b0; err <= 1'b0;
    start_req <= 1'b0; cmd_req <= 1'b0; dma_go <= 1'b0; pal_we <= 1'b0;
    if (rst) begin
      s_busy <= 1'b0; b_rd <= 1'b0; b_wr <= 1'b0;
      en <= 1'b0; te_sync <= 1'b0; cont <= 1'b0; irq_en <= 1'b0; skip <= 1'b0;
      spr_en <= 1'b0; bg0_en <= 1'b0; bg1_en <= 1'b0;
      key <= 4'd0; div <= 8'd0; cmd_op <= 8'h02; pix_op <= 8'h32;
      x0 <= 9'd0; x1 <= 9'd465; y0 <= 9'd0; y1 <= 9'd465; ofs_x <= 9'd0; ofs_y <= 9'd0;
      done <= 1'b0; dma_done <= 1'b0; dma_err <= 1'b0;
    end else begin
      if (s_new) begin
        if (s_vram) begin
          if (!s_pop) err <= 1'b1;
          else begin s_busy <= 1'b1; if (we) b_wr <= 1'b1; else b_rd <= 1'b1; end
        end else begin
          ack <= 1'b1;
          if (we) begin
            if (adr[11:10] == 2'b01) begin         // 0x400..0x7FC: palette
              pal_we <= 1'b1; pal_wa <= adr[9:2]; pal_wd <= dat_w[15:0];
            end else case (adr[11:2])
              10'h000: begin en <= dat_w[0]; te_sync <= dat_w[1]; cont <= dat_w[2];
                             irq_en <= dat_w[3]; spr_en <= dat_w[4]; bg0_en <= dat_w[5];
                             bg1_en <= dat_w[6]; skip <= dat_w[7]; end
              10'h001: start_req <= dat_w[0];
              10'h002: begin if (dat_w[1]) done <= 1'b0; if (dat_w[3]) dma_done <= 1'b0;
                             if (dat_w[4]) dma_err <= 1'b0; end
              10'h003: begin x0 <= dat_w[8:0]; x1 <= dat_w[24:16]; end
              10'h004: begin y0 <= dat_w[8:0]; y1 <= dat_w[24:16]; end
              10'h005: backdrop <= dat_w[15:0];
              10'h006: map0 <= dat_w[VW-1:9];
              10'h007: begin sx0 <= dat_w[8:0]; sy0 <= dat_w[24:16]; end
              10'h008: map1 <= dat_w[VW-1:9];
              10'h009: begin sx1 <= dat_w[8:0]; sy1 <= dat_w[24:16]; end
              10'h00A: begin oam_b <= dat_w[VW-1:7]; spr_n <= dat_w[22:16]; end
              10'h00B: begin ofs_x <= dat_w[8:0]; ofs_y <= dat_w[24:16]; end
              10'h00C: key <= dat_w[3:0];
              10'h00E: div <= dat_w[7:0];
              10'h010: dma_src <= {dat_w[31:2], 2'b00};
              10'h011: dma_dst <= dat_w[VW-1:0];
              10'h012: begin dma_len <= dat_w[11:0]; dma_go <= 1'b1; end
              10'h014: begin cmd <= dat_w[10:0]; cmd_req <= 1'b1; end
              10'h015: cmd_p <= dat_w;
              10'h016: begin cmd_op <= dat_w[7:0]; pix_op <= dat_w[15:8]; end
              default: ;
            endcase
          end
        end
      end
      // VRAM: a write when the DMA leaves the port free, a read's data two
      // cycles after it is issued
      if (b_wr_go) begin b_wr <= 1'b0; s_busy <= 1'b0; ack <= 1'b1; end
      if (b_rd_go) b_rd <= 1'b0;
      if (rt_b[1]) begin s_busy <= 1'b0; ack <= 1'b1; end
      if (frame_end) done <= 1'b1;
      if (dma_fin) begin dma_done <= 1'b1; if (dma_bad) dma_err <= 1'b1; end
    end
  end
  // read data: registers, or VRAM (two cycles after the read)
  logic        o_busy, d_busy, frame_end, dma_fin, dma_bad;
  always_ff @(posedge clk) begin
    if (rt_b[1]) dat_r <= vr_q2;
    else if (s_new && !s_vram) begin
      case (adr[11:2])
        10'h000: dat_r <= {24'h0, skip, bg1_en, bg0_en, spr_en, irq_en, cont, te_sync, en};
        10'h002: dat_r <= {27'h0, dma_err, dma_done, d_busy, done, o_busy};
        10'h003: dat_r <= {7'h0, x1, 7'h0, x0};
        10'h004: dat_r <= {7'h0, y1, 7'h0, y0};
        10'h00B: dat_r <= {7'h0, ofs_y, 7'h0, ofs_x};
        // BACKDROP, BGn_*, SPR_CFG: write only
        10'h00C: dat_r <= {28'h0, key};
        10'h00D: dat_r <= {16'h0, frame_n};
        10'h00E: dat_r <= {24'h0, div};
        // DMA_*, CMD, CMD_P, OPS: write only
        default: dat_r <= 32'h0;
      endcase
    end
  end
  assign irq = irq_en && (done || dma_done);

  // ====================================================================
  // compositor
  // ====================================================================
  typedef enum logic [4:0] {R_IDLE, R_LINE, R_FILL, R_MAP, R_MAPW, R_ROW0, R_ROW1, R_ROWW,
                            R_EMIT, R_PASS, R_SA0, R_SA1, R_SAW, R_SCHK, R_SR0, R_SR1, R_SRW,
                            R_SEMIT, R_NEXTS, R_DRAIN} r_t;
  r_t          rs;
  logic        r_go;                         // a frame starts (from the serializer)
  logic [8:0]  ry;                           // screen line being composed
  logic        rh;                           // line-buffer half being written
  logic [1:0]  lb_full;
  logic        r_set, o_clr;                 // compositor fills / serializer empties a half
  logic        r_seth, o_clrh;               // ... which half
  logic        o_rh;
  logic        bg1;                          // pass: 0 BG0, 1 BG1
  logic [8:0]  px;                           // screen x
  logic [8:0]  lx;                           // x within the window (line-buffer index)
  logic signed [10:0] slx;                   // a sprite pixel's x within the window
  logic [3:0]  ei;                           // pixel within the span / sprite
  /* verilator lint_off UNUSEDSIGNAL */
  logic [15:0] ent;                          // map entry (bit 15 reserved)
  logic [31:0] w0, w1, a0, a1;               // (sprite words: reserved bits unused)
  /* verilator lint_on UNUSEDSIGNAL */
  logic [6:0]  sk;                           // sprite index
  logic [1:0]  outst;                        // reads outstanding
  logic [2:0]  drain;
  logic [8:0]  wy, wx, lsx, lsy;
  logic [VW-10:0] mbase;
  assign lsx   = bg1 ? sx1 : sx0;
  assign lsy   = bg1 ? sy1 : sy0;
  assign mbase = bg1 ? map1 : map0;
  assign wy    = ry + lsy;
  assign wx    = px + lsx;
  // the entry of a map word for this column, a sprite's numbers
  logic [3:0]  e_pal, rowy;
  logic        e_hf, e_vf;
  assign e_pal  = ent[12:9];
  assign e_hf   = ent[13];
  assign e_vf   = ent[14];
  logic signed [10:0] s_x, s_y, s_r;
  assign s_x  = {{1{a0[9]}}, a0[9:0]};
  assign s_y  = {{1{a0[25]}}, a0[25:16]};
  assign s_r  = $signed({2'b00, ry}) - s_y;
  assign rowy = e_vf ? ~s_r[3:0] : s_r[3:0];
  // the pixel being emitted
  logic [3:0]  ep, nib;
  logic [31:0] wsel;
  assign ep   = e_hf ? ~ei : ei;
  assign wsel = ep[3] ? w1 : w0;
  assign nib  = wsel[4*ep[2:0] +: 4];
  // emission pipeline: palette read, then the line-buffer write
  logic       e0_v, e1_v, e2_v, e0_bd, e1_bd, e2_bd;
  logic [9:0] e0_a, e1_a, e2_a;

  always_comb begin
    c_rq = 1'b0; c_ra = '0; c_dst = 2'd0;
    case (rs)
      R_MAP:  begin c_rq = 1'b1; c_ra = {mbase, wy[8:4], wx[8:5]}; c_dst = 2'd0; end
      R_ROW0: begin c_rq = 1'b1; c_dst = 2'd1;
                    c_ra = {ent[VW-6:0], (ent[14] ? ~wy[3:0] : wy[3:0]), 1'b0}; end
      R_ROW1: begin c_rq = 1'b1; c_dst = 2'd2;
                    c_ra = {ent[VW-6:0], (ent[14] ? ~wy[3:0] : wy[3:0]), 1'b1}; end
      R_SA0:  begin c_rq = 1'b1; c_ra = {oam_b, sk[5:0], 1'b0}; c_dst = 2'd0; end
      R_SA1:  begin c_rq = 1'b1; c_ra = {oam_b, sk[5:0], 1'b1}; c_dst = 2'd3; end
      R_SR0:  begin c_rq = 1'b1; c_ra = {a1[VW-6:0], rowy, 1'b0}; c_dst = 2'd1; end
      R_SR1:  begin c_rq = 1'b1; c_ra = {a1[VW-6:0], rowy, 1'b1}; c_dst = 2'd2; end
      default: ;
    endcase
  end

  always_ff @(posedge clk) begin
    // read returns
    if (rt_c[1]) begin
      case (rt_d[3:2])
        2'd0: begin a0 <= vr_q2; ent <= wx[4] ? vr_q2[31:16] : vr_q2[15:0]; end
        2'd1: w0 <= vr_q2;
        2'd2: w1 <= vr_q2;
        default: a1 <= vr_q2;
      endcase
    end
    outst <= outst + 2'(c_gnt) - 2'(rt_c[1]);
    e0_v <= 1'b0;
    r_set <= 1'b0;
    if (rst) begin
      rs <= R_IDLE; outst <= 2'd0;
    end else case (rs)
      R_IDLE: if (r_go) begin ry <= y0; rh <= 1'b0; rs <= R_LINE; end
      R_LINE: if (!lb_full[rh]) begin
        bg1 <= 1'b0; px <= x0; lx <= 9'd0;
        rs <= bg0_en ? R_MAP : R_FILL;
      end
      R_FILL: begin                              // no BG0: the backdrop
        e0_v <= 1'b1; e0_bd <= 1'b1; e0_a <= {rh, lx};
        if (px == x1) rs <= R_PASS; else begin px <= px + 9'd1; lx <= lx + 9'd1; end
      end
      R_MAP:  if (c_gnt) rs <= R_MAPW;
      R_MAPW: if (outst == 2'd0 && !c_gnt) rs <= R_ROW0;
      R_ROW0: if (c_gnt) rs <= R_ROW1;
      R_ROW1: if (c_gnt) rs <= R_ROWW;
      R_ROWW: if (outst == 2'd0) begin ei <= wx[3:0]; rs <= R_EMIT; end
      R_EMIT: begin
        // BG0 writes every pixel (KEY: backdrop); BG1 only the opaque ones
        e0_v <= !bg1 || nib != key; e0_bd <= nib == key;
        e0_a <= {rh, lx}; pal_ra <= {e_pal, nib};
        ei <= ei + 4'd1;
        if (px == x1) rs <= R_PASS;
        else begin px <= px + 9'd1; lx <= lx + 9'd1; if (ei == 4'd15) rs <= R_MAP; end
      end
      R_PASS: begin                              // after BG0 / backdrop: BG1, then sprites
        if (!bg1 && bg1_en) begin bg1 <= 1'b1; px <= x0; lx <= 9'd0; rs <= R_MAP; end
        else if (spr_en && spr_n != 7'd0) begin bg1 <= 1'b0; sk <= 7'd0; rs <= R_SA0; end
        else begin drain <= 3'd4; rs <= R_DRAIN; end
      end
      R_SA0:  if (c_gnt) rs <= R_SA1;
      R_SA1:  if (c_gnt) rs <= R_SAW;
      R_SAW:  if (outst == 2'd0) rs <= R_SCHK;
      R_SCHK: begin
        // enabled, on this line, and not wholly left or right of the window
        if (a1[15] && s_r >= 0 && s_r <= 11'sd15 &&
            s_x + 11'sd15 >= $signed({2'b00, x0}) && s_x <= $signed({2'b00, x1}))
          rs <= R_SR0;
        else rs <= R_NEXTS;
        ent <= a1[15:0];                         // palette and flips for the emission
        slx <= s_x - $signed({2'b00, x0});
      end
      R_SR0:  if (c_gnt) rs <= R_SR1;
      R_SR1:  if (c_gnt) rs <= R_SRW;
      R_SRW:  if (outst == 2'd0) begin ei <= 4'd0; rs <= R_SEMIT; end
      R_SEMIT: begin
        e0_v <= nib != key && slx >= 0 && slx <= $signed({2'b00, ow});
        e0_bd <= 1'b0;
        e0_a <= {rh, slx[8:0]}; pal_ra <= {e_pal, nib};
        ei <= ei + 4'd1; slx <= slx + 11'sd1;
        if (ei == 4'd15) rs <= R_NEXTS;
      end
      R_NEXTS: if (sk + 7'd1 == spr_n || sk == 7'd63) begin drain <= 3'd4; rs <= R_DRAIN; end
               else begin sk <= sk + 7'd1; rs <= R_SA0; end
      R_DRAIN: if (drain == 3'd0) begin            // the last writes are in: line ready
        r_set <= 1'b1; r_seth <= rh;
        rh <= ~rh;
        if (ry == y1) rs <= R_IDLE; else begin ry <= ry + 9'd1; rs <= R_LINE; end
      end else drain <= drain - 3'd1;
      default: rs <= R_IDLE;
    endcase
    e1_v <= e0_v; e1_bd <= e0_bd; e1_a <= e0_a;
    e2_v <= e1_v; e2_bd <= e1_bd; e2_a <= e1_a;
    lb_we <= e2_v; lb_wa <= e2_a; lb_wd <= e2_bd ? backdrop : pal_q2;
  end
  always_ff @(posedge clk) begin
    if (rst || r_go) lb_full <= 2'b00;
    else begin
      if (r_set) lb_full[r_seth] <= 1'b1;
      if (o_clr) lb_full[o_clrh] <= 1'b0;
    end
  end

  // ====================================================================
  // serializer: commands on one line, pixels on four
  // ====================================================================
  typedef enum logic [3:0] {O_IDLE, O_TE, O_CAS, O_RAS, O_HDR, O_PIX, O_CMD, O_GAP, O_FEND} o_t;
  o_t          os, o_next;                   // o_next: after the gap
  logic [63:0] sr;                           // bits out, MSB first
  logic [6:0]  nbits;                        // bits (single) / nibbles (quad) left in sr
  logic        quad, run, ph;                // ph: SCLK high half
  logic [7:0]  hc;
  logic [2:0]  te_s;
  logic        te_rise;
  logic [8:0]  o_line;
  logic [9:0]  o_idx;                        // next pixel to read from the half
  logic        pf_v, pf_rq;                  // prefetched pixel / read in flight
  logic [2:0]  pf_rt;
  logic [15:0] pf;
  logic [8:0]  ow;                           // window width - 1
  logic        o_last;                       // the pixel stream is over
  assign te_rise = te_s[1] && !te_s[2];
  assign ow = x1 - x0;
  assign o_busy = os != O_IDLE;
  always_ff @(posedge clk) te_s <= {te_s[1:0], te};

  // one slot = 2 (DIV + 1) cycles: SCLK low with the data, then high
  logic slot_end;
  assign slot_end = run && ph && hc == div;
  always_ff @(posedge clk) begin
    if (rst || !run) begin hc <= 8'd0; ph <= 1'b0; end
    else if (hc == div) begin hc <= 8'd0; ph <= ~ph; end
    else hc <= hc + 8'd1;
  end
  assign q_sclk = ph;
  assign q_d    = quad ? sr[63:60] : {3'b000, sr[63]};

  // a command transaction: opcode, 0, cmd, 0, then up to 4 parameter bytes
  function automatic logic [63:0] cmd_bits(input logic [7:0] op, input logic [7:0] c,
                                           input logic [31:0] p);
    cmd_bits = {op, 8'h00, c, 8'h00, p[7:0], p[15:8], p[23:16], p[31:24]};
  endfunction

  logic       go_pend;                       // a frame is to start
  logic [8:0] gc;                            // CS-high gap counter
  always_ff @(posedge clk) begin
    r_go <= 1'b0; o_clr <= 1'b0; frame_end <= 1'b0;
    // the prefetched pixel: three cycles after its read is issued
    pf_rt <= {pf_rt[1:0], 1'b0};
    if (pf_rt[2]) begin pf <= lb_q2; pf_v <= 1'b1; pf_rq <= 1'b0; end
    if (rst) begin
      os <= O_IDLE; q_cs_n <= 1'b1; run <= 1'b0; quad <= 1'b0; sr <= '0; frame_n <= 16'd0;
      pf_v <= 1'b0; pf_rq <= 1'b0; go_pend <= 1'b0; nbits <= 7'd0;
    end else begin
      if (start_req) go_pend <= 1'b1;
      case (os)
        O_IDLE: begin
          q_cs_n <= 1'b1; quad <= 1'b0;
          if (cmd_req) begin
            sr <= cmd_bits(cmd_op, cmd[7:0], cmd_p); nbits <= 7'(32 + 8 * cmd[10:8]);
            q_cs_n <= 1'b0; run <= 1'b1; os <= O_CMD;
          end else if (en && (go_pend || (cont && skip && dirty))) begin go_pend <= 1'b0; os <= O_TE; end
        end
        O_TE: if (!te_sync || te_rise) begin       // frame starts: the compositor too
          r_go <= 1'b1; o_line <= 9'd0; o_idx <= 10'd0; o_rh <= 1'b0;
          pf_v <= 1'b0; pf_rq <= 1'b0; o_last <= 1'b0;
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
        O_GAP: begin                               // CS high for a slot, then the next one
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
          // a 16-bit pixel is four slots; the next prefetched pixel goes in
          // at the last slot's end, or SCLK pauses until one is there
          if (slot_end) begin
            if (nbits == 7'd1) begin
              if (pf_v) begin sr[63:48] <= pf; pf_v <= 1'b0; nbits <= 7'd4; end
              else begin nbits <= 7'd0; run <= 1'b0; end
            end else begin sr <= {sr[59:0], 4'h0}; nbits <= nbits - 7'd1; end
          end else if (nbits == 7'd0) begin
            if (pf_v) begin sr[63:48] <= pf; pf_v <= 1'b0; nbits <= 7'd4; run <= 1'b1; end
            else if (o_last && !pf_rq) begin
              run <= 1'b0; quad <= 1'b0; gc <= 9'd0; o_next <= O_FEND; os <= O_GAP;
            end
          end
        end
        O_FEND: begin
          frame_end <= 1'b1; frame_n <= frame_n + 16'd1; os <= O_IDLE;
          if (cont && !skip) go_pend <= 1'b1;
        end
        default: os <= O_IDLE;
      endcase
      // pixel prefetch: the next pixel of a full half (one read in flight)
      if (os == O_PIX && !pf_v && !pf_rq && !o_last && lb_full[o_rh]) begin
        lb_ra <= {o_rh, o_idx[8:0]}; pf_rq <= 1'b1; pf_rt[0] <= 1'b1;
        if (o_idx[8:0] == ow) begin                // the line's last pixel: release the half
          o_clr <= 1'b1; o_clrh <= o_rh; o_rh <= ~o_rh; o_idx <= 10'd0;
          if (o_line == y1 - y0) o_last <= 1'b1; else o_line <= o_line + 9'd1;
        end else o_idx <= o_idx + 10'd1;
      end
    end
  end

  // dirty: a write to VRAM (bus or DMA), the palette or a register the
  // picture depends on (CTRL, window, backdrop, layers, sprites, KEY)
  always_ff @(posedge clk)
    if (rst) dirty <= 1'b1;
    else if ((s_new && we && !s_vram && (adr[11:10] == 2'b01 || adr[11:2] == 10'h000 ||
              (adr[11:2] >= 10'h003 && adr[11:2] <= 10'h00C))) || b_wr_go || dw_v)
      dirty <= 1'b1;
    else if (r_go) dirty <= 1'b0;

  // ====================================================================
  // VRAM DMA: RAM -> VRAM, bursts within aligned 8-word blocks
  // ====================================================================
  logic [VW-1:0] dm_w;
  logic [11:0]   dm_n;                       // words left
  logic [3:0]    dm_b;                       // beats left in this burst
  assign d_busy = m_cyc || dm_n != 12'd0;
  always_ff @(posedge clk) begin
    dw_v <= 1'b0; dma_fin <= 1'b0; dma_bad <= 1'b0;
    if (rst) begin
      m_cyc <= 1'b0; m_stb <= 1'b0; m_cti <= 3'b000; dm_n <= 12'd0;
    end else if (dma_go && !d_busy) begin
      m_adr <= dma_src; dm_w <= dma_dst; dm_n <= dma_len;
      if (dma_len == 12'd0) dma_fin <= 1'b1;
    end else if (!m_cyc && dm_n != 12'd0) begin
      // up to the end of the aligned 8-word block, or what is left (m_adr
      // has moved on to the next word after each beat)
      logic [3:0] room;
      room = 4'd8 - {1'b0, m_adr[4:2]};
      dm_b <= (dm_n < 12'(room)) ? dm_n[3:0] : room;
      m_cyc <= 1'b1; m_stb <= 1'b1;
      m_cti <= ((dm_n < 12'(room)) ? dm_n[3:0] : room) == 4'd1 ? 3'b111 : 3'b010;
    end else if (m_cyc) begin
      if (m_err) begin
        m_cyc <= 1'b0; m_stb <= 1'b0; m_cti <= 3'b000; dm_n <= 12'd0;
        dma_fin <= 1'b1; dma_bad <= 1'b1;
      end else if (m_ack) begin
        dw_v <= 1'b1; dw_a <= dm_w; dw_d <= m_dat;
        dm_w <= dm_w + VW'(1); m_adr <= m_adr + 32'd4;
        dm_n <= dm_n - 12'd1; dm_b <= dm_b - 4'd1;
        if (dm_b == 4'd2) m_cti <= 3'b111;
        if (dm_b == 4'd1) begin
          m_cyc <= 1'b0; m_stb <= 1'b0; m_cti <= 3'b000;
          if (dm_n == 12'd1) dma_fin <= 1'b1;
        end
      end
    end
  end
endmodule
`default_nettype wire
