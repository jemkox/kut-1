// w1_core.sv — Watch 1 v2 CPU: 7-stage in-order RV32IM_Zicsr_Zifencei,
// machine mode only, built to close timing at 75 MHz on the GW5A-25.
//
//   F1 F2 | D | X | M1 | M2 (commit) | W
//
// * F1/F2: w1_fetch (I$). D: decode (ctrl.sv), register file output,
//   forwarding selects and the load-use stall for the next X, JAL redirect.
// * X: ALU, branches and JALR (registered redirect: fetch restarts next
//   cycle), address adder straight into the D$ RAM address, multiply/divide
//   (mdiu_gw5a, X waits).
// * M1: D$ tag compare; aligned loads that hit and do not overlap a store in
//   M2/W finish here; aligned stores that hit merge their bytes. Anything
//   else (miss, cross-word, uncached I/O, store overlap) is flagged "slow".
// * M2 is the commit point: exceptions and interrupts are taken here, CSR
//   instructions execute here and refetch (serializing), stores enter the
//   write buffer and the D$ here, and a sequencer handles every slow access
//   (lookup, refill, I/O, bus errors -> access faults). Every stall comes
//   from registered state.
// * W: register file write, retire trace (same format as top_pipe).
// Misaligned loads and stores are done in hardware (cross-word ones take the
// slow path), as in the v1 core and the ISS.
`default_nettype none
module w1_core #(
  parameter logic [31:0] RESET_PC = 32'h0001_0000,
  parameter bit          SOC      = 1'b1,   // 1: SoC map (only RAM and boot ROM cacheable), WFI sleeps
                                            // 0: simulation map (CLINT 0x0200_xxxx and
                                            //    the UART page 0x1xxx_xxxx uncached)
  parameter int          DLINES   = 256,
  parameter int          ILINES   = 256,
  parameter logic [31:0] RAM_BYTES = 32'h0400_0000
) (
  input  logic        clk,
  input  logic        rst,
  // Wishbone master (caches and I/O)
  output logic        wb_cyc, wb_stb, wb_we,
  output logic [31:0] wb_adr, wb_dat_o,
  output logic [3:0]  wb_sel,
  output logic [2:0]  wb_cti,
  input  logic        wb_ack, wb_err,
  input  logic [31:0] wb_dat_i,
  // interrupts (machine timer, software, external) and the cycle-model hooks
  input  logic        mtip, msip, meip,
  input  logic [63:0] time_in,              // mtime for the time CSR (0 if not wired)
  output logic        retire,               // an instruction commits this cycle
  output logic        sleep,                // a WFI is waiting for an interrupt
  output logic [7:0][31:0] hpm,             // event counters (mhpmcounter3..10)
  output logic        halt,                 // test-halt CSR 0x3ff written (registered)
  // retire trace (W stage), as top_pipe's ex_* ports
  output logic        tr_valid,
  output logic [31:0] tr_pc, tr_insn, tr_wv, tr_sa, tr_sd,
  output logic [4:0]  tr_rd,
  output logic        tr_wben, tr_st,
  output logic [3:0]  tr_sbe
);
  localparam int IW  = $clog2(DLINES);
  localparam int TW  = 32 - IW - 5;
  /* verilator lint_off UNUSEDSIGNAL */
  // ITCM / DTCM: 2^TCM_AW words each in a 16 KB window (contract §4: SoC map;
  // the bare test harness, whose RAM starts at 0, puts them at 0x2000_0000)
  localparam int          TCM_AW    = 11;
  localparam logic [31:0] ITCM_BASE = SOC ? 32'h0002_0000 : 32'h2000_0000;
  localparam logic [31:0] DTCM_BASE = SOC ? 32'h0003_0000 : 32'h2001_0000;
  function automatic logic tcm_win(input logic [31:0] a);
    tcm_win = a[31:14] == ITCM_BASE[31:14] || a[31:14] == DTCM_BASE[31:14];
  endfunction
  function automatic logic ram_win(input logic [31:0] a);
    ram_win = a[31:27] == 5'b10000 && {5'b0, a[26:0]} < RAM_BYTES;
  endfunction
  function automatic logic cacheable_rd(input logic [31:0] a);
    if (SOC) cacheable_rd = ram_win(a) || (a[31:14] == 18'h0004 && a[13:12] != 2'b11);
    else     cacheable_rd = !(a[31:16] == 16'h0200 || a[31:28] == 4'h1 || tcm_win(a));
  endfunction
  function automatic logic cacheable_wr(input logic [31:0] a);
    if (SOC) cacheable_wr = ram_win(a);
    else     cacheable_wr = !(a[31:16] == 16'h0200 || a[31:28] == 4'h1 || tcm_win(a));
  endfunction
  /* verilator lint_on UNUSEDSIGNAL */

  // ====================================================================
  // stall and redirect control (all inputs registered state)
  // ====================================================================
  logic stall_m2, stall_x, stall_d;         // freeze up to M2 / X / D
  logic adv_m2, adv_x, adv_d;               // the stage passes its instruction on
  logic kill_m2, kill_m1, kill_x, kill_d;   // redirect decided in this stage now
  // registered redirects, one target register per source, each loaded every
  // cycle; only the 1-bit flags depend on the branch outcome
  logic        rq_m2, rq_m1, rq_m1t, rq_d, redir_q;
  logic [31:0] rpc_m2, rpc_m1t, rpc_m1n, rpc_d, redir_pc_q;
  assign redir_q    = rq_m2 || rq_m1 || rq_d;
  assign redir_pc_q = rq_m2 ? rpc_m2 : rq_m1 ? (rq_m1t ? rpc_m1t : rpc_m1n) : rpc_d;
  // GShare history to restart with: the redirecting instruction's own
  // snapshot, plus its outcome if it is a branch
`ifdef GS_GH
  localparam int GH = `GS_GH;               // (simulation experiments)
`else
  localparam int GH = 13;                   // 8192 counters: one BSRAM per copy
`endif
  logic [GH-1:0] rgh_m2, rgh_m1, rgh_d, redir_ghr_q, fe_ghr;
  assign redir_ghr_q = rq_m2 ? rgh_m2 : rq_m1 ? rgh_m1 : rgh_d;
  logic          pt_wr;
  logic [GH-1:0] pt_widx, f2_pidx;
  logic [1:0]    pt_wctr, f2_pctr;

  // ====================================================================
  // fetch
  // ====================================================================
  logic        f2_ok, f2_fault, f2_pt, fe_imiss, f2_bh, f2_povr, d_povr;
  logic [1:0]  f2_bc, f2_bch;
  logic [31:0] f2_ptgt;
  // predictor training (registered from X)
  logic        bu_en, bu_inval, bu_taken, ras_push, ras_pop, bu_hit;
  logic [1:0]  bu_oc, bu_och;
  logic        bu_gs;
  logic [31:0] bu_pc, bu_tgt, ras_val;
  logic [1:0]  bu_type;
  logic [31:0] f2_pc, f2_insn;
  logic        i_cyc, i_stb, i_ack, i_err;
  logic [31:0] i_adr;
  logic [2:0]  i_cti;
  logic        fencei_now;
  logic              it_steal;
  logic [TCM_AW-1:0] it_saddr, it_waddr;
  logic [3:0]        it_wbe;
  logic [31:0]       it_wdat, it_q;
  w1_fetch #(.LINES(ILINES), .GH(GH), .ITCM_BASE(ITCM_BASE), .TCM_AW(TCM_AW),
             .RESET_PC(RESET_PC)) FE(
    .clk(clk), .rst(rst), .hold(!adv_d_in), .kill(1'b0),   // flushed by redir_q next cycle
    .redir(redir_q), .redir_pc(redir_pc_q), .redir_ghr(redir_ghr_q), .inval_all(fencei_now),
    .it_steal(it_steal), .it_saddr(it_saddr), .it_wbe(it_wbe), .it_waddr(it_waddr),
    .it_wdat(it_wdat), .it_q(it_q),
    .f2_ok(f2_ok), .f2_pc(f2_pc), .f2_insn(f2_insn), .f2_fault(f2_fault),
    .imiss(fe_imiss), .f2_pt(f2_pt), .f2_ptgt(f2_ptgt), .f2_povr(f2_povr), .f2_bh(f2_bh), .f2_bc(f2_bc), .f2_bch(f2_bch),
    .f2_pidx(f2_pidx), .f2_pctr(f2_pctr), .ghr(fe_ghr),
    .pt_wr(pt_wr), .pt_widx(pt_widx), .pt_wctr(pt_wctr),
    .bu_en(bu_en), .bu_inval(bu_inval), .bu_pc(bu_pc), .bu_tgt(bu_tgt), .bu_type(bu_type),
    .bu_taken(bu_taken), .bu_hit(bu_hit), .bu_oc(bu_oc), .bu_och(bu_och), .bu_gs(bu_gs), .ras_push(ras_push), .ras_val(ras_val), .ras_pop(ras_pop),
    .wb_cyc(i_cyc), .wb_stb(i_stb), .wb_adr(i_adr), .wb_cti(i_cti),
    .wb_ack(i_ack), .wb_err(i_err), .wb_dat_i(wb_dat_i));

  // ====================================================================
  // register file: block RAM read at the end of F2 with the fetched word's
  // fields, registered write-through bypass; D keeps its operands while
  // held and patches them with W-stage writes.
  // ====================================================================
  (* ram_style = "block" *) logic [31:0] rfa [0:31];
  (* ram_style = "block" *) logic [31:0] rfb [0:31];
  logic [31:0] rf_q1, rf_q2, rf_wd_q;
  logic        rf_byp1, rf_byp2;
  logic        w_we;
  logic [4:0]  w_rd;
  logic [31:0] w_val;
  initial for (int i = 0; i < 32; i++) begin rfa[i] = 32'h0; rfb[i] = 32'h0; end
  always_ff @(posedge clk) begin
    if (w_we) begin rfa[w_rd] <= w_val; rfb[w_rd] <= w_val; end
    rf_q1   <= rfa[f2_insn[19:15]];
    rf_q2   <= rfb[f2_insn[24:20]];
    rf_byp1 <= w_we && w_rd == f2_insn[19:15];
    rf_byp2 <= w_we && w_rd == f2_insn[24:20];
    rf_wd_q <= w_val;
  end

  // ====================================================================
  // D
  // ====================================================================
  logic        d_valid, d_fault, d_fresh;
  logic [31:0] d_pc, d_ir, d_h1, d_h2, d_r1, d_r2;
  logic        d_pt, d_bh, x_bh, m1_bh;
  logic [1:0]  d_bc, x_bc, m1_bc;           // BTB counter seen at fetch (training)
  logic [1:0]  d_bch, x_bch, m1_bch;        // ... and chooser
  // GShare: index and counter used at fetch (training), history before the
  // instruction (restored when it redirects)
  logic [GH-1:0] d_pidx, x_pidx, m1_pidx, d_snap, x_snap, m1_snap, m2_snap;
  logic [1:0]  d_pctr, x_pctr, m1_pctr, pt_nctr;
  logic        m1_br;
  logic [31:0] d_ptgt;
  logic        adv_d_in;                    // D takes F2 this cycle
  assign d_r1 = d_fresh ? (rf_byp1 ? rf_wd_q : rf_q1) : d_h1;
  assign d_r2 = d_fresh ? (rf_byp2 ? rf_wd_q : rf_q2) : d_h2;
  // operand values with this cycle's W write applied (ID keeps them while held)
  logic [31:0] d_r1w, d_r2w;
  assign d_r1w = (w_we && w_rd == d_ir[19:15]) ? w_val : d_r1;
  assign d_r2w = (w_we && w_rd == d_ir[24:20]) ? w_val : d_r2;

  logic [3:0]  dc_alu_op;
  logic [2:0]  dc_f3, dc_m_op;
  logic [4:0]  dc_rs1, dc_rs2, dc_rd;
  logic        dc_ld, dc_st, dc_br, dc_jal, dc_jalr, dc_lui, dc_auipc, dc_opi, dc_op,
               dc_sys, dc_fence, dc_m, dc_mret, dc_ill, dc_csr, dc_csr_def, dc_csr_ro;
  /* verilator lint_off UNUSEDSIGNAL */
  logic [1:0]  dc_csr_req;
  /* verilator lint_on UNUSEDSIGNAL */
  /* verilator lint_off PINCONNECTEMPTY */
  ctrl DEC(.i(d_ir), .alu_op(dc_alu_op), .f3(dc_f3), .op7(), .rs1(dc_rs1), .rs2(dc_rs2), .rd(dc_rd),
           .a_sel(), .b_sel(), .is_ld(dc_ld), .is_st(dc_st), .is_br(dc_br),
           .is_jal(dc_jal), .is_jalr(dc_jalr), .is_lui(dc_lui), .is_auipc(dc_auipc),
           .is_opi(dc_opi), .is_op(dc_op), .is_sys(dc_sys), .is_fence(dc_fence),
           .is_m(dc_m), .m_op(dc_m_op), .is_mret(dc_mret), .is_sret(), .is_ill(dc_ill),
           .is_csr(dc_csr), .csr_req(dc_csr_req), .csr_def(dc_csr_def), .csr_ro(dc_csr_ro),
           .is_wfi(), .is_amo(), .is_lr(), .is_sc(), .amo5(), .csr_num());
  /* verilator lint_on PINCONNECTEMPTY */
  logic [31:0] d_iimm, d_simm, d_bimm, d_uimm, d_jimm;
  imm32 IMM(.i(d_ir), .iimm(d_iimm), .simm(d_simm), .bimm(d_bimm), .uimm(d_uimm), .jimm(d_jimm));

  // CSR legality (machine mode): unknown CSR, or a write to a read-only one
  logic d_csr_w, d_ill;
  assign d_csr_w = dc_f3 == 3'b001 || dc_f3 == 3'b101 ||
                   ((dc_f3 == 3'b010 || dc_f3 == 3'b011) && dc_rs1 != 5'd0) ||
                   ((dc_f3 == 3'b110 || dc_f3 == 3'b111) && d_ir[19:15] != 5'd0);
  // Zba / Zbb: d_bx finishes in X (ALU ops 10..15), d_bm in M1 (w1_bmu)
  logic [2:0] d_bx;
  logic [3:0] d_bm;
  always_comb begin
    logic [6:0] f7;
    logic [11:0] im;
    f7 = d_ir[31:25]; im = d_ir[31:20];
    d_bx = 3'd0; d_bm = 4'd0;
`ifndef W1_NO_ZB                // (-DW1_NO_ZB: no Zba / Zbb; their encodings trap as illegal)
    if (dc_op) begin
      if (f7 == 7'h10 && (dc_f3 == 3'd2 || dc_f3 == 3'd4 || dc_f3 == 3'd6)) d_bx = {1'b0, dc_f3[2:1]};
      if (f7 == 7'h20 && dc_f3 == 3'd7) d_bx = 3'd4;            // ANDN
      if (f7 == 7'h20 && dc_f3 == 3'd6) d_bx = 3'd5;            // ORN
      if (f7 == 7'h20 && dc_f3 == 3'd4) d_bx = 3'd6;            // XNOR
      if (f7 == 7'h05 && dc_f3[2]) d_bm = 4'd7 + {2'b0, dc_f3[1:0]};  // MIN MINU MAX MAXU
      if (f7 == 7'h04 && dc_f3 == 3'd4 && d_ir[24:20] == 5'd0) d_bm = 4'd6;  // ZEXT.H
      if (f7 == 7'h30 && dc_f3 == 3'd1) d_bm = 4'd11;           // ROL
      if (f7 == 7'h30 && dc_f3 == 3'd5) d_bm = 4'd12;           // ROR
    end
    if (dc_opi && dc_f3 == 3'd1) begin
      if (im == 12'h600) d_bm = 4'd1;                           // CLZ
      if (im == 12'h601) d_bm = 4'd2;                           // CTZ
      if (im == 12'h602) d_bm = 4'd3;                           // CPOP
      if (im == 12'h604) d_bm = 4'd4;                           // SEXT.B
      if (im == 12'h605) d_bm = 4'd5;                           // SEXT.H
    end
    if (dc_opi && dc_f3 == 3'd5) begin
      if (f7 == 7'h30)   d_bm = 4'd13;                          // RORI
      if (im == 12'h287) d_bm = 4'd14;                          // ORC.B
      if (im == 12'h698) d_bm = 4'd15;                          // REV8
    end
`endif
  end
  // Xw1game (custom-0, contract §18): funct3 0 PADD16, 1 PSUB16 (X),
  // 2 PMUL16_SHR (multiplier pipeline, funct7 = shift), 3 DIST_APPROX (M1);
  // Xw1ai: 4 DOT4 (int8 dot product of the four byte lanes, multiplier
  // pipeline). W1_NO_DOT4 leaves DOT4 out (illegal instruction): the full
  // SoC on the GW5A-25 does not place reliably at 75 MHz with it
  // (every DOT4 line is under `ifndef W1_NO_DOT4: even an unused flag in
  // the result select changes how the logic maps)
  logic d_xg;
`ifdef W1_NO_XGAME              // (-DW1_NO_XGAME: no Xw1game / Xw1ai; custom-0 traps as illegal)
  assign d_xg = 1'b0;
`else
  assign d_xg = d_ir[6:0] == 7'b0001011 &&
`ifndef W1_NO_DOT4
                (((dc_f3 == 3'd0 || dc_f3 == 3'd1 || dc_f3 == 3'd3 || dc_f3 == 3'd4) &&
`else
                (((dc_f3 == 3'd0 || dc_f3 == 3'd1 || dc_f3 == 3'd3) &&
`endif
                  d_ir[31:25] == 7'd0) ||
                 (dc_f3 == 3'd2 && d_ir[31:29] == 3'd0));
`endif
  assign d_ill = (dc_ill && d_bx == 3'd0 && d_bm == 4'd0 && !d_xg) ||
                 (dc_csr && (!dc_csr_def || (dc_csr_ro && d_csr_w)));
  logic d_reads1, d_reads2, d_wb;
  assign d_reads1 = (dc_br || dc_jalr || dc_ld || dc_st || dc_opi || dc_op || dc_csr || d_xg) && dc_rs1 != 5'd0;
  assign d_reads2 = (dc_br || dc_st || dc_op || d_xg) && dc_rs2 != 5'd0;
  assign d_wb     = !d_ill && ((dc_rd != 5'd0) || dc_csr) &&
                    (dc_ld || dc_lui || dc_auipc || dc_jal || dc_jalr || dc_opi || dc_op || dc_csr || d_xg);

  // ====================================================================
  // X registers
  // ====================================================================
  logic        x_valid, x_fault, x_ill, x_ld, x_st, x_br, x_jal, x_jalr,
               x_csr, x_m, x_mret, x_sys, x_fence, x_fencei, x_wb, x_jalmis, x_wfi;
  logic [31:0] x_jtgt;
  logic        x_pt;                        // fetch went to x_ptgt after this instruction
  logic [31:0] x_ptgt;
  logic        x_ptok_br;                   // ... and that is this branch's target (checked in D)
  logic        x_pt_nocti;                  // ... though it is not a jump at all
  logic        x_mul;                       // MUL (low word): pipelined, result in M2
  logic        x_usek;                      // result is x_k (LUI, AUIPC, JAL/JALR link)
  logic [31:0] x_k;
  logic [31:0] x_pc, x_ir, x_r1, x_r2, x_iimm, x_simm, x_bimm;
  logic [3:0]  x_alu_op;
  logic [3:0]  x_bm;                        // Zbb op done in M1 (0: none)
  logic [1:0]  x_ext;                       // SEXT.B / SEXT.H / ZEXT.H (1..3), done in X
  logic [1:0]  x_p16;                       // PADD16 / PSUB16 (1, 2), done in X
  logic        x_pm, x_dist;                // PMUL16_SHR (as a MUL), DIST_APPROX (M1)
`ifndef W1_NO_DOT4
  logic        x_dot;                       // DOT4 (as a MUL)
`endif
  logic [3:0]  x_psh;                       // PMUL16_SHR shift
  logic [2:0]  x_f3, x_m_op;
  logic [4:0]  x_rd;
  logic        fa_m1, fa_m2, fb_m1, fb_m2;   // forwarding selects

  // ====================================================================
  // M1 / M2 / W registers (declared early: forwarding)
  // ====================================================================
  logic        m1_valid, m1_ld, m1_st, m1_wb, m1_exc, m1_csr, m1_mret, m1_fence, m1_fencei, m1_wfi;
  logic [31:0] m1_pc, m1_ir, m1_res, m1_ea, m1_sd, m1_r1;
  logic [4:0]  m1_rd, m1_cause;
  logic [31:0] m1_tgt;
  logic [1:0]  m1_tsrc;
  logic        m1_jalr, m1_pt, m1_mis, m1_taken, m1_mul, m2_mul;
  logic        m1_tr_en, m1_tr_inv, m1_call, m1_ret;  // predictor training, done as M1 leaves
  logic [3:0]  m1_bm;
  logic        m1_pm, m1_dist;
`ifndef W1_NO_DOT4
  logic        m1_dot, m2_dot;
`endif
  logic [3:0]  m1_psh;
  logic [1:0]  m1_btype;
  logic [31:0] m1_ma, m1_mb;                // MUL operands (DSP inputs)
  logic [31:0] m1_ptgt, m1_link;
  logic [2:0]  m1_f3;
  logic        m2_valid, m2_ld, m2_st, m2_wb, m2_exc, m2_csr, m2_mret, m2_fence, m2_fencei,
               m2_slow, m2_hit, m2_wfi;
  logic [31:0] m2_sdw;                      // lane-replicated store data (bus)
  logic [3:0]  m2_bew;                      // real byte enables (bus)
  logic [31:0] m2_pc, m2_ir, m2_res, m2_ea, m2_sd, m2_r1, m2_tval, m2_mword, m2_sdl;
  logic [4:0]  m2_rd, m2_cause;
  logic [2:0]  m2_f3;
  logic [3:0]  m2_be;
  logic        w_valid, w_wb, w_st;
  logic [31:0] w_pc, w_ir, w_ea, w_sdl;
  logic [3:0]  w_be;

  // ====================================================================
  // hazards decided in D for the instruction entering X
  // ====================================================================
  // load-use: X holds a load (or an M-unit result that is not in M1 yet is
  // covered by X waiting) whose rd D reads
  // ... or a MUL in X or M1 (its result is in W two stages later)
  assign stall_d = d_valid && (
      (x_valid && (x_ld || x_mul || x_bm != 4'd0 || x_dist) && x_rd != 5'd0 &&
       ((d_reads1 && dc_rs1 == x_rd) || (d_reads2 && dc_rs2 == x_rd))) ||
      (m1_valid && (m1_mul || m1_bm != 4'd0 || m1_dist) && m1_rd != 5'd0 &&
       ((d_reads1 && dc_rs1 == m1_rd) || (d_reads2 && dc_rs2 == m1_rd))));

  // ====================================================================
  // X
  // ====================================================================
  logic [31:0] xa, xb, alu_b, alu_res, x_link, x_res, br_tgt, jalr_tgt, x_ea;
  logic        alu_eq, alu_lt, alu_ltu, x_taken;
  // X forwards from its own copies of m1_res / m2_res, loaded exactly like
  // them. Those two registers feed much of M1 / M2 and get placed there; a
  // copy can sit by X's compare. (The reset keeps synthesis from merging a
  // copy back into the original.)
  logic [31:0] m1_fwd, m2_fwd;
  always_ff @(posedge clk)
    if (rst) begin
      m1_fwd <= 32'h0; m2_fwd <= 32'h0;
    end else if (!halt) begin
      if (adv_m2) begin
        if (adv_x) m1_fwd <= x_res;
        m2_fwd <= m1_ld ? m1_ldv : m1_res;
      end else if (q_finish && m2_ld) m2_fwd <= q_ldv;
    end
  assign xa = fa_m1 ? m1_fwd : fa_m2 ? m2_fwd : x_r1;
  assign xb = fb_m1 ? m1_fwd : fb_m2 ? m2_fwd : x_r2;
  // OP-IMM's immediate is already in x_r2 (loaded in D, rs2 forwarding off);
  // loads, stores and JALR do not use the ALU result
  assign alu_b = xb;
  w1_alu ALU(.a(xa), .b(alu_b), .op(x_alu_op), .res(alu_res), .eq(alu_eq),
          .slt_r(alu_lt), .sltu_r(alu_ltu));
  always_comb begin
    case (x_f3)
      3'b000: x_taken = alu_eq;
      3'b001: x_taken = !alu_eq;
      3'b100: x_taken = alu_lt;
      3'b101: x_taken = !alu_lt;
      3'b110: x_taken = alu_ltu;
      3'b111: x_taken = !alu_ltu;
      default: x_taken = 1'b0;
    endcase
  end
  assign br_tgt   = x_pc + x_bimm;
  assign x_tgt    = (x_jal || x_jalmis) ? x_jtgt : x_jalr ? jalr_tgt : br_tgt;
  // what actually happens vs what fetch assumed
  logic x_cti, x_act_taken, x_call, x_ret, x_mispred;
  assign x_cti       = x_br || x_jal || x_jalr;
  assign x_act_taken = (x_br && x_taken) || x_jal || x_jalr;
  assign x_call      = (x_jal || x_jalr) && (x_rd == 5'd1 || x_rd == 5'd5);
  assign x_ret       = x_jalr && x_rd == 5'd0 && (x_ir[19:15] == 5'd1 || x_ir[19:15] == 5'd5);
  // X redirects branches (target checked in D) and non-jumps predicted taken;
  // JAL is settled in D; JALR targets are checked in M1 (registered values).
  // The compare result arrives last: the redirect for both outcomes is ready
  // before it, and it only picks one (straight into m1_mis).
  logic x_mis_t, x_mis_n;
  assign x_mispred   = x_taken ? x_mis_t : x_mis_n;
  assign x_mis_n     = !x_exc_e && (x_pt_nocti || (x_br && x_pt));
  assign x_mis_t     = !x_exc_e && !(x_br && br_tgt[1]) &&
                       (x_pt_nocti || (x_br && !(x_pt && x_ptok_br)));
  assign jalr_tgt = (xa + x_iimm) & 32'hFFFF_FFFE;
  assign x_link   = x_pc + 32'd4;
  assign x_ea     = xa + (x_st ? x_simm : x_iimm);

  // pipelined MUL: operands registered into M1, two DSPs whose output
  // register moves with M1 -> M2, low word assembled in M2 (a 6-bit add:
  // a*b = a[25:0]*b + (a[31:26]*b << 26)).
  // PMUL16_SHR uses the same DSPs, one 16 x 16 lane each. Like MUL they only
  // see non-negative inputs (the lanes zero-extended); the signed product's
  // low 32 bits are ua*ub - ((a<0 ? ub : 0) + (b<0 ? ua : 0)) << 16, the
  // correction formed in M1 and subtracted in M2, then the shift.
  /* verilator lint_off UNUSEDSIGNAL */
  logic [62:0] pm0, pm1;                    // only the low 32 bits are used
  /* verilator lint_on UNUSEDSIGNAL */
  logic [26:0] pa0, pa1;
  logic [35:0] pb0, pb1;
  assign pa0 = m1_pm ? {11'h0, m1_ma[15:0]}  : {1'b0, m1_ma[25:0]};
  assign pb0 = m1_pm ? {20'h0, m1_mb[15:0]}  : {4'h0, m1_mb};
  assign pa1 = m1_pm ? {11'h0, m1_ma[31:16]} : {21'h0, m1_ma[31:26]};
  assign pb1 = m1_pm ? {20'h0, m1_mb[31:16]} : {4'h0, m1_mb};
  logic [15:0] pc0, pc1, m2_pc0, m2_pc1;    // lane corrections (mod 2^16)
  assign pc0 = (m1_ma[15] ? m1_mb[15:0]  : 16'h0) + (m1_mb[15] ? m1_ma[15:0]  : 16'h0);
  assign pc1 = (m1_ma[31] ? m1_mb[31:16] : 16'h0) + (m1_mb[31] ? m1_ma[31:16] : 16'h0);
  logic [31:0] mul_lo, pm_res;
`ifdef GOWIN_DSP
  MULT27X36 #(.OREG_CLK("CLK0")) PM0(
    .DOUT(pm0), .A(pa0), .B(pb0), .D(26'h0),
    .CLK({1'b0, clk}), .CE({1'b0, adv_m2}), .RESET(2'b00), .PSEL(1'b0), .PADDSUB(1'b0));
  MULT27X36 #(.OREG_CLK("CLK0")) PM1(
    .DOUT(pm1), .A(pa1), .B(pb1), .D(26'h0),
    .CLK({1'b0, clk}), .CE({1'b0, adv_m2}), .RESET(2'b00), .PSEL(1'b0), .PADDSUB(1'b0));
`else
  always_ff @(posedge clk) if (adv_m2) begin
    pm0 <= 63'({36'h0, pa0} * {27'h0, pb0});
    pm1 <= 63'({36'h0, pa1} * {27'h0, pb1});
  end
`endif
  assign mul_lo = {pm0[31:26] + pm1[5:0], pm0[25:0]};
  logic [31:0] ps0, ps1;                    // signed lane products
  logic [3:0]  m2_psh;
  assign ps0 = {pm0[31:16] - m2_pc0, pm0[15:0]};
  assign ps1 = {pm1[31:16] - m2_pc1, pm1[15:0]};
  assign pm_res = {16'(ps1 >> m2_psh), 16'(ps0 >> m2_psh)};   // sh + 15 <= 30

  // DOT4: four 8 x 8 products of the byte lanes in DSP blocks (MULT12X12),
  // registered with the multiplier's output (M1 -> M2), summed in M2. Each
  // signed byte goes in offset by 128 (its top bit flipped: 0..255), so the
  // product is the same whether the block multiplies signed or unsigned;
  // a*b = (a+128)(b+128) - 128((a+128) + (b+128)) + 16384, summed over the
  // lanes with the operand sums formed in M1.
`ifndef W1_NO_DOT4
  logic [31:0] dot_res;
  begin : g_dot4
    logic [7:0]  du_a [4], du_b [4];
    /* verilator lint_off UNUSEDSIGNAL */
    logic [23:0] dq [4];                      // products, 16 bits used
    /* verilator lint_on UNUSEDSIGNAL */
    logic [10:0] dsum, m2_dsum;               // sum of the eight offset operands
    always_comb begin
      dsum = 11'd0;
      for (int i = 0; i < 4; i++) begin
        du_a[i] = m1_ma[8 * i +: 8] ^ 8'h80;
        du_b[i] = m1_mb[8 * i +: 8] ^ 8'h80;
        dsum = dsum + 11'(du_a[i]) + 11'(du_b[i]);
      end
    end
    for (genvar i = 0; i < 4; i++) begin : g_dot
  `ifdef GOWIN_DSP
      MULT12X12 #(.OREG_CLK("CLK0")) DM(
        .DOUT(dq[i]), .A({4'h0, du_a[i]}), .B({4'h0, du_b[i]}),
        .CLK({1'b0, clk}), .CE({1'b0, adv_m2}), .RESET(2'b00));
  `else
      always_ff @(posedge clk) if (adv_m2) dq[i] <= 24'({16'h0, du_a[i]} * {16'h0, du_b[i]});
  `endif
    end
    always_ff @(posedge clk) if (adv_m2) m2_dsum <= dsum;
    assign dot_res = 32'(dq[0][15:0]) + 32'(dq[1][15:0]) + 32'(dq[2][15:0]) + 32'(dq[3][15:0]) -
                     {14'h0, m2_dsum, 7'h0} + 32'd65536;
  end
`endif

  // multiply / divide (X waits for it)
  logic        md_done, x_m_done, md_active, md_own;
  logic [31:0] md_res;
  mdiu_gw5a MD(.clk(clk), .reset(rst), .idex_valid(x_valid), .is_m(x_m), .is_ill(1'b0), .abort(rq_m2 || rq_m1),
               .idex_done(x_m_done), .ex_stall(stall_m2), .op(x_m_op), .a(xa), .b(xb),
               .md_active(md_active), .md_done_now(md_done), .result(md_res));
  // A kill of X aborts the unit's operation a cycle later (rq_m2 / rq_m1,
  // registered; X is empty then): a divide down a mispredicted path would
  // otherwise hold the next real one for ~35 cycles. md_own
  // still says the running operation is the X instruction's own, so only its
  // own completion counts.
  always_ff @(posedge clk)
    if (rst || adv_x || kill_m2 || kill_m1) md_own <= 1'b0;
    else if (x_valid && x_m && !x_m_done && !stall_m2 && !md_active) md_own <= 1'b1;
  assign stall_x = x_valid && x_m && !x_m_done;

  // LUI / AUIPC / link values were computed in D (x_k); the ALU output goes
  // through a single 2:1 select
  // SEXT.B / SEXT.H / ZEXT.H are wiring: they join this side path too
  logic [31:0] x_other, x_extv;
  always_comb
    case (x_ext)
      2'd1:    x_extv = {{24{xa[7]}}, xa[7:0]};
      2'd2:    x_extv = {{16{xa[15]}}, xa[15:0]};
      default: x_extv = {16'h0, xa[15:0]};
    endcase
  // PADD16 / PSUB16: two 16-bit adders, also on this side path
  logic [31:0] x_pv;
  assign x_pv = (x_p16 == 2'd1) ? {xa[31:16] + xb[31:16], xa[15:0] + xb[15:0]}
                                : {xa[31:16] - xb[31:16], xa[15:0] - xb[15:0]};
  assign x_other = x_usek ? x_k : (x_ext != 2'd0) ? x_extv : (x_p16 != 2'd0) ? x_pv : md_res;
  assign x_res   = (x_usek || x_m || x_ext != 2'd0 || x_p16 != 2'd0) ? x_other : alu_res;

  // X exceptions (carried to M2): fetch fault, illegal, ECALL, EBREAK,
  // misaligned branch/jump target
  logic        x_exc;
  logic [4:0]  x_cause;
  /* verilator lint_off UNUSEDSIGNAL */
  logic [31:0] x_tval;
  /* verilator lint_on UNUSEDSIGNAL */
  logic        x_exc_e;                     // exceptions that do not wait for the compare
  logic [31:0] x_tgt;                       // control-transfer target, chosen by decode only
  logic [1:0]  x_tsrc;                      // tval source: 0 pc, 1 insn, 2 target, 3 zero
  // A taken branch to a misaligned target is the only exception that waits
  // for the compare. Branches write no register and touch no memory, so the
  // M1 control bits are gated by x_exc_e alone; cause (0) and tval source
  // (target) do not depend on whether that branch is taken.
  always_comb begin
    x_exc_e = 1'b0; x_cause = 5'd0; x_tsrc = 2'd2;
    if (x_fault)      begin x_exc_e = 1'b1; x_cause = 5'd1; x_tsrc = 2'd0; end
    else if (x_ill)   begin x_exc_e = 1'b1; x_cause = 5'd2; x_tsrc = 2'd1; end
    else if (x_sys)   begin x_exc_e = 1'b1; x_cause = x_ir[20] ? 5'd3 : 5'd11;
                            x_tsrc = x_ir[20] ? 2'd0 : 2'd3; end
    else if (x_jalmis) x_exc_e = 1'b1;
    else if ((x_jal || x_jalr) && x_tgt[1]) x_exc_e = 1'b1;
    x_tval = 32'h0;
  end
  assign x_exc = x_exc_e || (x_br && x_taken && br_tgt[1]);

  // ====================================================================
  // D$: data and tags with port A (read, address from the X adder) and
  // port B (sequencer and commit: read and write)
  // ====================================================================
  logic [31:0]      dc_data [0:DLINES*8-1];
  logic [TW-1:0]    dc_tags [0:DLINES-1];
  logic [DLINES-1:0] dc_valid;
  logic [31:0]      pa_word;
  logic [TW-1:0]    pa_tag;
  always_ff @(posedge clk) begin
    pa_word <= dc_data[x_ea[IW+4:2]];
    pa_tag  <= dc_tags[x_ea[IW+4:5]];
  end
  logic          pb_we, pb_twe;
  logic [IW+2:0] pb_adr;
  logic [31:0]   pb_wd, pb_word;
  logic [TW-1:0] pb_tag, pb_twd;
  always_ff @(posedge clk) begin
    if (pb_we) dc_data[pb_adr] <= pb_wd;
    pb_word <= dc_data[pb_adr];
    if (pb_twe) dc_tags[pb_adr[IW+2:3]] <= pb_twd;
    pb_tag <= dc_tags[pb_adr[IW+2:3]];
  end

  // ====================================================================
  // DTCM: read port at the X address (borrowed by the local port while M2
  // waits for it), byte-write port for fast-path stores at commit and for
  // the local port
  // ====================================================================
  logic [31:0]       dtcm [1 << TCM_AW];
  logic [31:0]       dt_q;
  logic              dt_we, dl_dt_rd;
  logic [TCM_AW-1:0] dt_wa;
  logic [31:0]       dt_wd;
  logic [3:0]        dt_be;
  always_ff @(posedge clk) begin
    for (int b = 0; b < 4; b++) if (dt_we && dt_be[b]) dtcm[dt_wa][8*b +: 8] <= dt_wd[8*b +: 8];
    dt_q <= dtcm[dl_dt_rd ? d_adr[TCM_AW+1:2] : x_ea[TCM_AW+1:2]];
  end

  // ====================================================================
  // M1
  // ====================================================================
  logic        m1_held;                    // M1 is frozen: use its captured lookup
  logic [31:0] m1_word_c;
  logic        m1_hit_c, m1_redo;
  logic [31:0] m1_word;
  logic        m1_hit, m1_io, m1_xword, m1_slow, m1_cacheable, m1_conf;
  logic        m1_dt, m2_dt;                // the access is in the (populated) DTCM
  logic [1:0]  m1_off;
  logic [2:0]  m1_nby;
  assign m1_word = m1_held ? m1_word_c : m1_dt ? dt_q : pa_word;
  assign m1_hit  = m1_held ? m1_hit_c
                           : (dc_valid[m1_ea[IW+4:5]] && pa_tag == m1_ea[31:IW+5]);
  assign m1_cacheable = m1_st ? cacheable_wr(m1_ea) : cacheable_rd(m1_ea);
  assign m1_io   = !m1_cacheable;
  assign m1_off  = m1_ea[1:0];
  assign m1_nby  = (m1_f3[1:0] == 2'b00) ? 3'd1 : (m1_f3[1:0] == 2'b01) ? 3'd2 : 3'd4;
  assign m1_xword = ({1'b0, m1_off} + m1_nby) > 3'd4;
  // a store in M2 or W to the same word has not reached the RAM output yet
  assign m1_conf = (m2_valid && m2_st && m2_ea[31:2] == m1_ea[31:2]) ||
                   (w_valid && w_st && w_ea[31:2] == m1_ea[31:2]);
  // a store miss is just a write-buffer entry (write-through, no allocate):
  // only a hit merges into the line, and only a hit can be stale from an
  // overlapping store; a refill while this store waits in M1 forces a redo
  // DTCM: an aligned load finishes here like a hit, an aligned store writes
  // its byte lanes at commit (no merge, so an overlapping older store does
  // not matter); a word-crossing access, or a load an older store overlaps,
  // goes the uncached way (the DTCM is not cacheable) to the local port
  assign m1_slow = m1_dt ?
                   ((m1_ld && (m1_xword || m1_conf || m1_redo)) || (m1_st && (m1_xword || m1_redo))) :
                   ((m1_ld && (!m1_hit || m1_io || m1_xword || m1_conf || m1_redo)) ||
                    (m1_st && (m1_io || m1_xword || m1_redo || (m1_hit && m1_conf))));

  // aligned fast-path load data
  /* verilator lint_off UNUSEDSIGNAL */
  // Zbb ops that take M1: operands are the M1 copies of rs1 / rs2
  logic [31:0] m1_bres;
  w1_bmu BMU(.op(m1_bm), .a(m1_ma), .b(m1_mb), .shamt(m1_ir[24:20]), .res(m1_bres));
  logic [31:0] m1_dres;                     // DIST_APPROX, same path as the Zbb M1 ops
  w1_dist DIST(.a(m1_ma), .b(m1_mb), .res(m1_dres));

  logic [31:0] m1_sh, m1_ldv;
  /* verilator lint_on UNUSEDSIGNAL */
  assign m1_sh = m1_word >> {m1_off, 3'b000};
  always_comb begin
    case (m1_f3)
      3'b000:  m1_ldv = {{24{m1_sh[7]}}, m1_sh[7:0]};
      3'b001:  m1_ldv = {{16{m1_sh[15]}}, m1_sh[15:0]};
      3'b100:  m1_ldv = {24'h0, m1_sh[7:0]};
      3'b101:  m1_ldv = {16'h0, m1_sh[15:0]};
      default: m1_ldv = m1_word;
    endcase
  end
  // store bytes in lanes, byte enables, merged word for a fast-path hit
  logic [31:0] m1_sdl, m1_bmask, m1_merged;
  logic [3:0]  m1_be;
  always_comb begin
    // data shifted into its byte lanes (a misaligned half inside a word too;
    // anything crossing a word takes the slow path)
    case (m1_f3[1:0])
      2'b00:   begin m1_sdl = {24'h0, m1_sd[7:0]}  << {m1_off, 3'b000}; m1_be = 4'b0001 << m1_off; end
      2'b01:   begin m1_sdl = {16'h0, m1_sd[15:0]} << {m1_off, 3'b000}; m1_be = 4'b0011 << m1_off; end
      default: begin m1_sdl = m1_sd;                                    m1_be = 4'b1111; end
    endcase
  end
  assign m1_bmask  = {{8{m1_be[3]}}, {8{m1_be[2]}}, {8{m1_be[1]}}, {8{m1_be[0]}}};
  assign m1_merged = (m1_word & ~m1_bmask) | (m1_sdl & m1_bmask);
  // trace store data: as top_pipe (data in its lanes, word stores unshifted)
  logic [31:0] m1_sdlog;
  always_comb begin
    case (m1_f3[1:0])
      2'b00:   m1_sdlog = {24'h0, m1_sd[7:0]} << {m1_off, 3'b000};
      2'b01:   m1_sdlog = m1_off[1] ? {m1_sd[15:0], 16'h0} : {16'h0, m1_sd[15:0]};
      default: m1_sdlog = m1_sd;
    endcase
  end
  logic [3:0] m1_belog;
  assign m1_belog = (m1_f3[1:0] == 2'b00) ? (4'b0001 << m1_off) :
                    (m1_f3[1:0] == 2'b01) ? (m1_off[1] ? 4'b1100 : 4'b0011) : 4'b1111;

  // ====================================================================
  // write buffer (cacheable stores; drained one word at a time)
  // ====================================================================
  localparam int WQ = 4;
  (* ram_style = "registers" *) logic [29:0] wq_adr [0:WQ-1];
  (* ram_style = "registers" *) logic [31:0] wq_dat [0:WQ-1];
  (* ram_style = "registers" *) logic [3:0]  wq_sel [0:WQ-1];
  logic [2:0] wq_n;
  logic [1:0] wq_rp, wq_wp;
  logic       wq_push, wq_busy;             // wq_busy: a buffered write is on the bus
  logic [29:0] wq_push_a;
  logic [31:0] wq_push_d;
  logic [3:0]  wq_push_s;
  logic        wq_full, wq_empty;
  assign wq_full  = wq_n == 3'd4;
  assign wq_empty = wq_n == 3'd0 && !wq_busy;

  // ====================================================================
  // M2: commit and the slow-path sequencer
  // ====================================================================
  typedef enum logic [3:0] {Q_IDLE, Q_LOOK, Q_LOOK2, Q_REFILL, Q_RFIN, Q_IO, Q_STORE, Q_DONE,
                            Q_DRAIN} q_t;
  // refill beats are written one cycle after their ACK (registered), so the
  // bus does not reach the RAM data input
  logic          rf_v;
  logic [2:0]    rf_beat;
  logic [31:0]   rf_dat;
  q_t          q;
  logic [1:0]  q_part;                      // word 0 or 1 of a cross-word access
  logic [31:0] q_w0, q_w1;                  // words read for a slow load
  logic        q_err;
  logic        m2_done;                     // slow work finished: commit now
  logic        d_cyc, d_stb, d_we, d_ack, d_err;
  logic [31:0] d_adr, d_dat;
  logic [3:0]  d_sel;
  logic [2:0]  d_cti;
  logic [2:0]  q_beat;

  // interrupts: pending from registered CSR state, taken on an instruction in
  // M2 before its slow work has started
  logic [31:0] reg_mie, mip;
  logic        reg_mie_bit;
  logic        irq_take, irq_take_c;
  logic [4:0]  irq_cause, irq_cause_c;
  assign mip = {20'h0, meip, 3'b000, mtip, 3'b000, msip, 3'b000};
  always_comb begin
    logic [31:0] p;
    p = reg_mie & mip & {32{reg_mie_bit}};
    irq_cause_c = 5'd0;
    for (int k = 31; k >= 0; k--) if (p[k]) irq_cause_c = 5'(k);
    irq_take_c = p != 32'h0;
  end
  // The interrupt decision is registered: a pending line reaches M2's trap
  // and advance a cycle later. Being a cycle stale is harmless: every write
  // to mie / mstatus, MRET and trap flushes and refetches, so no instruction
  // reaches M2 in the cycle after one.
  always_ff @(posedge clk)
    if (rst) begin irq_take <= 1'b0; irq_cause <= 5'd0; end
    else begin irq_take <= irq_take_c; irq_cause <= irq_cause_c; end

  // what the instruction in M2 does this cycle
  logic m2_trap, m2_irq, m2_commit, m2_redir;
  logic [31:0] m2_redir_pc;
  logic m2_needs_seq;
  assign m2_needs_seq = m2_slow || m2_fence || m2_fencei;
  // WFI: an interrupt already pending (and enabled) traps on the WFI itself.
  // Otherwise the WFI waits in M2 until an interrupt enabled in mie is
  // pending, whatever mstatus.MIE says, and then commits as a no-op; an
  // interrupt is not taken on a waiting WFI, so its trap lands on the next
  // instruction (mepc = WFI + 4). While it waits every stage holds, so the
  // core's logic stops switching; `sleep` tells the SoC (clock gating).
  // Outside the SoC (the ISS-compare bench, where mtime counts retired
  // instructions) WFI stays a no-op, as on the ISS and spike.
  logic wfi_wake, wfi_wait;
  always_ff @(posedge clk) begin
    wfi_wake <= !rst && (!SOC || (reg_mie & mip) != 32'h0);
    wfi_wait <= !rst && SOC && stall_m2 && m2_wfi;
  end
  assign sleep    = wfi_wait;
  assign m2_irq   = m2_valid && !m2_exc && irq_take && q == Q_IDLE && !m2_done && !wfi_wait;
  assign m2_trap  = m2_valid && (m2_exc || (m2_done && q_err) || m2_irq);
  // fast-path store needs a write-buffer slot (cacheable) or goes slow (I/O)
  logic m2_fast_st_wait;
  assign m2_fast_st_wait = m2_st && !m2_slow && !m2_dt && wq_full;
  assign m2_commit = m2_valid && !m2_trap && !(m2_wfi && !wfi_wake) &&
                     (m2_needs_seq ? (m2_done && !q_err) : !m2_fast_st_wait);
  assign stall_m2  = m2_valid && !m2_trap && !m2_commit;
`ifdef W1_STATS
  int n_sx, n_seq_ld, n_seq_st, n_seq_oth, n_fst, n_ldd, n_div;
  always_ff @(posedge clk) begin
    if (stall_x && !stall_m2) n_sx <= n_sx + 1;
    if (stall_m2 && m2_needs_seq && m2_ld) n_seq_ld <= n_seq_ld + 1;
    if (stall_m2 && m2_needs_seq && m2_st) n_seq_st <= n_seq_st + 1;
    if (stall_m2 && m2_needs_seq && !m2_ld && !m2_st) n_seq_oth <= n_seq_oth + 1;
    if (stall_m2 && !m2_needs_seq) n_fst <= n_fst + 1;
    if (m2_commit && m2_ld && m2_needs_seq) n_ldd <= n_ldd + 1;
    if (x_valid && x_m && !x_m_done && !stall_m2 && !md_active) n_div <= n_div + 1;
  end
  final $display("#STALL mdu=%0d m2_seq_ld=%0d m2_seq_st=%0d m2_seq_other=%0d m2_fast_st=%0d slow_loads=%0d mdu_ops=%0d",
                 n_sx, n_seq_ld, n_seq_st, n_seq_oth, n_fst, n_ldd, n_div);
`endif

  // CSR file (machine mode)
  /* verilator lint_off UNUSEDSIGNAL */
  logic [31:0] cs_old, mtvec_n, mepc_n;        // mtvec[1:0]: mode (direct only)
  /* verilator lint_on UNUSEDSIGNAL */
  /* verilator lint_off PINCONNECTEMPTY */
  logic halt_n;
  always_ff @(posedge clk) halt <= rst ? 1'b0 : halt_n;
  csrs_m #(.HAS_A(1'b0)) CSR(.clk(clk), .reset(rst), .halt_in(halt),
             .trap_en(m2_trap), .trap_to_sup(1'b0), .sret_en(1'b0), .cs_pc(m2_pc),
             .trap_pc(m2_pc),
             .trap_cause(m2_irq ? (32'h8000_0000 | {27'h0, irq_cause}) :
                         (m2_exc ? {27'h0, m2_cause} : {27'h0, q_cause})),
             .trap_tval(m2_irq ? 32'h0 : (m2_exc ? m2_tval : m2_ea_fault)),
             .mret_en(m2_commit && m2_mret),
             .cs_read_en(m2_valid && m2_csr), .cs_rsel(m2_ir[31:20]), .cs_old(cs_old),
             .cs_write_en(m2_commit && m2_csr && m2_csrw), .cs_wsel(m2_ir[31:20]),
             .cs_winsn(m2_ir), .cs_wop(m2_ir[14:12]), .cs_wrs1(m2_r1),
             .retire_en(m2_commit), .idex_read_en(1'b0), .idex_rsel(12'h0),
             .cs_time_mt64(time_in), .mip_in(mip), .hpm_in(hpm), .cs_old_idex(),
             .mstatus_next(), .irq_mstatus(), .irq_mie(), .reg_mie_bit(reg_mie_bit), .reg_mie(reg_mie),
             .mie_next(), .mtvec_next(mtvec_n), .mepc_next(mepc_n),
             .stvec_next(), .sepc_next(), .priv_cur(), .cs_medeleg(), .cs_mideleg(),
             .halt_out(halt_n), .mmu_mode(), .mmu_dmode(), .mmu_dpriv(), .mmu_ppn(), .cs_satp_wr());
  /* verilator lint_on PINCONNECTEMPTY */
  logic m2_csrw;
  logic [4:0]  q_cause;
  logic [31:0] m2_ea_fault;
  assign m2_csrw = m2_ir[14:12] == 3'b001 || m2_ir[14:12] == 3'b101 ||
                   ((m2_ir[14:12] == 3'b010 || m2_ir[14:12] == 3'b011) && m2_ir[19:15] != 5'd0) ||
                   ((m2_ir[14:12] == 3'b110 || m2_ir[14:12] == 3'b111) && m2_ir[19:15] != 5'd0);
  assign q_cause    = m2_st ? 5'd7 : 5'd5;     // store / load access fault
  assign m2_ea_fault = m2_ea;
  assign retire = m2_commit;

  // redirects from M2: trap -> mtvec, MRET -> mepc, CSR / FENCE.I -> next PC
  assign m2_redir    = m2_trap || (m2_commit && (m2_mret || m2_csr || m2_fencei));
  assign m2_redir_pc = m2_trap ? {mtvec_n[31:2], 2'b00} :
                       m2_mret ? mepc_n : (m2_pc + 32'd4);
  always_ff @(posedge clk) fencei_now <= !rst && m2_commit && m2_fencei;
  assign kill_m2 = m2_redir;
  // a JALR whose predicted target was wrong (or missing): fetch restarts at
  // its real target; X, D and F2 hold younger wrong-path instructions
  assign pt_nctr = m1_taken ? ((m1_pctr == 2'd3) ? 2'd3 : m1_pctr + 2'd1)
                            : ((m1_pctr == 2'd0) ? 2'd0 : m1_pctr - 2'd1);
  logic m1_leave;                           // M1 moves on to M2 (not killed)
  assign m1_leave = m1_valid && adv_m2 && !kill_m2;
  assign kill_m1 = m1_valid && adv_m2 && !kill_m2 &&
                   (m1_mis || (m1_jalr && !(m1_pt && m1_ptgt == m1_tgt)));
  // X only records a mispredict; the redirect happens from M1 (registered)
  assign kill_x  = 1'b0;

  // M2 result for W: CSR old value, slow-load data, or the M1 result
  logic [31:0] q_ldv, m2_wval;
  logic        m2_bm;                       // M1 Zbb / DIST result (m2_bres), written from W like MUL
  logic        m2_pm;                       // PMUL16_SHR (m2_mul set too)
  logic [31:0] m2_bres;
  always_comb begin
    logic [63:0] two;
    logic [31:0] sh;
    two = {q_w1, q_w0};
    sh  = 32'(two >> {m2_ea[1:0], 3'b000});
    case (m2_f3)
      3'b000:  q_ldv = {{24{sh[7]}}, sh[7:0]};
      3'b001:  q_ldv = {{16{sh[15]}}, sh[15:0]};
      3'b100:  q_ldv = {24'h0, sh[7:0]};
      3'b101:  q_ldv = {16'h0, sh[15:0]};
      default: q_ldv = sh;
    endcase
  end
`ifndef W1_NO_DOT4
  assign m2_wval = m2_csr ? cs_old : m2_mul ? (m2_pm ? pm_res : m2_dot ? dot_res : mul_lo) :
                   m2_bm ? m2_bres : m2_res;
`else
  assign m2_wval = m2_csr ? cs_old : m2_mul ? (m2_pm ? pm_res : mul_lo) : m2_bm ? m2_bres : m2_res;
`endif
  // the sequencer has just finished a load: its value goes to m2_res
  logic q_finish;
  assign q_finish = q == Q_DONE && !(q_xw && q_part == 2'd0) && !q_err && !m2_done;

  // --- sequencer ---
  logic [31:0] q_ea;                        // byte address of the word being handled
  logic        q_xw;                        // cross-word access
  logic [1:0]  m2_off;
  logic [2:0]  m2_nby;
  assign m2_off = m2_ea[1:0];
  assign m2_nby = (m2_f3[1:0] == 2'b00) ? 3'd1 : (m2_f3[1:0] == 2'b01) ? 3'd2 : 3'd4;
  assign q_xw   = ({1'b0, m2_off} + m2_nby) > 3'd4;
  logic m2_io;
  assign m2_io  = !(m2_st ? cacheable_wr(m2_ea) : cacheable_rd(m2_ea));
  // byte enables and data for the word being stored (part 0 / part 1)
  logic [7:0]  q_be8;
  logic [63:0] q_sd64;
  assign q_be8  = ((m2_nby == 3'd1) ? 8'h01 : (m2_nby == 3'd2) ? 8'h03 : 8'h0F) << m2_off;
  assign q_sd64 = {32'h0, m2_sd} << {m2_off, 3'b000};
  logic [3:0]  q_be;
  logic [31:0] q_sd, q_bm;
  assign q_be = q_part[0] ? q_be8[7:4] : q_be8[3:0];
  assign q_sd = q_part[0] ? q_sd64[63:32] : q_sd64[31:0];
  assign q_bm = {{8{q_be[3]}}, {8{q_be[2]}}, {8{q_be[1]}}, {8{q_be[0]}}};
  logic [IW-1:0] q_idx;
  assign q_idx = q_ea[IW+4:5];
  logic q_hit;                              // port B lookup result (in Q_LOOK2)
  assign q_hit = dc_valid[q_idx] && pb_tag == q_ea[31:IW+5];

  // port B address/write: sequencer, refill and fast-path store commit
  always_comb begin
    pb_we = 1'b0; pb_twe = 1'b0; pb_adr = q_ea[IW+4:2]; pb_wd = 32'h0; pb_twd = q_ea[31:IW+5];
    if (q == Q_REFILL || q == Q_RFIN) begin
      pb_adr = {q_idx, rf_beat};
      pb_wd  = rf_dat;
      pb_we  = rf_v;
      pb_twe = rf_v && rf_beat == 3'd7;
    end else if (q == Q_STORE) begin
      pb_wd = (pb_word & ~q_bm) | (q_sd & q_bm);
      pb_we = q_hit_q && !m2_io;
    end else if (q == Q_IDLE) begin
      pb_adr = m2_ea[IW+4:2];
      pb_wd  = m2_mword;
      pb_we  = m2_commit && m2_st && !m2_slow && m2_hit;
    end
  end
  logic q_hit_q;
  assign wq_push   = (m2_commit && m2_st && !m2_slow && !m2_dt) || (q == Q_STORE && !wq_full && !m2_io);
  assign wq_push_a = (q == Q_STORE) ? q_ea[31:2] : m2_ea[31:2];
  assign wq_push_d = (q == Q_STORE) ? q_sd : m2_sdw;
  assign wq_push_s = (q == Q_STORE) ? q_be : m2_bew;

  always_ff @(posedge clk) begin
    if (rst) begin
      q <= Q_IDLE; m2_done <= 1'b0; q_err <= 1'b0;
      d_cyc <= 1'b0; d_stb <= 1'b0; d_we <= 1'b0; d_cti <= 3'b000; d_loc <= 1'b0;
      wq_n <= 3'd0; wq_rp <= 2'd0; wq_wp <= 2'd0; wq_busy <= 1'b0;
      dc_valid <= '0; rf_v <= 1'b0;
    end else begin
      // ---- write buffer: push at commit, drain when the bus is free ----
      if (wq_push) begin
        wq_adr[wq_wp] <= wq_push_a; wq_dat[wq_wp] <= wq_push_d; wq_sel[wq_wp] <= wq_push_s;
        wq_wp <= wq_wp + 2'd1;
      end
      if (wq_busy) begin
        if (d_ack || d_err) begin d_cyc <= 1'b0; d_stb <= 1'b0; d_we <= 1'b0; wq_busy <= 1'b0; end
      end else if (wq_n != 3'd0 && !d_cyc) begin
        d_cyc <= 1'b1; d_stb <= 1'b1; d_we <= 1'b1; d_cti <= 3'b000;
        d_adr <= {wq_adr[wq_rp], 2'b00}; d_dat <= wq_dat[wq_rp]; d_sel <= wq_sel[wq_rp];
        d_loc <= 1'b0;                          // buffered stores are cacheable
        wq_rp <= wq_rp + 2'd1; wq_busy <= 1'b1;
      end
      wq_n <= wq_n + 3'(wq_push) - 3'(!wq_busy && wq_n != 3'd0 && !d_cyc);
      rf_v <= q == Q_REFILL && d_cyc && !d_we && d_ack && !d_err;
      rf_beat <= q_beat; rf_dat <= wb_dat_i;

      // ---- sequencer for the instruction in M2 ----
      if (m2_commit || m2_trap) begin
        m2_done <= 1'b0; q_err <= 1'b0; q <= Q_IDLE;
      end else begin
        case (q)
          Q_IDLE: if (m2_valid && !m2_exc && !irq_take && m2_needs_seq && !m2_done) begin
            q_part <= 2'd0; q_ea <= {m2_ea[31:2], 2'b00};
            if (m2_fence || m2_fencei) q <= Q_DRAIN;
            else if (m2_io) q <= m2_st ? Q_STORE : Q_IO;
            else q <= Q_LOOK;
          end
          Q_DRAIN: if (wq_empty && !d_cyc) begin m2_done <= 1'b1; q <= Q_DONE; end
          Q_LOOK:  q <= Q_LOOK2;                      // port B reads tag and word
          Q_LOOK2: begin
            q_hit_q <= q_hit;
            if (m2_st) q <= Q_STORE;
            else if (q_hit) begin
              if (q_part == 2'd0) q_w0 <= pb_word; else q_w1 <= pb_word;
              q <= Q_DONE;
            end else q <= Q_REFILL;
          end
          Q_REFILL: begin
            // wait for buffered stores, then an 8-beat burst into the line
            if (!d_cyc && wq_empty) begin
              d_cyc <= 1'b1; d_stb <= 1'b1; d_we <= 1'b0; d_cti <= 3'b010; d_sel <= 4'hF;
              d_adr <= {q_ea[31:5], 5'b00000}; q_beat <= 3'd0; d_loc <= 1'b0;
            end else if (d_cyc && !d_we) begin
              if (d_err) begin
                d_cyc <= 1'b0; d_stb <= 1'b0; d_cti <= 3'b000;
                q_err <= 1'b1; m2_done <= 1'b1; q <= Q_DONE;
              end else if (d_ack) begin
                q_beat <= q_beat + 3'd1; d_adr <= d_adr + 32'd4;
                if (q_beat == 3'd6) d_cti <= 3'b111;
                if (q_beat == 3'd7) begin
                  d_cyc <= 1'b0; d_stb <= 1'b0; d_cti <= 3'b000;
                  q <= Q_RFIN;
                end
              end
            end
          end
          Q_RFIN: begin                              // the last beat and the tag go in
            dc_valid[q_idx] <= 1'b1;
            q <= Q_LOOK;                             // look again: now a hit
          end
          Q_IO: begin
            // strongly ordered: earlier stores first, then one access
            if (!d_cyc && wq_empty) begin
              d_cyc <= 1'b1; d_stb <= 1'b1; d_we <= m2_st; d_cti <= 3'b000;
              d_adr <= q_ea; d_sel <= m2_st ? q_be : 4'hF; d_dat <= q_sd;
              d_loc <= tcm_win(q_ea); d_loc_it <= q_ea[31:14] == ITCM_BASE[31:14];
              d_loc_pop <= q_ea[13:TCM_AW+2] == '0;
            end else if (d_cyc && !wq_busy && (d_ack || d_err)) begin
              d_cyc <= 1'b0; d_stb <= 1'b0; d_we <= 1'b0;
              if (d_err) begin q_err <= 1'b1; m2_done <= 1'b1; q <= Q_DONE; end
              else begin
                if (q_part == 2'd0) q_w0 <= d_dat_i; else q_w1 <= d_dat_i;
                q <= Q_DONE;
              end
            end
          end
          Q_STORE: begin
            if (m2_io) q <= Q_IO;                      // uncached: a direct write
            else if (!wq_full) q <= Q_DONE;            // pushed (and written if present)
          end
          Q_DONE: begin
            if (!q_err && q_xw && q_part == 2'd0) begin
              q_part <= 2'd1; q_ea <= q_ea + 32'd4;
              q <= (m2_io) ? (m2_st ? Q_STORE : Q_IO) : Q_LOOK;
            end else m2_done <= 1'b1;
          end
          default: q <= Q_IDLE;
        endcase
      end
    end
  end

  // ====================================================================
  // CPU-side arbiter: D side first
  // ====================================================================
  // D-side requests to the ITCM / DTCM windows are answered here, a cycle
  // later, and never reach the bus (single words: they are uncached)
  // (the window, ITCM and populated flags are loaded with d_adr, so the
  // request and the ITCM read steal come straight from registers)
  logic d_err_i, d_ack_i, dl_win, dl_req, dl_ack, dl_err, dl_it, dl_pop, dl_rit;
  logic d_loc, d_loc_it, d_loc_pop;
  logic [31:0] d_dat_i;
  assign dl_win = d_loc;
  assign dl_it  = d_loc_it;
  assign dl_pop = d_loc_pop;
  assign dl_req = d_cyc && d_stb && dl_win && !dl_ack && !dl_err;
  assign dl_dt_rd = dl_req && !d_we && !dl_it && dl_pop;
  assign it_steal = dl_req && !d_we && dl_it && dl_pop;
  assign it_saddr = d_adr[TCM_AW+1:2];
  assign it_waddr = d_adr[TCM_AW+1:2];
  assign it_wdat  = d_dat;
  assign it_wbe   = (dl_req && d_we && dl_it && dl_pop) ? d_sel : 4'h0;
  always_ff @(posedge clk) begin
    dl_ack <= !rst && dl_req && dl_pop;
    dl_err <= !rst && dl_req && !dl_pop;
    dl_rit <= dl_it;
  end
  assign d_ack   = d_ack_i || dl_ack;
  assign d_dat_i = dl_ack ? (dl_rit ? it_q : dt_q) : wb_dat_i;
  // DTCM write port: the local port (only while M2 waits for it) or a
  // fast-path store at commit
  always_comb begin
    if (dl_req && d_we && !dl_it && dl_pop) begin
      dt_we = 1'b1; dt_wa = d_adr[TCM_AW+1:2]; dt_wd = d_dat; dt_be = d_sel;
    end else begin
      dt_we = m2_commit && m2_st && !m2_slow && m2_dt;
      dt_wa = m2_ea[TCM_AW+1:2]; dt_wd = m2_sdw; dt_be = m2_bew;
    end
  end
  wb_arb2 ARB(.clk(clk), .reset(rst),
              .m0_cyc(i_cyc), .m0_stb(i_stb), .m0_adr(i_adr), .m0_cti(i_cti),
              .m0_ack(i_ack), .m0_err(i_err),
              .m1_cyc(d_cyc && !dl_win), .m1_stb(d_stb), .m1_we(d_we), .m1_adr(d_adr), .m1_dat(d_dat),
              .m1_sel(d_sel), .m1_cti(d_cti), .m1_ack(d_ack_i), .m1_err(d_err_i),
              .s_cyc(wb_cyc), .s_stb(wb_stb), .s_we(wb_we), .s_adr(wb_adr), .s_dat(wb_dat_o),
              .s_sel(wb_sel), .s_cti(wb_cti), .s_ack(wb_ack), .s_err(wb_err));
  assign d_err = d_err_i || dl_err;

  // ====================================================================
  // pipeline registers
  // ====================================================================
  // who moves this cycle
  assign adv_m2   = !stall_m2;
  assign adv_x    = !stall_m2 && !stall_x;
  assign adv_d    = !stall_m2 && !stall_x && !stall_d;
  assign adv_d_in = adv_d;
  // JAL in D: redirect to pc + jimm (registered), unless older stages redirect
  logic d_jal_redir;
  // (unless the BTB already sent fetch to the right place)
  assign d_jal_redir = d_valid && dc_jal && !d_ill && !d_fault && adv_d && !kill_m2 && !kill_m1 && !kill_x &&
                       !d_jimm[1] && !(d_pt && d_ptgt == d_pc + d_jimm);
  assign kill_d = d_jal_redir;

  always_ff @(posedge clk) begin
    if (rst) begin
      d_valid <= 1'b0; x_valid <= 1'b0; m1_valid <= 1'b0; m2_valid <= 1'b0; w_valid <= 1'b0;
      rq_m2 <= 1'b0; rq_m1 <= 1'b0; rq_d <= 1'b0;
      bu_en <= 1'b0; bu_inval <= 1'b0; ras_push <= 1'b0; ras_pop <= 1'b0;
      x_m_done <= 1'b1; m1_held <= 1'b0; m1_redo <= 1'b0;
    end else if (!halt) begin
      // ---- redirect (registered) ----
      rq_m2 <= kill_m2; rq_m1 <= kill_m1; rq_d <= kill_d;
      rpc_m2 <= m2_redir_pc; rpc_m1t <= m1_tgt; rpc_m1n <= m1_link; rq_m1t <= m1_taken;
      rpc_d <= d_pc + d_jimm;
      rgh_m2 <= m2_snap; rgh_d <= d_snap;
      rgh_m1 <= m1_br ? {m1_snap[GH-2:0], m1_taken} : m1_snap;
      // ---- GShare training: as a branch leaves M1 ----
      pt_wr <= m1_leave && m1_br; pt_widx <= m1_pidx; pt_wctr <= pt_nctr;
      // ---- predictor training: as M1 moves on to M2 (registered values;
      // a killed or wrong-path instruction does not train) ----
      bu_en    <= m1_leave && m1_tr_en;
      bu_inval <= m1_leave && m1_tr_inv;
      bu_pc <= m1_pc; bu_tgt <= m1_tgt; bu_taken <= m1_taken; bu_type <= m1_btype;
      bu_hit <= m1_bh; bu_oc <= m1_bc; bu_och <= m1_bch; bu_gs <= m1_pctr[1];
      ras_push <= m1_leave && m1_call; ras_pop <= m1_leave && m1_ret; ras_val <= m1_link;

      // ---- W ----
      w_valid <= m2_commit;
      w_pc <= m2_pc; w_ir <= m2_ir; w_wb <= m2_wb; w_st <= m2_st && m2_commit;
      w_ea <= m2_ea; w_sdl <= m2_sdl; w_be <= m2_be;
      w_val <= m2_wval;
      w_rd <= m2_rd;

      // ---- M2 ----
      if (adv_m2) begin
        m2_valid <= m1_valid && !kill_m2;
        m2_pc <= m1_pc; m2_ir <= m1_ir; m2_rd <= m1_rd; m2_wb <= m1_wb; m2_snap <= m1_snap;
        m2_ld <= m1_ld; m2_st <= m1_st; m2_f3 <= m1_f3; m2_ea <= m1_ea; m2_sd <= m1_sd;
        m2_r1 <= m1_r1; m2_csr <= m1_csr; m2_mret <= m1_mret; m2_wfi <= m1_wfi;
        m2_fence <= m1_fence; m2_fencei <= m1_fencei;
        m2_exc <= m1_exc; m2_cause <= m1_cause;
        m2_tval <= (m1_tsrc == 2'd0) ? m1_pc : (m1_tsrc == 2'd1) ? m1_ir :
                   (m1_tsrc == 2'd2) ? m1_tgt : 32'h0;
        m2_slow <= m1_slow; m2_hit <= m1_hit && !m1_slow && !m1_dt; m2_dt <= m1_dt;
        m2_res <= m1_ld ? m1_ldv : m1_res;
        m2_mword <= m1_merged; m2_sdl <= m1_sdlog; m2_be <= m1_belog;
        m2_sdw <= m1_sdl; m2_bew <= m1_be; m2_mul <= m1_mul;
        m2_bm <= m1_bm != 4'd0 || m1_dist; m2_bres <= m1_dist ? m1_dres : m1_bres;
        m2_pm <= m1_pm; m2_psh <= m1_psh; m2_pc0 <= pc0; m2_pc1 <= pc1;
`ifndef W1_NO_DOT4
        m2_dot <= m1_dot;
`endif
      end else begin
        if (kill_m2) m2_valid <= 1'b0;
        if (q_finish && m2_ld) m2_res <= q_ldv;
      end

      // ---- M1 ----
      if (adv_m2) begin
        m1_held <= 1'b0;
        m1_redo <= 1'b0;
        if (adv_x) begin
          m1_valid <= x_valid && !kill_m2 && !kill_m1;
          m1_pc <= x_pc; m1_ir <= x_ir; m1_rd <= x_rd; m1_wb <= x_wb && !x_exc_e;
          m1_ld <= x_ld && !x_exc_e; m1_st <= x_st && !x_exc_e; m1_f3 <= x_f3;
          m1_ea <= x_ea; m1_sd <= xb; m1_r1 <= xa; m1_res <= x_res;
          m1_dt <= x_ea[31:TCM_AW+2] == DTCM_BASE[31:TCM_AW+2];
          m1_csr <= x_csr && !x_exc_e; m1_mret <= x_mret && !x_exc_e; m1_wfi <= x_wfi && !x_exc_e;
          m1_fence <= x_fence && !x_fencei && !x_exc_e; m1_fencei <= x_fencei && !x_exc_e;
          m1_exc <= x_exc; m1_cause <= x_cause; m1_tsrc <= x_tsrc; m1_tgt <= x_tgt;
          m1_jalr <= x_jalr && !x_exc_e; m1_pt <= x_pt; m1_ptgt <= x_ptgt;
          m1_bh <= x_bh; m1_bc <= x_bc; m1_bch <= x_bch;
          m1_pidx <= x_pidx; m1_pctr <= x_pctr; m1_snap <= x_snap; m1_br <= x_br && !x_exc_e;
          m1_mis <= x_mispred; m1_taken <= x_act_taken; m1_link <= x_link;
          m1_mul <= x_mul && !x_exc_e; m1_ma <= xa; m1_mb <= xb; m1_bm <= x_bm;
          m1_pm <= x_pm; m1_psh <= x_psh; m1_dist <= x_dist && !x_exc_e;
`ifndef W1_NO_DOT4
          m1_dot <= x_dot;
`endif
          m1_tr_en  <= !x_exc && x_cti && (x_act_taken || x_pt);
          m1_tr_inv <= !x_exc_e && !x_cti && x_pt;
          m1_call <= !x_exc_e && x_call; m1_ret <= !x_exc_e && x_ret;
          m1_btype <= x_br ? 2'd0 : x_jal ? 2'd1 : x_ret ? 2'd3 : 2'd2;
        end else m1_valid <= 1'b0;                   // X waits: bubble
      end else begin
        if (kill_m2) m1_valid <= 1'b0;
        // frozen: keep this cycle's lookup; a sequencer RAM write makes it stale
        if (!m1_held) begin m1_held <= 1'b1; m1_word_c <= m1_word; m1_hit_c <= m1_hit; end
        // a RAM write by the sequencer, or a store overlap seen while frozen
        // (that store may leave W before M1 moves on), makes M1 redo
        if (pb_we || (dt_we && !m2_commit) || m1_conf) m1_redo <= 1'b1;
      end

      // ---- X ----
      if (adv_x) begin
        x_m_done <= 1'b1;
        if (adv_d) begin
          x_valid <= d_valid && !kill_m2 && !kill_m1 && !kill_x;
          x_pc <= d_pc; x_ir <= d_ir; x_rd <= dc_rd; x_f3 <= dc_f3;
          x_alu_op <= (d_bx != 3'd0) ? 4'd9 + {1'b0, d_bx} : dc_alu_op;
          x_bm  <= (d_ill || (d_bm >= 4'd4 && d_bm <= 4'd6)) ? 4'd0 : d_bm;
          x_ext <= (!d_ill && d_bm >= 4'd4 && d_bm <= 4'd6) ? 2'(d_bm - 4'd3) : 2'd0;
          x_m_op <= dc_m_op;
          // a result leaving M2 now (final: X only moves when M2 does) is
          // taken here, so X selects among two forwarded values, not three
          x_r1 <= (m2_valid && m2_wb && m2_rd != 5'd0 && m2_rd == dc_rs1) ? m2_wval : d_r1w;
          x_r2 <= dc_opi ? d_iimm :
                  (m2_valid && m2_wb && m2_rd != 5'd0 && m2_rd == dc_rs2) ? m2_wval : d_r2w;
          x_iimm <= d_iimm; x_simm <= d_simm; x_bimm <= d_bimm;
          x_fault <= d_fault; x_ill <= d_ill && !d_fault;
          x_ld <= dc_ld; x_st <= dc_st; x_br <= dc_br; x_jal <= dc_jal; x_jalr <= dc_jalr;
          x_csr <= dc_csr && !d_ill;
          // MUL goes down the pipeline; MULH* and divides use the iterative unit
          x_m   <= dc_m && !d_ill && dc_m_op != 3'd0;
`ifndef W1_NO_DOT4
          x_mul <= (dc_m && !d_ill && dc_m_op == 3'd0) || (d_xg && (dc_f3 == 3'd2 || dc_f3 == 3'd4));
          x_dot <= d_xg && dc_f3 == 3'd4;
`else
          x_mul <= (dc_m && !d_ill && dc_m_op == 3'd0) || (d_xg && dc_f3 == 3'd2);
`endif
          x_pm  <= d_xg && dc_f3 == 3'd2; x_psh <= d_ir[28:25];
          x_p16 <= (d_xg && dc_f3 == 3'd0) ? 2'd1 : (d_xg && dc_f3 == 3'd1) ? 2'd2 : 2'd0;
          x_dist <= d_xg && dc_f3 == 3'd3;
          x_mret <= dc_mret; x_sys <= dc_sys && !d_ill;
          x_wfi <= d_ir == 32'h1050_0073 || d_ir == 32'h1000_0073;   // WFI (+ old alias)
          x_fence <= dc_fence; x_fencei <= dc_fence && dc_f3 == 3'b001;
          x_wb <= d_wb && !(dc_jal && d_jimm[1]);
          x_jalmis <= dc_jal && d_jimm[1] && !d_ill; x_jtgt <= d_pc + d_jimm;
          // a JAL redirected in D counts as predicted to its target
          x_ptok_br  <= d_povr || d_ptgt == d_pc + d_bimm;
          x_usek <= dc_lui || dc_auipc || dc_jal || dc_jalr;
          x_k    <= dc_lui ? d_uimm : dc_auipc ? d_pc + d_uimm : d_pc + 32'd4;
          x_pt_nocti <= d_pt && !(dc_br || dc_jal || dc_jalr);
          x_pt   <= (dc_jal && !d_jimm[1]) ? 1'b1 : d_pt;
          x_bh   <= d_bh; x_bc <= d_bc; x_bch <= d_bch;
          x_pidx <= d_pidx; x_pctr <= d_pctr; x_snap <= d_snap;
          x_ptgt <= (dc_jal && !d_jimm[1]) ? d_pc + d_jimm : d_ptgt;
          x_m_done <= !(dc_m && !d_ill && dc_m_op != 3'd0);
          // forwarding for the instruction entering X: next M1 = this X,
          // next M2 = this M1, next W = this M2
          fa_m1 <= x_valid && x_wb && !x_ld && !x_mul && x_bm == 4'd0 && !x_dist && x_rd != 5'd0 && x_rd == dc_rs1;
          fb_m1 <= !dc_opi && x_valid && x_wb && !x_ld && !x_mul && x_bm == 4'd0 && !x_dist && x_rd != 5'd0 && x_rd == dc_rs2;
          fa_m2 <= m1_valid && m1_wb && !m1_csr && !m1_mul && m1_bm == 4'd0 && !m1_dist && m1_rd != 5'd0 && m1_rd == dc_rs1;
          fb_m2 <= !dc_opi && m1_valid && m1_wb && !m1_csr && !m1_mul && m1_bm == 4'd0 && !m1_dist && m1_rd != 5'd0 && m1_rd == dc_rs2;
        end else begin
          x_valid <= 1'b0;                           // D waits (load-use): bubble
        end
      end else begin
        // X waits. Under an M2 stall, M1 and M2 are frozen too (their
        // values stay and a slow load's result arrives in m2_res). Under an
        // M-unit wait the older stages drain: keep every forwarded value.
        if (!stall_m2) begin
          x_r1 <= xa; x_r2 <= xb;
          fa_m1 <= 1'b0; fa_m2 <= 1'b0; fb_m1 <= 1'b0; fb_m2 <= 1'b0;
        end
        if (md_done && md_own) x_m_done <= 1'b1;
        if (kill_m2 || kill_m1) x_valid <= 1'b0;
      end

      // ---- D ----
      if (adv_d) begin
        // a redirect decided now (kill_*) or taking effect now (redir_q):
        // F2 holds a wrong-path instruction
        d_valid <= f2_ok && !kill_m2 && !kill_m1 && !kill_x && !kill_d && !redir_q;
        d_pc <= f2_pc; d_ir <= f2_insn; d_fault <= f2_fault;
        d_pt <= f2_pt; d_ptgt <= f2_ptgt; d_povr <= f2_povr; d_bh <= f2_bh; d_bc <= f2_bc; d_bch <= f2_bch;
        d_pidx <= f2_pidx; d_pctr <= f2_pctr; d_snap <= fe_ghr;
        d_fresh <= 1'b1;
      end else begin
        if (kill_m2 || kill_m1 || kill_x) d_valid <= 1'b0;
        d_fresh <= 1'b0; d_h1 <= d_r1w; d_h2 <= d_r2w;
      end
    end
  end

  // ---- performance counters (mhpmcounter3..10) ----
  //  3 mispredicts (redirect from M1)   4 I$ misses        5 D$ refills
  //  6 load-use stall cycles            7 M-unit wait cycles
  //  8 M2 stall cycles                  9 JAL redirects in D (BTB missed)
  // 10 fetch bubbles (X gets nothing although nothing is stalled)
  logic [7:0] ev;
  assign ev = {adv_d && !d_valid && !kill_m2 && !kill_m1,
               kill_d,
               stall_m2,
               stall_x && !stall_m2,
               stall_d && !stall_x && !stall_m2,
               q == Q_LOOK2 && !q_hit && !m2_st && !m2_io,
               fe_imiss,
               kill_m1};
  // (the events are registered first: the counters run a cycle behind, and
  // the stall logic does not reach their enables)
`ifdef W1_NO_HPM
  // a build without the event counters (Zihpm lets them read 0)
  assign hpm = '0;
`else
  logic [7:0] ev_q;
  always_ff @(posedge clk) ev_q <= rst ? 8'h0 : ev & {8{!halt}};
  always_ff @(posedge clk)
    for (int i = 0; i < 8; i++)
      if (rst) hpm[i] <= 32'h0; else if (ev_q[i]) hpm[i] <= hpm[i] + 32'd1;
`endif

  // a write-back to the register file (W)
  assign w_we = w_valid && w_wb && w_rd != 5'd0 && !halt;

  // ---- trace ----
  assign tr_valid = w_valid;
  assign tr_pc = w_pc; assign tr_insn = w_ir; assign tr_rd = w_ir[11:7];
  assign tr_wben = w_valid && w_wb; assign tr_wv = w_val;
  assign tr_st = w_valid && w_st;
  assign tr_sa = w_ea; assign tr_sd = w_sdl; assign tr_sbe = w_be;
endmodule
`default_nettype wire
