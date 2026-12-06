// w1_fetch.sv — v2 core fetch: F1 (PC register -> I$ RAM address) and F2
// (tag compare, instruction out). Direct-mapped I$, 32-byte lines, 8-beat
// Wishbone refills.
//
// * The RAM address is the F1 PC register itself: nothing in front of it.
// * While D is stalled, F2 keeps its instruction in a hold register (the RAM
//   is meanwhile reading the next address), so no stall reaches the RAM.
// * A miss in F2 replays: F1 goes back to the missing PC, F2 empties, and F1
//   waits until the refill is done.
// * `kill` (this cycle) empties F2 and stops F1; `redir` (registered by the
//   core, next cycle) loads F1 with the new PC.
// * A refill that ends in a bus error marks its line: fetching from it gives
//   an instruction with `fault` set (instruction access fault at commit).
// * Prediction in F1: a 512-entry BTB (block RAM); a predicted-taken entry
//   loads its target straight into the next F1 PC (no bubble). A branch's
//   direction comes from GShare (8192 counters, 9 history bits), returns use
//   the 8-entry return-address stack. The core checks every prediction and
//   trains the BTB, GShare and the stack.
// * The BTB entry for the F1 PC is read a cycle ahead, for both possible
//   next PCs (PC + 4, and the predicted target), and the taken bit picks
//   one, so the F1 loop is tag compare -> select. A training write can leave
//   that entry one write behind: that is only a wrong prediction, which the
//   core catches like any other.
`default_nettype none
module w1_fetch #(
  parameter int          LINES    = 256,
`ifdef W1_BTB_N
  parameter int          BN       = `W1_BTB_N,
`else
  parameter int          BN       = 512,    // BTB entries (block RAM)
`endif
  parameter int          GH       = 13,     // GShare index bits (2^GH counters)
  parameter logic [31:0] ITCM_BASE = 32'h0002_0000,
  parameter int          TCM_AW   = 11,     // ITCM words: 2^TCM_AW (8 KB)
  parameter logic [31:0] RESET_PC = 32'h0001_0000
) (
  input  logic        clk,
  input  logic        rst,
  input  logic        hold,                 // D does not take F2 this cycle
  input  logic        kill,                 // a redirect was decided this cycle
  input  logic        redir,                // registered redirect: F1 <= redir_pc
  input  logic [31:0] redir_pc,
  input  logic [GH-1:0] redir_ghr,          // history to restart with
  input  logic        inval_all,            // FENCE.I
  // ITCM data side (the core's local port): a read takes F1's read port for
  // a cycle (F1 waits), a write uses the write port
  input  logic        it_steal,
  input  logic [TCM_AW-1:0] it_saddr,
  input  logic [3:0]  it_wbe,
  input  logic [TCM_AW-1:0] it_waddr,
  input  logic [31:0] it_wdat,
  output logic [31:0] it_q,
  output logic        f2_ok,                // F2 holds a valid instruction for D
  output logic [31:0] f2_pc,
  output logic [31:0] f2_insn,
  output logic        f2_fault,
  output logic        imiss,                // an I$ miss started a refill (event counter)
  output logic        f2_pt,                // F2's instruction was predicted taken
  output logic [31:0] f2_ptgt,              //   to this target ...
  output logic        f2_povr,              //   ... or F2 filled it in: its own branch target
  output logic        f2_bh,                // F2's BTB entry was a branch entry ...
  output logic [1:0]  f2_bc,                // ... with this counter (back with training)
  output logic [1:0]  f2_bch,               // ... and this chooser
  output logic [GH-1:0] f2_pidx,            // GShare index and counter F2's instruction
  output logic [1:0]  f2_pctr,              //   was predicted with (back with training)
  output logic [GH-1:0] ghr,                // history before F2's instruction
  // training from the core (registered there)
  input  logic        bu_en,                // a control transfer resolved: write its entry
  input  logic        bu_inval,             // a non-jump was predicted taken: drop the entry
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] bu_pc,                // BTB index and tag
  input  logic [31:0] bu_tgt,
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [1:0]  bu_type,              // 0 branch, 1 JAL, 2 JALR, 3 return
  input  logic        bu_taken,
  input  logic        bu_hit,               // at fetch, its entry was a branch entry ...
  input  logic [1:0]  bu_oc,                // ... with this counter
  input  logic [1:0]  bu_och,               // ... and this chooser
  input  logic        bu_gs,                // GShare's guess for it at fetch
  input  logic        pt_wr,                // GShare training: write this counter
  input  logic [GH-1:0] pt_widx,
  input  logic [1:0]  pt_wctr,
  input  logic        ras_push,
  input  logic [31:0] ras_val,
  input  logic        ras_pop,
  // Wishbone master (read bursts)
  output logic        wb_cyc, wb_stb,
  output logic [31:0] wb_adr,
  output logic [2:0]  wb_cti,
  input  logic        wb_ack, wb_err,
  input  logic [31:0] wb_dat_i
);
  localparam int IW = $clog2(LINES);
  localparam int TW = 32 - IW - 5;

  logic [31:0]      data [0:LINES*8-1];
  logic [TW-1:0]    tags [0:LINES-1];
  logic [LINES-1:0] valid;

  logic [31:0]   f1_pc;

  // ---- BTB and return-address stack ----
  localparam int IB = $clog2(BN);           // index pc[IB+1:2], tag the 8 bits above
  // An entry is 34 bits: {tag, target[21:2], type, counter, chooser}; the
  // target's upper bits are the PC's (a jump across a 4 MB boundary
  // mispredicts once and is caught like any wrong target). A branch's
  // direction is the entry's own 2-bit counter or GShare's, whichever its
  // 2-bit chooser trusts (chooser[1] set: GShare). There is no valid bit: an
  // all-zero entry is a branch that trusts its counter 0, which never
  // predicts taken, so the RAMs start zeroed and an invalidation writes zero.
  typedef struct packed {
    logic [7:0]  tag;
    logic [19:0] tgt;
    logic [1:0]  typ;                       // 0 branch, 1 JAL, 2 JALR, 3 return
    logic [1:0]  ctr;
    logic [1:0]  ch;
  } bte_t;
  // Two copies in block RAM, written together: one reads the entry for
  // PC + 4, the other the one for the predicted target, both a cycle ahead;
  // the taken bit of that cycle (pt_q) picks the entry for the F1 PC.
  logic [33:0]   bt_s [BN];
  logic [33:0]   bt_t [BN];
  initial for (int i = 0; i < BN; i++) begin bt_s[i] = 34'h0; bt_t[i] = 34'h0; end
  (* ram_style = "registers" *) logic [31:0]   ras [8];
  logic [2:0]    ras_sp;                    // points at the top entry
  logic [31:0]   ras_top;                   // = ras[ras_sp], as a register
  logic [33:0]   rd_s, rd_t;
  logic          pt_q;
  bte_t          bq;                        // the entry for the F1 PC
  // F1 held by D (hold, late in the cycle) keeps the entry it has (bq_sv)
  // instead of reading it again: the read addresses then depend on
  // registered conditions only (redirect, correction, refill, ITCM steal)
  bte_t          bq_sv;
  logic          sel_sv, rd_hold;
  assign bq = sel_sv ? bq_sv : pt_q ? rd_t : rd_s;
  assign rd_hold = redir || ovr_q || f1_wait;
  logic [IB-1:0] f1_bi, bu_bi, ra_s, ra_t, hold_bi;
  logic [7:0]    f1_tag, bu_tag;
  assign f1_bi = f1_pc[IB+1:2];  assign f1_tag = f1_pc[IB+9:IB+2];
  assign bu_bi = bu_pc[IB+1:2];  assign bu_tag = bu_pc[IB+9:IB+2];
  logic          f1_hit, f1_pt;
  logic [31:0]   f1_ptgt, f1_next;
  assign f1_hit  = bq.tag == f1_tag;
  assign f1_pt   = f1_hit && (bq.typ != 2'd0 || (bq.ch[1] ? f1_pctr[1] : bq.ctr[1]));
  assign f1_ptgt = (bq.typ == 2'd3) ? ras_top : {f1_pc[31:22], bq.tgt, 2'b00};
  assign f1_next = f1_pt ? f1_ptgt : f1_pc + 32'd4;
  logic          f1_adv;                     // F1 moves on to f1_next (if no miss or kill)
  logic          ovr_q;                      // GShare correction this cycle (below)
  logic [31:0]   ovr_pc;
  // read addresses: PC + 4 (or, F1 waiting or redirected, the PC F1 will
  // hold) and the predicted target
  assign hold_bi = redir ? redir_pc[IB+1:2] : ovr_q ? ovr_pc[IB+1:2] : f1_bi;
  assign ra_s    = rd_hold ? hold_bi : f1_bi + IB'(1);
  assign ra_t    = (bq.typ == 2'd3) ? ras_top[IB+1:2] : bq.tgt[IB-1:0];
  // training: the counter and chooser seen at fetch come back with the
  // branch (and GShare's guess then), so a write needs no read. A new branch
  // entry starts weakly taken, trusting its own counter; the chooser moves
  // toward whichever of the two was right when they disagreed.
  logic          bu_wr, bu_bok, bu_gok;
  bte_t          bu_e;
  logic [1:0]    bu_ctr, bu_ch;
  assign bu_bok = bu_oc[1] == bu_taken;
  assign bu_gok = bu_gs == bu_taken;
  always_comb begin
    if (!bu_hit || bu_type != 2'd0) begin
      bu_ctr = 2'd2; bu_ch = 2'd1;
    end else begin
      if (bu_taken)  bu_ctr = (bu_oc == 2'd3) ? 2'd3 : bu_oc + 2'd1;
      else           bu_ctr = (bu_oc == 2'd0) ? 2'd0 : bu_oc - 2'd1;
      if (bu_gok && !bu_bok)      bu_ch = (bu_och == 2'd3) ? 2'd3 : bu_och + 2'd1;
      else if (bu_bok && !bu_gok) bu_ch = (bu_och == 2'd0) ? 2'd0 : bu_och - 2'd1;
      else                        bu_ch = bu_och;
    end
  end
  assign bu_wr = bu_en || bu_inval;
  assign bu_e  = bu_inval ? '0 : {bu_tag, bu_tgt[21:2], bu_type, bu_ctr, bu_ch};
  always_ff @(posedge clk) begin
    if (bu_wr) bt_s[bu_bi] <= bu_e;
    rd_s <= bt_s[ra_s];
  end
  always_ff @(posedge clk) begin
    if (bu_wr) bt_t[bu_bi] <= bu_e;
    rd_t <= bt_t[ra_t];
  end
  logic          f2_pt_q, hold_pt, f2_bh_q, hold_bh;
  logic [1:0]    f2_bch_q, hold_bch;
  logic [1:0]    f2_bc_q, hold_bc;
  logic [31:0]   f2_ptgt_q, hold_ptgt;
  logic          f2_pt_r;                   // what F1 did (before GShare)
  logic [31:0]   f2_ptgt_r;
  assign f2_pt_r   = f2_held ? hold_pt : f2_pt_q;
  assign f2_ptgt_r = f2_held ? hold_ptgt : f2_ptgt_q;
  assign f2_bh   = f2_held ? hold_bh : f2_bh_q;
  assign f2_bc   = f2_held ? hold_bc : f2_bc_q;
  assign f2_bch  = f2_held ? hold_bch : f2_bch_q;

  // ---- GShare direction for F1, F2 filling in branches the BTB missed ----
  // 2^GH two-bit counters indexed by PC ^ history. Like the BTB, two block
  // RAM copies are read a cycle ahead, one for PC + 4 and one for the
  // predicted target (pt_q picks), so F1's taken bit is "BTB hit and (a jump,
  // or GShare says taken)" with no extra cycle. The newest HL history bits go
  // into the index's upper bits; every read keeps its index, which travels
  // with the instruction so training writes the counter that predicted it.
  // F2 knows a conditional branch from its own instruction word and works
  // out its target: a branch GShare says is taken but F1 could not send
  // (no BTB entry) is handed on as predicted taken and, a cycle later
  // (ovr_q), F1 restarts at the target: 2 cycles instead of a mispredict.
  // The history takes each branch's predicted direction as it leaves F2; the
  // core restores it on a redirect (from the instruction that redirects).
`ifdef GS_HL
  localparam int HL = `GS_HL;               // (simulation experiments)
`else
  localparam int HL = 9;                    // history bits used in the index
`endif
  logic [1:0]    pht_s [1 << GH];
  logic [1:0]    pht_t [1 << GH];
  initial for (int i = 0; i < (1 << GH); i++) begin pht_s[i] = 2'd1; pht_t[i] = 2'd1; end
  logic [GH-1:0] gh_x, pa_s, pa_t, pi_s, pi_t, f1_pidx, f2_pidx_q, hold_pidx;
  logic [1:0]    pr_s, pr_t, f1_pctr, f2_pctr_q, hold_pctr;
  /* verilator lint_off UNUSEDSIGNAL */
  logic [31:0]   hold_pc;                   // only its index bits are used
  /* verilator lint_on UNUSEDSIGNAL */
  // (a redirect's target is read with the history being restored, not the
  // wrong-path one: the same branch then always lands on the same counter)
  logic [HL-1:0] gh_r;
  assign gh_r    = redir ? redir_ghr[HL-1:0] : ghr[HL-1:0];
  assign gh_x    = GH'(gh_r) << (GH - HL);
  assign hold_pc = redir ? redir_pc : ovr_q ? ovr_pc : f1_pc;

  // both candidates are formed with the history first: the late f1_adv
  // (D's stall through `hold`) only drives the last select
  logic [GH-1:0] pa_seq, pa_hold;
  assign pa_seq  = (f1_pc[GH+1:2] + GH'(1)) ^ gh_x;
  assign pa_hold = hold_pc[GH+1:2] ^ gh_x;
  assign pa_s    = rd_hold ? pa_hold : pa_seq;
  assign pa_t    = f1_ptgt[GH+1:2] ^ gh_x;
  always_ff @(posedge clk) begin
    if (pt_wr) pht_s[pt_widx] <= pt_wctr;
    pr_s <= pht_s[pa_s];
  end
  always_ff @(posedge clk) begin
    if (pt_wr) pht_t[pt_widx] <= pt_wctr;
    pr_t <= pht_t[pa_t];
  end
  always_ff @(posedge clk) begin pi_s <= pa_s; pi_t <= pa_t; end
  logic [1:0]    pc_sv;
  logic [GH-1:0] pi_sv;
  assign f1_pctr = sel_sv ? pc_sv : pt_q ? pr_t : pr_s;
  assign f1_pidx = sel_sv ? pi_sv : pt_q ? pi_t : pi_s;
  always_ff @(posedge clk) begin
    bq_sv <= bq; pc_sv <= f1_pctr; pi_sv <= f1_pidx;
    sel_sv <= !rst && hold && !rd_hold;
  end
  assign f2_pidx = f2_held ? hold_pidx : f2_pidx_q;
  assign f2_pctr = f2_held ? hold_pctr : f2_pctr_q;
  logic          f2_isbr, f2_ovr;
  logic [31:0]   f2_btgt;
  // predecode reads the word without the bus-error mux: a faulting fetch
  // traps at commit, and that redirect drops whatever F2 filled in for it
  /* verilator lint_off UNUSEDSIGNAL */
  logic [31:0]   f2_pw;                     // opcode and branch offset bits only
  /* verilator lint_on UNUSEDSIGNAL */
  assign f2_pw   = f2_held ? hold_ir : f2_itcm_q ? it_q : rd_word;
  assign f2_isbr = f2_pw[6:0] == 7'b1100011;
  assign f2_btgt = f2_pc + {{20{f2_pw[31]}}, f2_pw[7], f2_pw[30:25], f2_pw[11:8], 1'b0};
  assign f2_ovr  = f2_isbr && !f2_bh && f2_pctr[1];   // no BTB branch entry
  // what D gets: taken when F2 fills in, otherwise what F1 did
  assign f2_pt   = f2_ovr ? 1'b1 : f2_pt_r;
  // (a filled-in branch's target is its own: D checks pc + offset, so the
  // adder below only feeds F2's restart address)
  assign f2_ptgt = f2_ptgt_r;
  assign f2_povr = f2_ovr;
  logic          f2_hand;                   // F2's instruction goes to D this cycle
  assign f2_hand = hit && !hold && !kill && !redir && !ovr_q;
  always_ff @(posedge clk) begin
    if (rst) begin
      ghr <= '0; ovr_q <= 1'b0;
    end else begin
      ovr_q  <= f2_hand && f2_ovr;
      ovr_pc <= f2_btgt;
      if (redir) ghr <= redir_ghr;
      else if (f2_hand && f2_isbr) ghr <= {ghr[GH-2:0], f2_pt};
    end
  end
`ifdef W1_STATS
  int n_ovr;
  always_ff @(posedge clk) if (rst) n_ovr <= 0; else if (ovr_q) n_ovr <= n_ovr + 1;
  final $display("#GSHARE corrections=%0d", n_ovr);
`endif

  always_ff @(posedge clk) begin
    if (rst) begin
      ras_sp <= 3'd0;
      pt_q <= 1'b0;
    end else begin
      // a call pushes its link, a return pops (both: a co-routine jump)
      if (ras_push) ras_top <= ras_val;
      else if (ras_pop) ras_top <= ras[ras_sp - 3'd1];
      if (ras_pop && ras_push) ras[ras_sp] <= ras_val;
      else if (ras_push) begin ras[ras_sp + 3'd1] <= ras_val; ras_sp <= ras_sp + 3'd1; end
      else if (ras_pop) ras_sp <= ras_sp - 3'd1;
      pt_q <= f1_adv && f1_pt;
    end
  end
  logic          f2_valid, f2_held;
  logic [31:0]   rd_word, hold_ir;
  logic [TW-1:0] rd_tag;
  logic          hold_fault;

  // refill
  logic          refill, stale, refill_end, miss_q;
  assign imiss = miss_q;
  logic [2:0]    beat;
  logic [IW-1:0] fill_idx;
  logic [TW-1:0] fill_tag;
  logic          err_v;
  logic [26:0]   err_line;
  // refill beats are written one cycle after their ACK (registered), so the
  // bus handshake does not reach the RAM write and valid-bit enables
  logic          wr_v, wr_last;
  logic [2:0]    wr_beat;
  logic [31:0]   wr_dat;

  // F2 lookup
  logic [IW-1:0] f2_idx;
  logic          tag_hit, err_hit, hit, miss;
  assign f2_idx  = f2_pc[IW+4:5];
  assign tag_hit = rd_valid && rd_tag == f2_pc[31:IW+5];
  assign err_hit = err_v && f2_pc[31:5] == err_line;
  assign hit     = f2_valid && (f2_held || f2_itcm_q || tag_hit || err_hit);
  assign miss    = f2_valid && !f2_held && !f2_itcm_q && !tag_hit && !err_hit && !ovr_q;
  assign f2_ok   = hit && !ovr_q;            // not the instruction a correction drops
  assign f2_insn = f2_held ? hold_ir : f2_itcm_q ? it_q : (err_hit ? 32'h0 : rd_word);
  assign f2_fault = f2_held ? hold_fault : !f2_itcm_q && err_hit;

  // (an I$ miss or a kill can load a wrong `bq`: F1 then waits for the
  // refill, or is redirected next cycle, and `bq` is read again meanwhile)
  logic          f1_wait;                    // F1 cannot fetch: refill, or ITCM read stolen
  assign f1_wait = refill || it_steal;
  assign f1_adv = !redir && !ovr_q && !hold && !f1_wait;

  // F2's data registers load whenever F1 hands on, and the hold copies
  // whenever F2 is not holding: neither waits for the I$ tag compare. After a
  // redirect, kill or miss F2 is invalid (a miss has taken its index and PC
  // the same cycle); the hold copies are only read once f2_held is set.
  always_ff @(posedge clk) begin
    if (!hold && !f1_wait) begin
      f2_pc <= f1_pc; f2_pt_q <= f1_pt; f2_ptgt_q <= f1_ptgt; f2_itcm_q <= f1_itcm;
      f2_bh_q <= f1_hit && bq.typ == 2'd0; f2_bc_q <= bq.ctr; f2_bch_q <= bq.ch;
      f2_pidx_q <= f1_pidx; f2_pctr_q <= f1_pctr;
    end
    if (!f2_held) begin
      hold_ir <= f2_insn; hold_fault <= f2_fault;
      hold_pt <= f2_pt_q; hold_ptgt <= f2_ptgt_q; hold_bh <= f2_bh_q; hold_bc <= f2_bc_q;
      hold_bch <= f2_bch_q;
      hold_pidx <= f2_pidx_q; hold_pctr <= f2_pctr_q;
    end
  end

  // ---- ITCM: fetched in one cycle, never misses ----
  logic [31:0]   itcm [1 << TCM_AW];
  logic          f1_itcm, f2_itcm_q;
  assign f1_itcm = f1_pc[31:TCM_AW+2] == ITCM_BASE[31:TCM_AW+2];
  always_ff @(posedge clk) begin
    for (int b = 0; b < 4; b++) if (it_wbe[b]) itcm[it_waddr][8*b +: 8] <= it_wdat[8*b +: 8];
    it_q <= itcm[it_steal ? it_saddr : f1_pc[TCM_AW+1:2]];
  end

  // the RAM reads at the F1 PC every cycle; the valid bit is read with the
  // tag (a refill or FENCE.I that changes it is always followed by a refetch)
  logic rd_valid;
  always_ff @(posedge clk) begin
    rd_word  <= data[f1_pc[IW+4:2]];
    rd_tag   <= tags[f1_pc[IW+4:5]];
    rd_valid <= valid[f1_pc[IW+4:5]];
  end

  always_ff @(posedge clk) begin
    if (rst) begin
      f1_pc <= RESET_PC; f2_valid <= 1'b0; f2_held <= 1'b0;
      valid <= '0; refill <= 1'b0; err_v <= 1'b0; refill_end <= 1'b0; wr_v <= 1'b0; wr_last <= 1'b0;
      miss_q <= 1'b0;
      wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_cti <= 3'b000;
    end else begin
      // ---- pipeline ----
      if (redir) begin
        f1_pc <= redir_pc; f2_valid <= 1'b0; f2_held <= 1'b0;
      end else if (kill) begin
        f2_valid <= 1'b0; f2_held <= 1'b0;
      end else if (ovr_q) begin
        f1_pc <= ovr_pc; f2_valid <= 1'b0; f2_held <= 1'b0;   // GShare correction
      end else if (miss) begin
        f1_pc <= f2_pc; f2_valid <= 1'b0;                  // replay after the refill
      end else if (!hold && !f1_wait) begin
        f2_valid <= 1'b1; f2_held <= 1'b0;
        f1_pc <= f1_next;
      end else if (!hold && f1_wait) begin
        f2_valid <= 1'b0; f2_held <= 1'b0;                  // D took F2; F1 waits
      end else if (hit && !f2_held) begin
        f2_held <= 1'b1;
      end

      // ---- refill ----
      if (refill_end) refill_end <= 1'b0;
      // a miss is registered first; the refill starts a cycle later (F1 waits
      // on `refill` from the miss cycle on)
      miss_q <= miss && !refill;
      // the line's index, tag and beat count load whenever no refill runs,
      // so only `refill` waits for the tag compare (refill_end is already
      // low outside a refill)
      if (!refill) begin
        stale <= 1'b0; beat <= 3'd0;
        fill_idx <= f2_idx; fill_tag <= f2_pc[31:IW+5];
      end
      // (a miss only starts a refill when none runs, and miss_q / refill
      // below only act during one: separate ifs keep the tag compare out of
      // the bus registers' enables)
      if (miss && !refill) refill <= 1'b1;
      if (miss_q) begin
        wb_adr <= {fill_tag, fill_idx, 5'b00000};
        wb_cyc <= 1'b1; wb_stb <= 1'b1; wb_cti <= 3'b010;
      end else if (refill) begin
        if (wb_err) begin
          wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_cti <= 3'b000;
          err_v <= 1'b1; err_line <= {fill_tag, fill_idx};
          refill_end <= 1'b1;
        end else if (wb_ack) begin
          beat <= beat + 3'd1; wb_adr <= wb_adr + 32'd4;
          if (beat == 3'd6) wb_cti <= 3'b111;
          if (beat == 3'd7) begin wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_cti <= 3'b000; end
        end
        if (refill_end) refill <= 1'b0;             // the last beat is in the RAM now
      end
      wr_v <= refill && wb_ack && !wb_err; wr_beat <= beat; wr_dat <= wb_dat_i;
      wr_last <= refill && wb_ack && !wb_err && beat == 3'd7;
      if (wr_v) data[{fill_idx, wr_beat}] <= wr_dat;
      if (wr_last) begin
        tags[fill_idx] <= fill_tag;
        valid[fill_idx] <= !stale && !inval_all;
        refill_end <= 1'b1;
      end
      if (inval_all) begin valid <= '0; err_v <= 1'b0; if (refill) stale <= 1'b1; end
    end
  end
endmodule
`default_nettype wire
