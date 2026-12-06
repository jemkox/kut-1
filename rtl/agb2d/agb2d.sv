// agb2d.sv — AGB2D, the watch's GBA-style 2D engine (docs/watch1/AGB2D.md).
// The registers keep the GBA's layout so the Gen 3 port's register writes
// stay as they are; the reference model is common/agb2d/agb2d.c, and this
// draws the same pixels.
//
// One line at a time, at the start of each visible line:
//   1. the registers are latched for the line;
//   2. sprites: OAM is scanned in order and each one on the line drawn into
//      the OBJ line (read-modify-write: a pixel goes in only in front of
//      what is there);
//   3. each background into its own line;
//   4. the compositor: windows, the top two layers, palette, blending; out
//      as a pixel stream (px_*), which also clears the OBJ line.
// VRAM (96 KB) is in the PSRAM, read through agb2d_cache; palette, OAM and
// the line buffers are block RAMs. The pixel loop draws a pixel a cycle
// while the map entry and tile word it needs are the ones it read last.
//
// Slave window (byte offsets): 0x0000 the registers (GBA 0x00-0x57),
// 0x1000 palette (1 KB), 0x2000 OAM (1 KB), 0x3000 control:
//   0x3000 RUN (bit 0): the line timing runs
//   0x3004 IRQ_PEND: bit 0 VBlank, 1 HBlank, 2 VCount (write 1 to clear)
//   0x3008 LATE: lines whose drawing had not ended at the next line's start
//   0x300C MAXCYC: the longest drawing, in cycles
// Palette and OAM reads wait while a line is drawn.
`default_nettype none
module agb2d #(
  parameter logic [31:0] VRAM_BASE = 32'h8000_0000,
  parameter int LINE_CYC = 5507,                // 75 MHz / 228 lines / 59.73 Hz
  parameter int HBL_CYC  = 4500                 // HBlank starts here
) (
  input  logic        clk, rst,
  input  logic        stb, we,
  input  logic [13:0] adr,
  input  logic [3:0]  sel,
  input  logic [31:0] dat_w,
  output logic        ack,
  output logic [31:0] dat_r,
  output logic        m_cyc, m_stb,
  output logic [31:0] m_adr,
  output logic [2:0]  m_cti,
  input  logic        m_ack,
  input  logic [31:0] m_dat,
  input  logic        sn_v,                     // a write the PSRAM took
  input  logic [31:0] sn_adr,
  output logic        px_v,
  output logic [7:0]  px_x, px_y,
  output logic [14:0] px_c,
  // the lines for DISP_QSPI's ring (w1_fbq LINE_SRC): RGB565, two pixels a
  // word (the left one in [15:0]), word {line[1:0], x[7:1]}; then the line
  // number once the line is all written
  output logic        lw_v,
  output logic [8:0]  lw_a,
  output logic [31:0] lw_d,
  output logic        ld_v,
  output logic [7:0]  ld_y,
  output logic        irq
);
  // ====================================================================
  // registers
  // ====================================================================
  localparam int NIO = 44;
  logic [15:0] io [NIO];
  logic [15:0] L  [NIO];                        // latched for the line
  logic        run;
  logic [2:0]  pend;
  logic [15:0] late, maxcyc;
  logic [7:0]  vcount;
  logic [12:0] cyc;
  logic        vbl, hbl;
  logic [31:0] refx [2], refy [2];
  logic [31:0] lrefx [2], lrefy [2];            // as they were at the line's start
  logic [1:0]  rl_x, rl_y;                      // reload a reference point

  // a register's read: only those the GBA lets software read back
  // (DISPCNT, BGnCNT, WININ, WINOUT, BLDCNT, BLDALPHA); the rest read 0
  function automatic logic [15:0] rdh(input logic [5:0] k);
    rdh = (k == 6'd0 || (k >= 6'd4 && k <= 6'd7) || k == 6'd36 || k == 6'd37 ||
           k == 6'd40 || k == 6'd41) ? io[k] : 16'd0;
  endfunction
  function automatic logic [31:0] ref28(input logic [15:0] lo, input logic [15:0] hi);
    ref28 = {{4{hi[11]}}, hi[11:0], lo};
  endfunction

  // ====================================================================
  // memories
  // ====================================================================
  // Palette and OAM take halfword and word writes (the GBA ignores byte
  // writes to OAM; to the palette, the port writes halfwords). Whole
  // halfwords only, so each memory is one block RAM wide.
  // The palette twice, 512 halfwords each: the compositor reads two colours
  // a cycle. A word write takes two cycles, a halfword a cycle.
  logic [15:0] pal_a [512], pal_b [512];
  logic [15:0] pal_q, palb_q;
  logic [8:0]  pal_ra, palb_ra, pal_wa;
  logic [15:0] pal_wd;
  logic        pal_we;
  always_ff @(posedge clk) begin
    if (pal_we) pal_a[pal_wa] <= pal_wd;
    pal_q <= pal_a[pal_ra];
  end
  always_ff @(posedge clk) begin
    if (pal_we) pal_b[pal_wa] <= pal_wd;
    palb_q <= pal_b[palb_ra];
  end
  // OAM as two halves: word w is {oam_o[w], oam_e[w]}, so sprite i's word
  // 2i is {attr1, attr0} (one read a sprite in the scan) and 2i + 1 is
  // {attr3, attr2}
  logic [15:0] oam_e [256], oam_o [256];
  logic [15:0] oam_eq, oam_oq;
  logic [7:0]  oam_ra, po_wa;
  logic        oam_we;
  always_ff @(posedge clk) begin
    if (oam_we && sel[1:0] == 2'b11) oam_e[po_wa] <= dat_w[15:0];
    oam_eq <= oam_e[oam_ra];
  end
  always_ff @(posedge clk) begin
    if (oam_we && sel[3:2] == 2'b11) oam_o[po_wa] <= dat_w[31:16];
    oam_oq <= oam_o[oam_ra];
  end
  // background lines: {opaque, index}
  logic [8:0]  bgl0 [256], bgl1 [256], bgl2 [256], bgl3 [256];
  logic [8:0]  bq [4];
  logic [7:0]  b_ra [4];
  logic [7:0]  b_wa;
  logic [8:0]  b_wd;
  logic [3:0]  b_we;
  always_ff @(posedge clk) begin if (b_we[0]) bgl0[b_wa] <= b_wd; bq[0] <= bgl0[b_ra[0]]; end
  always_ff @(posedge clk) begin if (b_we[1]) bgl1[b_wa] <= b_wd; bq[1] <= bgl1[b_ra[1]]; end
  always_ff @(posedge clk) begin if (b_we[2]) bgl2[b_wa] <= b_wd; bq[2] <= bgl2[b_ra[2]]; end
  always_ff @(posedge clk) begin if (b_we[3]) bgl3[b_wa] <= b_wd; bq[3] <= bgl3[b_ra[3]]; end
  // the OBJ line: {win, semi, prio[1:0], opaque, index}; empty = prio 3, not opaque
  logic [12:0] obl [256];
  logic [12:0] o_q, o_wd, ob_wd;
  logic [7:0]  o_ra, o_wa, ob_wa;
  logic        o_we, ob_we;
  always_ff @(posedge clk) begin
    if (ob_we) obl[ob_wa] <= ob_wd;
    o_q <= obl[o_ra];
  end
  localparam logic [12:0] O_EMPTY = 13'b0_0_11_0_00000000;

  // ====================================================================
  // the cache
  // ====================================================================
  logic        c_rq, c_rv, c_ready, c_idle;
  logic [14:0] c_wa, rq_wa;
  logic [31:0] c_rd;
  logic [31:0] sn_off;
  assign sn_off = sn_adr - VRAM_BASE;
  agb2d_cache #(.BASE(VRAM_BASE)) CACHE(
    .clk, .rst, .rq(c_rq), .wa(c_wa), .rv(c_rv), .rd(c_rd), .idle(c_idle),
    .sn_v(sn_v && sn_off < 32'h18000), .sn_wa(sn_off[16:2]),
    .m_cyc, .m_stb, .m_adr, .m_cti, .m_ack, .m_dat, .ready(c_ready));

  // ====================================================================
  // the engine
  // ====================================================================
  typedef enum logic [4:0] {
    E_CLR, E_IDLE, E_OAM0, E_OAM1, E_OAM2, E_PRM0, E_PRM1, E_PRM2, E_PRM3, E_PRM4,
    E_MOD, E_SSET, E_MUL, E_PIX, E_WAIT, E_NEXT, E_BG, E_BGSET, E_REF,
    E_C, E_CD, E_C2, E_C3, E_DONE, E_A2
  } est_t;
  est_t        es, mod_ret;
  logic [7:0]  y;                               // the line being drawn
  logic        busy;
  logic [15:0] rcyc;
  logic [7:0]  clr;

  // the line's registers, by name
  logic [15:0] dc, mos, bldc, blda, bldy, wi, wo;
  assign dc = L[0]; assign mos = L[38]; assign bldc = L[40];
  assign blda = L[41]; assign bldy = L[42];
  assign wi = L[36]; assign wo = L[37];
  logic [3:0] bgen;
  assign bgen = dc[11:8] & (dc[2:0] == 3'd0 ? 4'hF : dc[2:0] == 3'd1 ? 4'h7 :
                            dc[2:0] == 3'd2 ? 4'hC : 4'h0);
  logic [4:0] mbh, mbv, moh, mov;               // mosaic sizes 1-16
  assign mbh = {1'b0, mos[3:0]} + 5'd1;  assign mbv = {1'b0, mos[7:4]} + 5'd1;
  assign moh = {1'b0, mos[11:8]} + 5'd1; assign mov = {1'b0, mos[15:12]} + 5'd1;

  // the modulo unit (mosaic): md_a % md_m, by subtraction
  logic [7:0]  md_a;
  logic [4:0]  md_m;

  // ---- the pixel loop's state ----
  localparam logic [1:0] K_TEXT = 2'd0, K_AFF = 2'd1, K_SPR = 2'd2;
  logic [1:0]  pk;
  logic [1:0]  pn;                              // the background
  logic [8:0]  x, xe;
  logic [8:0]  tx;                              // text: the map x
  logic [8:0]  ty;                              // text: the map y; sprites: the tile y
  logic        w512, h512, c256, wrap;
  logic [4:0]  sb;
  logic [1:0]  cb, asz;
  logic [31:0] fx, fy;                          // affine: map / texture 24.8
  logic [15:0] pa, pc;
  logic [31:0] pamh, pcmh;                      // sprites: the step per mosaic block
  // sprites
  logic [6:0]  i;                               // OAM entry
  logic [15:0] a0, a1, a2;
  logic [15:0] ppa, ppb, ppc, ppd;
  logic [6:0]  sw, sh;                          // size
  logic [1:0]  swl;                             // log2(w / 8)
  logic [7:0]  siy;                             // the line in the sprite box
  logic [8:0]  ixm;                             // the mosaic-held x in the box
  logic [4:0]  mr;                              // x % mosaic in the box
  logic        s_aff, s_dbl, s_mos, s_1d;
  logic [11:0] obud;                            // the sprite time left on the line
  logic [7:0]  s_txn;                           // a normal sprite's tile x, flipped
  logic [9:0]  s_rb;                            // its row's first tile number
  logic [8:0]  sallow;                          // the box pixels paid for
  logic [8:0]  sx;                              // signed
  logic [2:0]  mul_n;
  // the last words read
  logic        mv, tv;
  logic [14:0] mtag, ttag;
  logic [31:0] mw, tw;
  logic        rd_t;                            // the read in flight is a tile word

  // ---- one pixel, combinationally ----
  logic        need_m, need_t, skip, opq, winpx;
  logic [14:0] m_wa, t_wa;
  logic [7:0]  pidx;
  always_comb begin
    logic [16:0] mb, pb;
    logic [15:0] e;
    logic [2:0]  px3, py3;
    logic [9:0]  tile;
    logic [23:0] txs, tys;
    logic [9:0]  ax, ay;
    logic        oob;
    logic [7:0]  tb;
    logic [9:0]  s_tx, s_ty;
    logic [9:0]  t_rc;
    logic [14:0] off;
    need_m = 1'b0; need_t = 1'b0; skip = 1'b0; opq = 1'b0; pidx = 8'd0;
    m_wa = 15'd0; t_wa = 15'd0; winpx = 1'b0;
    mb = 17'd0; pb = 17'd0; e = 16'd0; px3 = 3'd0; py3 = 3'd0; tile = 10'd0;
    txs = 24'd0; tys = 24'd0; ax = 10'd0; ay = 10'd0; oob = 1'b0; tb = 8'd0;
    s_tx = 10'd0; s_ty = 10'd0; t_rc = 10'd0; off = 15'd0;
    case (pk)
      K_TEXT: begin
        mb = {1'b0, sb, 11'd0} + {4'd0, ({1'b0, tx[8]} + (ty[8] ? (w512 ? 2'd2 : 2'd1) : 2'd0)), 11'd0}
           + {6'd0, ty[7:3], tx[7:3], 1'b0};
        m_wa = mb[16:2];
        if (mb[16]) skip = 1'b1;
        else if (!(mv && mtag == m_wa)) need_m = 1'b1;
        else begin
          e = tx[3] ? mw[31:16] : mw[15:0];
          px3 = tx[2:0] ^ {3{e[10]}};
          py3 = ty[2:0] ^ {3{e[11]}};
          if (c256) pb = {1'b0, cb, 14'd0} + {1'b0, e[9:0], 6'd0} + {11'd0, py3, 3'd0} + {14'd0, px3[2], 2'd0};
          else      pb = {1'b0, cb, 14'd0} + {2'b0, e[9:0], 5'd0} + {12'd0, py3, 2'd0};
          t_wa = pb[16:2];
          if (pb[16]) skip = 1'b1;
          else if (!(tv && ttag == t_wa)) need_t = 1'b1;
          else if (c256) begin
            tb = tw[8*px3[1:0] +: 8]; pidx = tb; opq = tb != 8'd0;
          end else begin
            pidx = {e[15:12], tw[4*px3 +: 4]}; opq = tw[4*px3 +: 4] != 4'd0;
          end
        end
      end
      K_AFF: begin
        txs = fx[31:8]; tys = fy[31:8];
        case (asz)
          2'd0: begin oob = txs[23:7] != 0 || tys[23:7] != 0; ax = {3'd0, txs[6:0]}; ay = {3'd0, tys[6:0]}; end
          2'd1: begin oob = txs[23:8] != 0 || tys[23:8] != 0; ax = {2'd0, txs[7:0]}; ay = {2'd0, tys[7:0]}; end
          2'd2: begin oob = txs[23:9] != 0 || tys[23:9] != 0; ax = {1'd0, txs[8:0]}; ay = {1'd0, tys[8:0]}; end
          default: begin oob = txs[23:10] != 0 || tys[23:10] != 0; ax = txs[9:0]; ay = tys[9:0]; end
        endcase
        mb = {1'b0, sb, 11'd0} + ({10'd0, ay[9:3]} << (4 + asz)) + {10'd0, ax[9:3]};
        m_wa = mb[16:2];
        if ((oob && !wrap) || mb[16]) skip = 1'b1;
        else if (!(mv && mtag == m_wa)) need_m = 1'b1;
        else begin
          tile = {2'd0, mw[8*mb[1:0] +: 8]};
          pb = {1'b0, cb, 14'd0} + {1'b0, tile, 6'd0} + {11'd0, ay[2:0], 3'd0} + {14'd0, ax[2:0]};
          t_wa = pb[16:2];
          if (pb[16]) skip = 1'b1;
          else if (!(tv && ttag == t_wa)) need_t = 1'b1;
          else begin
            tb = tw[8*pb[1:0] +: 8]; pidx = tb; opq = tb != 8'd0;
          end
        end
      end
      default: begin                            // sprites
        if (s_aff) begin
          txs = fx[31:8]; tys = fy[31:8];
          oob = $signed(txs) < 0 || $signed(tys) < 0 || txs >= {17'd0, sw} || tys >= {17'd0, sh};
          s_tx = txs[9:0]; s_ty = tys[9:0];
        end else begin
          s_tx = {2'd0, s_txn};                 // flipped already, kept per pixel
          s_ty = {1'b0, ty};
        end
        if (s_aff) begin
          if (s_1d) t_rc = ((({7'd0, s_ty[5:3]}) << swl) + {7'd0, s_tx[5:3]}) << c256;
          else      t_rc = {2'd0, s_ty[5:3], 5'd0} + ({7'd0, s_tx[5:3]} << c256);
          tile = ((s_1d || !c256) ? a2[9:0] : {a2[9:1], 1'b0}) + t_rc;
        end else tile = s_rb + ({7'd0, s_tx[5:3]} << c256);   // the row's base, set per sprite
        if (c256) off = {tile, 5'd0} + {9'd0, s_ty[2:0], s_tx[2:0]};
        else      off = {tile, 5'd0} + {10'd0, s_ty[2:0], s_tx[2:1]};
        t_wa = 15'h4000 + {2'b00, off[14:2]};
        if (oob) skip = 1'b1;
        else if (!(tv && ttag == t_wa)) need_t = 1'b1;
        else if (c256) begin
          tb = tw[8*off[1:0] +: 8]; pidx = tb; opq = tb != 8'd0;
        end else begin
          tb = {4'd0, tw[8*off[1:0] + 4*s_tx[0] +: 4]};
          pidx = {a2[15:12], tb[3:0]}; opq = tb != 8'd0;
        end
        winpx = a0[11:10] == 2'd2;
      end
    endcase
  end

  // ---- the affine sprite set-up's multiplier (E_MUL) ----
  logic        mul_h;                           // the high half of |m1|
  logic [11:0] mul_a, mul_b;
  logic [8:0]  ixh;                             // the held x (E_MUL): before or after it is kept
  logic [20:0] mlo;                             // the low half's product
  logic [23:0] mm_p;
  logic        mm_neg;
  always_comb begin
    logic signed [15:0] m1;
    logic signed [9:0]  m2;
    logic [8:0]  bw, bh;
    logic [15:0] a1_;
    logic [9:0]  a2_;
    bw = s_dbl ? {1'b0, sw, 1'b0} : {2'b0, sw};
    bh = s_dbl ? {1'b0, sh, 1'b0} : {2'b0, sh};
    ixh = mod_ret == E_MUL ? ixm - {1'b0, md_a} : ixm;   // the held x, before or after it is kept
    case (mul_n)
      3'd0: begin m1 = $signed(ppa); m2 = $signed({1'b0, ixh}) - $signed({1'b0, bw[8:1]}); end
      3'd1: begin m1 = $signed(ppb); m2 = $signed({2'b0, siy}) - $signed({1'b0, bh[8:1]}); end
      3'd2: begin m1 = $signed(ppc); m2 = $signed({1'b0, ixh}) - $signed({1'b0, bw[8:1]}); end
      3'd3: begin m1 = $signed(ppd); m2 = $signed({2'b0, siy}) - $signed({1'b0, bh[8:1]}); end
      3'd4: begin m1 = $signed(ppa); m2 = $signed({5'd0, s_mos ? moh : 5'd1}); end
      default: begin m1 = $signed(ppc); m2 = $signed({5'd0, s_mos ? moh : 5'd1}); end
    endcase
    a1_ = m1[15] ? 16'd0 - m1 : m1;             // |m1|; -32768 gives 32768
    a2_ = m2[9] ? 10'd0 - m2 : m2;
    mm_neg = m1[15] ^ m2[9];
    mul_a = mul_h ? {7'd0, a1_[15:11]} : {1'b0, a1_[10:0]};
    mul_b = {2'd0, a2_};
  end
  agb2d_mul12 MM(.a(mul_a), .b(mul_b), .p(mm_p));

  // ---- the sprite RMW stage: read the OBJ line now, write it next cycle ----
  logic        r_v, r_win, r_semi;
  logic [7:0]  r_x, r_idx;
  logic [1:0]  r_prio;
  logic        f_v;                             // the last write, for forwarding
  logic [7:0]  f_x;
  logic [12:0] f_d;
  logic [12:0] r_old, r_new;
  assign ob_we = r_v || o_we;
  assign ob_wa = r_v ? r_x : o_wa;
  assign ob_wd = r_v ? r_new : o_wd;
  always_comb begin
    r_old = (f_v && f_x == r_x) ? f_d : o_q;
    r_new = r_old;
    if (r_win) r_new[12] = 1'b1;
    else if (r_prio < r_old[10:9] || !r_old[8]) r_new = {r_old[12], r_semi, r_prio, 1'b1, r_idx};
  end

  // ---- the compositor: a pixel a cycle ----
  // stage 0: the lines are read at cx (cxm for mosaic backgrounds);
  // stage 1 (c1_*): the window and the top two layers, the two palette reads;
  // stage 2 (c2_*): the colours, blending, out
  logic [7:0]  cx;                              // the pixel being read
  logic [4:0]  cm;                              // cx % mosaic
  logic [7:0]  cxm;                             // cx held by mosaic
  logic        c1_v, c15_v, c2_v;
  logic [7:0]  c1_x, c15_x, c2_x;
  logic        c1_in0, c1_in1;                  // cx inside window 0 / 1 (from stage 0)
  // stage 1 only registers the line buffers' outputs (block RAM outputs are
  // slow on the GW5A); stage 1b chooses from the registers
  logic        c1b_v, c1b_in0, c1b_in1;
  logic [7:0]  c1b_x;
  logic [8:0]  rb_q [4];
  logic [12:0] ro_q;
  logic [2:0]  q_top, q_sec;                    // stage 1's choice, registered for the reads
  logic [5:0]  q_mask;
  logic        q_semi;
  logic [8:0]  q_ti, q_si;
  logic [2:0]  ctop, csec;
  logic [5:0]  cmask;
  logic        csemi;
  logic [14:0] ct, cs;
  logic [14:0] cout;
  // the window, the top two layers, from the lines read at stage 0
  logic [5:0]  w_mask;
  logic [2:0]  w_top, w_sec;
  logic [8:0]  w_ti, w_si;
  // stage 0: the windows at cx
  logic s0_in0, s0_in1;
  always_comb begin
    logic [7:0] x1, x2, y1, y2;
    x1 = L[32][15:8]; x2 = L[32][7:0];
    y1 = L[34][15:8]; y2 = L[34][7:0];
    if (x2 > 8'd240 || x1 > x2) x2 = 8'd240;
    if (y2 > 8'd160 || y1 > y2) y2 = 8'd160;
    s0_in0 = cx >= x1 && cx < x2 && y >= y1 && y < y2;
    x1 = L[33][15:8]; x2 = L[33][7:0];
    y1 = L[35][15:8]; y2 = L[35][7:0];
    if (x2 > 8'd240 || x1 > x2) x2 = 8'd240;
    if (y2 > 8'd160 || y1 > y2) y2 = 8'd160;
    s0_in1 = cx >= x1 && cx < x2 && y >= y1 && y < y2;
  end
  // stage 1: the window's layers, the top two
  always_comb begin
    logic [1:0] tp, sp, p;
    w_mask = 6'h3F;
    if (dc[15:13] != 3'd0) begin
      if (dc[13] && c1b_in0)              w_mask = wi[5:0];
      else if (dc[14] && c1b_in1)         w_mask = wi[13:8];
      else if (dc[15] && dc[12] && ro_q[12]) w_mask = wo[13:8];
      else                                w_mask = wo[5:0];
    end
    w_top = 3'd5; w_sec = 3'd5; tp = 2'd3; sp = 2'd3;
    w_ti = 9'd0; w_si = 9'd0;
    // "none yet" is priority 4: kept as tp/sp = 3 with the layer 5 test
    if (w_mask[4] && ro_q[8]) begin
      w_top = 3'd4; tp = ro_q[10:9]; w_ti = {1'b1, ro_q[7:0]};
    end
    for (int n = 0; n < 4; n++) begin
      p = L[4 + n][1:0];
      if (bgen[n] && w_mask[n] && rb_q[n][8]) begin
        if (w_top == 3'd5 || p < tp) begin
          w_sec = w_top; sp = tp; w_si = w_ti;
          w_top = 3'(n); tp = p; w_ti = {1'b0, rb_q[n][7:0]};
        end else if (w_sec == 3'd5 || p < sp) begin
          w_sec = 3'(n); sp = p; w_si = {1'b0, rb_q[n][7:0]};
        end
      end
    end
  end

  // Every effect is one sum a channel, (a m1 + b m2 + k) >> 4, on two DSPs:
  //   none: a 16;  alpha: a EVA + b EVB (clamped at 31);
  //   brighten: a (16 - EY) + 31 EY  (= a + ((31 - a) EY >> 4));
  //   darken:   a (16 - EY) + 15     (= a - (a EY >> 4))
  logic [4:0] eva, evb, evy;
  assign eva = blda[4:0] > 5'd16 ? 5'd16 : blda[4:0];
  assign evb = blda[12:8] > 5'd16 ? 5'd16 : blda[12:8];
  assign evy = bldy[4:0] > 5'd16 ? 5'd16 : bldy[4:0];
  logic [1:0]  fx_m;                            // 0 none, 1 alpha, 2 brighten, 3 darken
  logic [4:0]  bm1, bm2;
  always_comb begin
    fx_m = 2'd0;
    if (cmask[5]) begin
      if (ctop == 3'd4 && csemi && bldc[8 + csec]) fx_m = 2'd1;
      else if (bldc[ctop]) case (bldc[7:6])
        2'd1: if (bldc[8 + csec]) fx_m = 2'd1;
        2'd2: fx_m = 2'd2;
        2'd3: fx_m = 2'd3;
        default: ;
      endcase
    end
    bm1 = fx_m == 2'd0 ? 5'd16 : fx_m == 2'd1 ? eva : 5'd16 - evy;
    bm2 = fx_m == 2'd1 ? evb : fx_m == 2'd2 ? evy : 5'd0;
  end
  for (genvar k = 0; k < 3; k++) begin : g_blend
    logic [23:0] p1, p2;
    logic [10:0] sum;
    agb2d_mul12 MA(.a({7'd0, ct[5*k +: 5]}), .b({7'd0, bm1}), .p(p1));
    agb2d_mul12 MB(.a({7'd0, fx_m == 2'd2 ? 5'd31 : cs[5*k +: 5]}), .b({7'd0, bm2}), .p(p2));
    assign sum = (p1[10:0] + p2[10:0] + (fx_m == 2'd3 ? 11'd15 : 11'd0)) >> 4;
    assign cout[5*k +: 5] = dc[7] ? 5'd31 : sum > 11'd31 ? 5'd31 : sum[4:0];
  end

  assign ct = pal_q[14:0];
  assign cs = palb_q[14:0];

  // ---- memory read addresses ----
  logic [7:0]  po_a;                            // a palette / OAM read by the CPU
  always_comb begin
    oam_ra = po_a;
    pal_ra = c15_v ? q_ti : {po_a, 1'b0};
    palb_ra = c15_v ? q_si : {po_a, 1'b1};
    for (int n = 0; n < 4; n++) b_ra[n] = L[4 + n][6] ? cxm : cx;
    o_ra = es == E_C ? cx : x[7:0];
    case (es)
      E_OAM0: oam_ra = {i, 1'b0};
      E_OAM1: oam_ra = {i + 7'd1, 1'b0};        // the next, read while this one is looked at
      E_OAM2: oam_ra = {i, 1'b1};               // attr2 of the one drawn
      E_PRM0: oam_ra = {a1[13:9], 3'd1};        // attr3 of sprites 4g .. 4g + 3
      E_PRM1: oam_ra = {a1[13:9], 3'd3};
      E_PRM2: oam_ra = {a1[13:9], 3'd5};
      E_PRM3: oam_ra = {a1[13:9], 3'd7};
      default: ;
    endcase
  end

  // ---- the engine FSM ----
  logic line_go;                                // from the timing
  assign c_rq = es == E_PIX && x != xe && (need_m || need_t) && c_idle;
  assign c_wa = need_m ? m_wa : t_wa;
  always_ff @(posedge clk) begin
    b_we <= 4'd0;
    o_we <= 1'b0;
    px_v <= 1'b0;
    f_v  <= 1'b0;
    r_v  <= 1'b0;
    // the RMW stage writes this cycle (combinationally); keep it for forwarding
    if (r_v) begin
      f_v <= 1'b1; f_x <= r_x; f_d <= r_new;
    end
    if (busy) rcyc <= rcyc + 16'd1;
    // the compositor's stage 1 clears the OBJ line behind it; stage 2 is out
    if (c1_v) begin o_we <= 1'b1; o_wa <= c1_x; o_wd <= O_EMPTY; end
    if (c2_v) begin px_v <= 1'b1; px_x <= c2_x; px_y <= y; px_c <= cout; end
    // the ring: a word every second pixel, the line number after the last
    lw_v <= 1'b0; ld_v <= 1'b0;
    if (c2_v) begin
      logic [15:0] rgb;
      rgb = {cout[4:0], cout[9:5], cout[9], cout[14:10]};
      if (!c2_x[0]) lw_d[15:0] <= rgb;
      else begin lw_v <= 1'b1; lw_a <= {y[1:0], c2_x[7:1]}; lw_d[31:16] <= rgb; end
    end
    if (es == E_DONE) begin ld_v <= 1'b1; ld_y <= y; end
    if (rst) begin
      es <= E_CLR; clr <= 8'd0; busy <= 1'b0; maxcyc <= 16'd0;
      mv <= 1'b0; tv <= 1'b0; mul_n <= 3'd0; mul_h <= 1'b0;
    end else case (es)
      E_CLR: begin
        o_we <= 1'b1; o_wa <= clr; o_wd <= O_EMPTY;
        clr <= clr + 8'd1;
        if (clr == 8'd255) es <= E_IDLE;
      end
      E_IDLE: if (line_go && c_ready) begin
        for (int k = 0; k < NIO; k++) L[k] <= io[k];
        for (int b = 0; b < 2; b++) begin lrefx[b] <= refx[b]; lrefy[b] <= refy[b]; end
        y <= vcount;
        busy <= 1'b1; rcyc <= 16'd0;
        i <= 7'd0;
        mv <= 1'b0; tv <= 1'b0;
        es <= io[0][12] ? E_OAM0 : E_BG;
        pn <= 2'd0;
        obud <= io[0][5] ? 12'd954 : 12'd1210;
      end
      // ---------------- sprites ----------------
      E_OAM0: es <= E_OAM1;
      // sprite i in oam_q (i + 1 is being read): drawn, or the next
      E_OAM1: begin
        logic [6:0]  w, h;
        logic [7:0]  iy;
        logic [8:0]  bw;
        logic        aff, dbl;
        logic [15:0] q0, q1;
        logic [11:0] cost, allow;
        q0 = oam_eq; q1 = oam_oq;
        a0 <= q0; a1 <= q1;
        aff = q0[8]; dbl = aff && q0[9];
        case ({q0[15:14], q1[15:14]})
          4'b00_00: begin w = 7'd8;  h = 7'd8;  end
          4'b00_01: begin w = 7'd16; h = 7'd16; end
          4'b00_10: begin w = 7'd32; h = 7'd32; end
          4'b00_11: begin w = 7'd64; h = 7'd64; end
          4'b01_00: begin w = 7'd16; h = 7'd8;  end
          4'b01_01: begin w = 7'd32; h = 7'd8;  end
          4'b01_10: begin w = 7'd32; h = 7'd16; end
          4'b01_11: begin w = 7'd64; h = 7'd32; end
          4'b10_00: begin w = 7'd8;  h = 7'd16; end
          4'b10_01: begin w = 7'd8;  h = 7'd32; end
          4'b10_10: begin w = 7'd16; h = 7'd32; end
          default:  begin w = 7'd32; h = 7'd64; end
        endcase
        sw <= w; sh <= h;
        swl <= w == 7'd8 ? 2'd0 : w == 7'd16 ? 2'd1 : w == 7'd32 ? 2'd2 : 2'd3;
        s_aff <= aff; s_dbl <= dbl; s_mos <= q0[12]; s_1d <= L[0][6]; c256 <= q0[13];
        iy = y - q0[7:0];
        siy <= iy;
        sx <= q1[8:0];
        // the GBA's sprite time: a normal sprite costs its width, an
        // affine one 10 + 2 x its box; what is left of it is drawn
        bw = dbl ? {1'b0, w, 1'b0} : {2'b0, w};
        cost = aff ? 12'd10 + {2'b0, bw, 1'b0} : {3'b0, bw};
        allow = aff ? (obud > 12'd10 ? (obud - 12'd10) >> 1 : 12'd0) : obud;
        sallow <= allow < {3'b0, bw} ? allow[8:0] : bw;
        if ((!aff && q0[9]) || q0[11:10] == 2'd3 || q0[15:14] == 2'd3 ||
            {1'b0, iy} >= (dbl ? {1'b0, h, 1'b0} : {2'b0, h})) begin
          // not on the line: the next (already being read)
          i <= i + 7'd1;
          if (i == 7'd127) begin es <= E_BG; pn <= 2'd0; end
        end else begin
          obud <= obud > cost ? obud - cost : 12'd0;
          es <= E_OAM2;
        end
      end
      E_OAM2: es <= E_A2;
      E_A2: begin
        a2 <= oam_eq;
        if (s_aff) es <= E_PRM0;
        else begin
          md_a <= siy; md_m <= a0[12] ? mov : 5'd1; mod_ret <= E_SSET; es <= E_MOD;
        end
      end
      E_PRM0: es <= E_PRM1;
      E_PRM1: begin ppa <= oam_oq; es <= E_PRM2; end
      E_PRM2: begin ppb <= oam_oq; es <= E_PRM3; end
      E_PRM3: begin ppc <= oam_oq; es <= E_PRM4; end
      E_PRM4: begin
        ppd <= oam_oq;
        md_a <= siy; md_m <= s_mos ? mov : 5'd1; mod_ret <= E_SSET; es <= E_MOD;
      end
      // md_a % md_m into md_a, then mod_ret
      E_MOD:
        if (md_m == 5'd1) begin md_a <= 8'd0; es <= mod_ret; end
        else if ({3'd0, md_a} >= {md_m, 3'd0}) md_a <= md_a - {md_m[4:0], 3'd0};
        else if (md_a >= {3'd0, md_m}) md_a <= md_a - {3'd0, md_m};
        else es <= mod_ret;
      // the sprite's line known (siy - md_a): its x range, then the start
      E_SSET: begin
        logic [7:0] iy;
        logic [8:0] bw, x0;
        if (mod_ret == E_SSET) begin
          iy = siy - md_a;
          siy <= iy;
          ty <= {1'b0, a1[13] && !s_aff ? {1'b0, sh} - 8'd1 - iy : iy};
          bw = s_dbl ? {1'b0, sw, 1'b0} : {2'b0, sw};
          // the first pixel on screen: x0 in the box, then its mosaic block
          x0 = sx[8] ? 9'd0 - sx : 9'd0;
          x <= sx[8] ? 9'd0 : sx;
          xe <= sx[8] ? sallow - x0 : ({1'b0, sx[7:0]} + sallow > 9'd240 ? 9'd240 : {1'b0, sx[7:0]} + sallow);
          if (sx[8] && x0 >= sallow) es <= E_NEXT;
          else if (!sx[8] && sx[7:0] >= 8'd240) es <= E_NEXT;
          else begin
            ixm <= x0;
            md_a <= x0[7:0]; md_m <= s_mos ? moh : 5'd1; mod_ret <= E_MUL; es <= E_MOD;
          end
        end
      end
      // ixm % mosaic in md_a: hold ixm at its block; affine: six products
      // six products on one DSP, each in two halves (|m1| is 16 bits):
      // the low 11 bits of |m1| first, then the high 5 and the sum, signed
      E_MUL: begin
        logic signed [31:0] mul_r, tot;
        if (mul_n == 3'd0 && mod_ret == E_MUL) begin
          mr <= md_a[4:0];
          ixm <= ixm - {1'b0, md_a};
          mod_ret <= E_PIX;                     // (marks the hold done)
        end
        if (!mul_h) mlo <= mm_p[20:0];
        tot = $signed({6'd0, mm_p[14:0], 11'd0} + {11'd0, mlo});
        mul_r = mm_neg ? -tot : tot;
        if (mul_h) case (mul_n)
          3'd0: fx <= mul_r + {18'd0, sw[6:1], 8'd0};
          3'd1: fx <= fx + mul_r;
          3'd2: fy <= mul_r + {18'd0, sh[6:1], 8'd0};
          3'd3: fy <= fy + mul_r;
          3'd4: pamh <= mul_r;
          default: pcmh <= mul_r;
        endcase
        if (!s_aff) begin
          // a normal sprite's row: its first tile and the flipped x
          s_txn <= a1[12] ? {1'b0, sw} - 8'd1 - ixh[7:0] : ixh[7:0];
          s_rb <= ((s_1d || !c256) ? a2[9:0] : {a2[9:1], 1'b0}) +
                  (s_1d ? ({7'd0, ty[5:3]} << swl) << c256 : {2'd0, ty[5:3], 5'd0});
        end
        if (!s_aff || (mul_n == 3'd5 && mul_h)) begin
          mul_n <= 3'd0; mul_h <= 1'b0; pk <= K_SPR; tv <= 1'b0; es <= E_PIX;
        end else begin
          mul_h <= !mul_h;
          if (mul_h) mul_n <= mul_n + 3'd1;
        end
      end
      // ---------------- backgrounds ----------------
      E_BG:
        if (pn == 2'd3 && !bgen[3]) es <= E_REF;
        else if (!bgen[pn]) pn <= pn + 2'd1;
        else begin
          logic [15:0] cnt;
          cnt = L[4 + pn];
          sb <= cnt[12:8]; cb <= cnt[3:2]; c256 <= cnt[7]; wrap <= cnt[13]; asz <= cnt[15:14];
          w512 <= cnt[14]; h512 <= cnt[15];
          mv <= 1'b0; tv <= 1'b0;
          x <= 9'd0; xe <= 9'd240;
          if (pn >= 2'd2 && dc[2:0] != 3'd0) begin
            pk <= K_AFF;
            fx <= lrefx[pn[0]]; fy <= lrefy[pn[0]];
            pa <= L[(pn[0] ? 24 : 16)];
            pc <= L[((pn[0] ? 24 : 16)) + 2];
            es <= E_PIX;
          end else begin
            pk <= K_TEXT;
            md_a <= y; md_m <= cnt[6] ? mbv : 5'd1; mod_ret <= E_BGSET; es <= E_MOD;
          end
        end
      E_BGSET: begin
        logic [15:0] cnt;
        logic [8:0]  hofs, vofs, yy;
        cnt = L[4 + pn];
        hofs = L[8 + 2 * pn][8:0];
        vofs = L[8 + 2 * pn + 1][8:0];
        yy = {1'b0, y - md_a} + vofs;
        ty <= {cnt[15] & yy[8], yy[7:0]};
        tx <= {cnt[14] & hofs[8], hofs[7:0]};
        es <= E_PIX;
      end
      // ---------------- the pixel loop ----------------
      E_PIX:
        if (x == xe) begin
          if (pk == K_SPR) es <= E_NEXT;
          else if (pn == 2'd3) es <= E_REF;
          else begin pn <= pn + 2'd1; es <= E_BG; end
        end else if (need_m || need_t) begin
          if (c_idle) begin
            rq_wa <= c_wa; rd_t <= !need_m;
            es <= E_WAIT;
          end
        end else begin
          if (pk == K_SPR) begin
            if (!skip && opq) begin
              r_v <= 1'b1; r_x <= x[7:0]; r_idx <= pidx; r_prio <= a2[11:10];
              r_win <= winpx; r_semi <= a0[11:10] == 2'd1;
            end
            if (mr == md_m - 5'd1 || md_m == 5'd1) begin
              mr <= 5'd0; ixm <= ixm + {4'd0, md_m}; fx <= fx + pamh; fy <= fy + pcmh;
              s_txn <= a1[12] ? s_txn - {3'd0, md_m} : s_txn + {3'd0, md_m};
            end else mr <= mr + 5'd1;
          end else begin
            b_we[pn] <= 1'b1; b_wa <= x[7:0]; b_wd <= {opq && !skip, pidx};
            tx <= {w512 & (tx[8] ^ &tx[7:0]), tx[7:0] + 8'd1};
            fx <= fx + {{16{pa[15]}}, pa};
            fy <= fy + {{16{pc[15]}}, pc};
          end
          x <= x + 9'd1;
        end
      E_WAIT: if (c_rv) begin
        if (rd_t) begin tv <= 1'b1; ttag <= rq_wa; tw <= c_rd; end
        else begin mv <= 1'b1; mtag <= rq_wa; mw <= c_rd; end
        es <= E_PIX;
      end
      E_NEXT: begin
        i <= i + 7'd1;
        es <= i == 7'd127 || obud == 12'd0 ? E_BG : E_OAM0;
        pn <= 2'd0;
      end
      // ---------------- the end of the drawing ----------------
      E_REF: begin
        cx <= 8'd0; cm <= 5'd0; cxm <= 8'd0;
        es <= E_C;
      end
      // stage 0: a pixel's lines are read each cycle
      E_C: begin
        cx <= cx + 8'd1;
        if (cm == mbh - 5'd1) begin cm <= 5'd0; cxm <= cx + 8'd1; end
        else cm <= cm + 5'd1;
        if (cx == 8'd239) es <= E_CD;
      end
      E_CD: if (!c1_v && !c1b_v && !c15_v && !c2_v) es <= E_DONE;  // the last pixels out
      E_DONE: begin
        busy <= 1'b0;
        if (rcyc > maxcyc) maxcyc <= rcyc;
        es <= E_IDLE;
      end
      default: es <= E_IDLE;
    endcase
  end
  // the palette words for the top (read in C1) and the second (in C2)
  // stages 1 and 2
  always_ff @(posedge clk) begin
    c1_v <= !rst && es == E_C;
    c1_x <= cx;
    c1_in0 <= s0_in0; c1_in1 <= s0_in1;
    c1b_v <= c1_v;
    c1b_x <= c1_x;
    c15_x <= c1b_x;
    c1b_in0 <= c1_in0; c1b_in1 <= c1_in1;
    for (int n = 0; n < 4; n++) rb_q[n] <= bq[n];
    ro_q <= o_q;
    c15_v <= c1b_v;
    c2_v <= c15_v;
    c2_x <= c15_x;
    if (c1b_v) begin
      q_top <= w_top; q_sec <= w_sec; q_mask <= w_mask; q_semi <= ro_q[11];
      q_ti <= w_ti; q_si <= w_si;
    end
    if (c15_v) begin
      ctop <= q_top; csec <= q_sec; cmask <= q_mask; csemi <= q_semi;
    end
  end

  // ====================================================================
  // timing, interrupts, the slave port
  // ====================================================================
  assign vbl = vcount >= 8'd160 && vcount != 8'd227;
  // a visible line whose drawing cannot start: the last one is still going
  logic drop;
  assign drop = run && cyc == 13'd0 && vcount < 8'd160 && (busy || es != E_IDLE);
  // HBlank: at HBL_CYC, or once the line is drawn if that is later
  logic hbl_now;
  assign hbl_now = run && !hbl && cyc >= 13'(HBL_CYC) && (vcount >= 8'd160 || (!busy && es == E_IDLE));
  assign line_go = run && cyc == 13'd0 && vcount < 8'd160;
  assign irq = |pend;

  // a palette / OAM read waits for a cycle with no line being drawn: the
  // address goes out (po_go), the word comes the next cycle
  logic po_pend, po_oam, po_go, po_q;
  logic dstep;                                  // a dropped line's step is due
  logic pw2;                                    // a palette word's second half is due
  assign po_go = po_pend && !po_q && es == E_IDLE && !line_go;
  always_ff @(posedge clk) begin
    ack <= 1'b0;
    pal_we <= 1'b0; oam_we <= 1'b0;
    // a palette word's second halfword, the cycle after the first
    if (pw2) begin
      pw2 <= 1'b0;
      pal_we <= 1'b1; pal_wa <= {po_wa, 1'b1}; pal_wd <= dat_w[31:16];
      ack <= 1'b1;
    end
    rl_x <= 2'd0; rl_y <= 2'd0;
    if (rst) begin
      run <= 1'b0; pend <= 3'd0; late <= 16'd0;
      vcount <= 8'd227; cyc <= 13'd0; hbl <= 1'b0;
      po_pend <= 1'b0; pw2 <= 1'b0; dstep <= 1'b0;
      for (int k = 0; k < NIO; k++) io[k] <= 16'd0;
    end else begin
      // the line timing
      if (run) begin
        if (cyc == 13'(LINE_CYC - 1)) begin
          cyc <= 13'd0;
          vcount <= vcount == 8'd227 ? 8'd0 : vcount + 8'd1;
        end else cyc <= cyc + 13'd1;
        if (cyc == 13'd0) begin
          if (vcount == 8'd160) begin
            if (io[2][3]) pend[0] <= 1'b1;
            for (int b = 0; b < 2; b++) begin
              refx[b] <= ref28(io[(b ? 28 : 20)], io[((b ? 28 : 20)) + 1]);
              refy[b] <= ref28(io[(b ? 30 : 22)], io[((b ? 30 : 22)) + 1]);
            end
          end
          if (vcount == io[2][15:8] && io[2][5]) pend[2] <= 1'b1;
          if (drop) late <= late + 16'd1;
        end
        if (cyc == 13'(LINE_CYC - 1)) hbl <= 1'b0;
        else if (hbl_now) begin
          hbl <= 1'b1;
          if (io[2][4]) pend[1] <= 1'b1;
        end
      end
      // the reference points step once a visible line: after the line's
      // backgrounds, or for a dropped line (not drawn in time) on the next
      // cycle that is not that step (one adder each); a write reloads them
      if (drop) dstep <= 1'b1;
      else if (es != E_REF) dstep <= 1'b0;
      for (int b = 0; b < 2; b++) begin
        logic [15:0] px_, py_;
        px_ = es == E_REF ? L[(b ? 24 : 16) + 1] : io[(b ? 24 : 16) + 1];
        py_ = es == E_REF ? L[(b ? 24 : 16) + 3] : io[(b ? 24 : 16) + 3];
        if (es == E_REF || dstep) begin
          refx[b] <= refx[b] + {{16{px_[15]}}, px_};
          refy[b] <= refy[b] + {{16{py_[15]}}, py_};
        end
      end
      for (int b = 0; b < 2; b++) begin
        if (rl_x[b]) refx[b] <= ref28(io[(b ? 28 : 20)], io[((b ? 28 : 20)) + 1]);
        if (rl_y[b]) refy[b] <= ref28(io[(b ? 30 : 22)], io[((b ? 30 : 22)) + 1]);
      end
      // the slave
      if (stb && !ack && !po_pend && !pw2) begin
        case (adr[13:12])
          2'd0: begin
            if (we) begin
              for (int h = 0; h < 2; h++) begin
                logic [5:0] k;
                k = {adr[6:2], 1'(h)};
                if (k < 6'(NIO) && k != 6'd3 && sel[2*h +: 2] != 2'b00) begin
                  for (int b = 0; b < 2; b++)
                    if (sel[2*h + b]) io[k][8*b +: 8] <= dat_w[16*h + 8*b +: 8];
                  if (k == 6'h14 || k == 6'h15) rl_x[0] <= 1'b1;
                  if (k == 6'h16 || k == 6'h17) rl_y[0] <= 1'b1;
                  if (k == 6'h1C || k == 6'h1D) rl_x[1] <= 1'b1;
                  if (k == 6'h1E || k == 6'h1F) rl_y[1] <= 1'b1;
                end
              end
            end
            ack <= 1'b1;
            if (adr[6:2] == 5'd1) dat_r <= {8'd0, vcount, io[2][15:3], vcount == io[2][15:8], hbl, vbl};
            else dat_r <= {rdh({adr[6:2], 1'b1}), rdh({adr[6:2], 1'b0})};
          end
          2'd1, 2'd2: begin
            if (we) begin
              if (adr[13:12] == 2'd2) begin oam_we <= 1'b1; ack <= 1'b1; end
              else if (sel[1:0] != 2'b00) begin
                pal_we <= 1'b1; pal_wa <= {adr[9:2], 1'b0}; pal_wd <= dat_w[15:0];
                if (sel[3:2] != 2'b00) pw2 <= 1'b1; else ack <= 1'b1;
              end else begin
                pal_we <= 1'b1; pal_wa <= {adr[9:2], 1'b1}; pal_wd <= dat_w[31:16];
                ack <= 1'b1;
              end
            end else begin
              po_pend <= 1'b1; po_oam <= adr[13]; po_a <= adr[9:2];
            end
          end
          default: begin
            if (we) case (adr[3:2])
              2'd0: if (sel[0]) run <= dat_w[0];
              2'd1: pend <= pend & ~dat_w[2:0];
              default: ;
            endcase
            ack <= 1'b1;
            case (adr[3:2])
              2'd0: dat_r <= {31'd0, run};
              2'd1: dat_r <= {29'd0, pend};
              2'd2: dat_r <= {16'd0, late};
              default: dat_r <= {16'd0, maxcyc};
            endcase
          end
        endcase
      end
      // the read's word, one cycle after its address went out
      if (po_q) begin
        ack <= 1'b1; po_pend <= 1'b0;
        dat_r <= po_oam ? {oam_oq, oam_eq} : {palb_q, pal_q};
      end
    end
  end
  always_ff @(posedge clk) po_q <= !rst && po_go;
  assign po_wa = adr[9:2];
endmodule
`default_nettype wire
