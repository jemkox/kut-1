// 5-stage in-order RV32I pipeline: IF/ID/EX/MEM/WB.
// Retire output comes from MEM/WB; rv_valid gates retired instructions only.
module top_pipe (
  input  logic        clk,
  input  logic        reset,
  input  logic        lwe,
  input  logic [31:0] lwa,
  input  logic [31:0] lwd,
`ifdef DOOM_BIG
  input  logic        dbg_re,
  input  logic [31:0] dbg_ra,
  output logic [31:0] dbg_rd,
  // M10f: keyboard FIFO feed for DG_GetKey (see cache32 KEY_ADDR)
  input  logic [31:0] key_in,
  output logic        key_hit,
  // P3 counters (misses, M-unit stalls, load-use stalls)
  output logic [31:0] stat_icm,
  output logic [31:0] stat_dcm,
  output logic [31:0] mst_cnt,
  output logic [31:0] st_cnt,
`endif
`ifdef SOC
  // Watch 1 SoC (rtl/soc/w1_soc.sv): the caches' Wishbone master and the
  // interrupt lines from the bus CLINT and the PLIC
  output logic        wb_cyc, wb_stb, wb_we,
  output logic [31:0] wb_adr, wb_dat_o,
  output logic [3:0]  wb_sel,
  output logic [2:0]  wb_cti,
  input  logic        wb_ack, wb_err,
  input  logic [31:0] wb_dat_i,
  input  logic        ext_mtip, ext_msip, ext_meip,
`endif
`ifdef LINUX
  // Linux platform UART/initial a1. C++ runner drives RX and reads TX each cycle.
  input  logic [31:0] linux_dtb_addr,
  input  logic        uart_rx_ready,
  input  logic [7:0]  uart_rx_in,
  output logic        uart_tx_valid,
  output logic [7:0]  uart_tx_out,
  output logic        uart_rx_pending,
  output logic        uart_tx_ready,
`endif
  output logic        halt,
  output logic [31:0] ex_pc,
  output logic [31:0] ex_insn,
  output logic        ex_wben,
  output logic [4:0]  ex_rd,
  output logic [31:0] ex_wv,
  output logic        ex_st,
  output logic [31:0] ex_sa,
  output logic [31:0] ex_sd,
  output logic [31:0] ex_ea,
  output logic [3:0]  ex_sbe,
  output logic        rv_valid,
  output logic [31:0] bp_branches,
  output logic [31:0] bp_taken_preds,
  output logic [31:0] bp_mispreds
);
  logic [31:0] pc_if = 0;
  logic [31:0] ifid_pc = 0, ifid_insn = 0, idex_pc = 0, idex_insn = 0, idex_r1 = 0, idex_r2 = 0;
  /* verilator lint_off UNUSEDSIGNAL */  // exmem_ea: Linux MMU only
  logic [31:0] exmem_pc = 0, exmem_insn = 0, exmem_result = 0, exmem_wbval = 0, exmem_ea = 0,
  /* verilator lint_on UNUSEDSIGNAL */
               exmem_sd_log = 0;
  logic [31:0] mwb_pc = 0, mwb_insn = 0, mwb_sd = 0, mwb_wv = 0, exmem_ld_raw = 0;
  logic [31:0] mwb_spa = 0, exmem_spa = 0;
  logic        fetch_ready, mem_ready;
  logic [4:0]  exmem_rd = 0, mwb_rd = 0, ce_rs1, ce_rs2, ce_rd, ceif_rs1, ceif_rs2;
  logic [31:0] a_ex, b_ex, aluB_ex, br_tgt_ex, iimm, simm, bimm, uimm, jimm, fetch_insn, rf_r1, rf_r2;
  logic [31:0] idex_ea, idex_sd_raw, idex_sd_log, idex_wbval, ldx_raw, ldx_ex, alu_res, md_result, exmem_r1 = 0;
  logic [31:0] cs_old, idex_cs_old, cs_trap_pc;
  logic        csr_as_ld;
  logic [31:0] clint_ld;
  logic clint_commit, irq_pend;
`ifdef SOC
  logic dc_busy;
`endif
  logic mem_kill_now;
  // UNUSED suppression is per-build: default (simulation) build warns only on
  // ce_wfi/timer_ready/wfi_ready; FPGA also leaves wfi_wait and the amo_* wires
  // unread; LINUX reads all of them.  Wrap only the signals that need it.
  logic wfi_tick;
  logic ce_amo;
  /* verilator lint_off UNUSEDSIGNAL */
  logic ce_wfi;
  logic timer_ready, wfi_ready, wfi_wait;
  logic ce_lr, ce_sc, amo_sc_ok, exmem_sc_ok;
  logic [4:0] ce_amo5;
  logic [31:0] amo_new;
  logic exmem_is_lr, exmem_is_sc;
  logic ceif_amo;
  /* verilator lint_on UNUSEDSIGNAL */
  logic [31:0] exmem_amo_new;
  logic exmem_is_amo, amo_log_wr;
`ifdef FPGA
  logic idex_m_go;
`endif
  /* verilator lint_off UNUSEDPARAM */
  `ifdef FPGA
  localparam ATOMIC = 0;   // atomics are Linux-only hardware; fold them out of the card
  `else
  localparam ATOMIC = 1;
  `endif
  /* verilator lint_on UNUSEDPARAM */
  logic [3:0]  ce_alu_op, idex_sbe, idex_sbe_st, exmem_sbe = 0, mwb_sbe = 0;
  logic [1:0]  idex_ssz;
  logic [2:0]  ce_f3, exmem_f3 = 0, ce_m_op;
  logic        alu_eq, alu_slt_r, alu_slt_u, ld_ok, st_ok, idex_stop, idex_wben, idex_ld, idex_st;
  logic        stall, flush, conflict, flush_ex, m_stall, mem_pend, m_done_now, idex_m_done = 1'b1;
  logic        ifid_valid = 0, idex_valid = 0, exmem_valid = 0, mwb_valid = 0;
  logic        exmem_ld = 0, exmem_st = 0, exmem_stop = 0, exmem_wben = 0, mwb_st = 0, mwb_stop = 0, mwb_wben = 0;
  logic        ce_bsel, ce_ld, ce_st, ce_br, ce_jal, ce_jalr, ce_lui, ce_auipc, ce_opi, ce_op;
  logic        ce_sys, ce_fence, ce_ill, ce_m, ceif_ill, ceif_m, ce_csr, ce_sret, exmem_csr_en, exmem_csr_wen;
  logic [1:0]  ce_csr_req;
  logic        csr_def_id;
  logic        csr_ro_id;
  logic        idex_csr_en, idex_csr_wen, idex_trap, trap_flush, timer_flush, halt_out, mret_flush, sret_flush, ce_mret;
  logic [31:0] cs_sepc;
`ifdef FPGA
  assign wfi_ready = 1'b1;
  assign wfi_wait  = 1'b0;
  assign wfi_tick  = 1'b0;
`elsif LINUX
  // ISS executes WFI aliases 0x100/0x105 as a NOP unless an IRQ is pending; the
  // pending IRQ itself is handled by timer_flush. WFI must not stall the
  // pipeline or add extra CLINT mtime ticks.
  assign wfi_ready = 1'b1;
  assign wfi_wait  = 1'b0;
  assign wfi_tick  = 1'b0;
`else
  assign wfi_ready = 1'b1;
  assign wfi_wait  = 1'b0;
  assign wfi_tick  = 1'b0;
`endif
  assign mem_kill_now = irq_pend && !stall;

  /* verilator lint_off UNUSEDSIGNAL */
  logic        amo_mmio_bad, ce_ex_ill;
  /* verilator lint_on UNUSEDSIGNAL */
  logic [31:0] mret_pc;
  logic        ceif_ld, ceif_st, ceif_br, ceif_jalr, ceif_opi, ceif_op, ceif_csr;
  logic [31:0] ifid_r1_fwd, ifid_r2_fwd, idex_r1_cs;
  logic        bp_pred_if, branch_act_taken, branch_is, wrong_pred, bp_upd_enable, ifid_pred_taken = 0;
  logic        idex_pred_taken = 0;
  logic        idex_fetch_bad;
`ifdef DOOM_BIG
  // mst_cnt/st_cnt are output ports (declared in the header), incremented below.
`endif
`ifdef FPGA
  // No `= 0` initialisers: these are driven by assign below, and yosys treats an
  // initialiser as a second driver (it tied ifid_insn[24:15] to 0 in the netlist).
  logic        rf_fetch_sched;
  logic [4:0]  rf_rsel1, rf_rsel2;
  logic [31:0] rf_r1_use, rf_r2_use;
  assign rf_fetch_sched = !halt && !mem_pend && !(stall || m_stall) &&
                          !(trap_flush || timer_flush || mret_flush || sret_flush) &&
                          !flush && !conflict && fetch_ready;
`ifdef GOWIN
  // The register file reads every cycle with the fetched word's fields, so no
  // stall/flush logic reaches the block-RAM address. rf_fetch_sched is the
  // cycle IFID loads; in the next cycle rf_r* are that instruction's
  // operands, and ID keeps its own copy (patched by write-back) while held.
  logic        id_fresh;
  logic [31:0] id_r1_hold, id_r2_hold;
  logic        rf_we_q;
  assign rf_rsel1 = fetch_insn[19:15];
  assign rf_rsel2 = fetch_insn[24:20];
  assign rf_r1_use = id_fresh ? rf_r1 : id_r1_hold;
  assign rf_r2_use = id_fresh ? rf_r2 : id_r2_hold;
  assign rf_we_q = mwb_valid && mwb_wben && (mwb_rd != 5'd0) && !halt && !reset;
  always_ff @(posedge clk) begin
    id_fresh   <= rf_fetch_sched;
    id_r1_hold <= (rf_we_q && mwb_rd == ifid_insn[19:15]) ? mwb_wv : rf_r1_use;
    id_r2_hold <= (rf_we_q && mwb_rd == ifid_insn[24:20]) ? mwb_wv : rf_r2_use;
  end
`else
  assign rf_r1_use = rf_r1;
  assign rf_r2_use = rf_r2;
  assign rf_rsel1 = rf_fetch_sched ? fetch_insn[19:15] : ifid_insn[19:15];
  assign rf_rsel2 = rf_fetch_sched ? fetch_insn[24:20] : ifid_insn[24:20];
`endif
`else
  logic [31:0] rf_r1_use, rf_r2_use;
  assign rf_r1_use = rf_r1;
  assign rf_r2_use = rf_r2;
`endif
  logic [31:0] ifid_pred_tgt = 0, idex_pred_tgt = 0, branch_upd_tgt, bp_pred_tgt_if;

`ifdef FPGA
  regs32 RF(.clk(clk), .reset(reset), .rsel1(rf_rsel1), .rsel2(rf_rsel2),
            .rs1(rf_r1), .rs2(rf_r2),
`ifdef LINUX
            .linux_init_valid(1'b1), .linux_init_addr(linux_dtb_addr),
`endif
            .wena(mwb_valid && mwb_wben && (mwb_rd != 5'd0) && !halt && !reset), .wsel(mwb_rd), .wdata(mwb_wv));
`else
  regs32 RF(.clk(clk), .reset(reset), .rsel1(ifid_insn[19:15]), .rsel2(ifid_insn[24:20]),
            .rs1(rf_r1), .rs2(rf_r2),
`ifdef LINUX
            .linux_init_valid(1'b1), .linux_init_addr(linux_dtb_addr),
`endif
            .wena(mwb_valid && mwb_wben && (mwb_rd != 5'd0) && !halt && !reset), .wsel(mwb_rd), .wdata(mwb_wv));
`endif
  /* verilator lint_off UNUSEDSIGNAL */
  // ---- L6 Sv32 MMU wiring (declared always; folded to 0 under FPGA) ----
  logic mm_mode, mm_hit_i, mm_fl_i, mm_st_i, mm_hit_d, mm_fl_d, mm_st_d;
  logic [31:0] mm_pa_i, mm_pa_d, mm_paddr, mm_wa, mm_wd, fetch_pa;
  logic [3:0]  mm_dcause;
  logic mm_pld, mm_pwe, mm_act, mm_dmiss, mm_walk_i, mm_walk_d, mm_inject;
  logic [21:0] mm_sppn;
  logic [1:0]  mm_priv, mm_dpriv;
  logic        mm_dmode;
  logic mm_sum_b, mm_mxr_b, mm_satpwr, mm_sfence;
  logic ifid_itpf, idex_itpf;
  /* verilator lint_on UNUSEDSIGNAL */
`ifdef FPGA
  // mm_mode/mm_sppn/mm_priv/mm_sum_b/mm_mxr_b/mm_satpwr/mm_sfence come from CSR1
  // even in the FPGA build; the address-translation side folds to zero here.
  assign mm_hit_i = 0; assign mm_hit_d = 0; assign mm_fl_i = 0; assign mm_fl_d = 0;
  assign mm_st_i = 0; assign mm_st_d = 0; assign mm_pa_i = 0; assign mm_pa_d = 0;
  assign mm_paddr = 0; assign mm_wa = 0; assign mm_wd = 0; assign mm_dcause = 0;
  assign mm_pld = 0; assign mm_pwe = 0; assign mm_act = 0; assign mm_dmiss = 0;
  assign mm_walk_i = 0; assign mm_walk_d = 0; assign mm_inject = 0;
  assign fetch_pa = pc_if;
`else
  assign mm_act = mm_pld || mm_pwe;
  // A stalled EX instruction's EA is not valid yet (load-use forwarding), so it must
  // not drive a TLB walk (stale EA fills the wrong entry); same kill rules as the cache.
  assign mm_dmiss = mm_dmode && (idex_valid && !stall && !mem_kill_now && (ce_ld || ce_st || ce_amo)) && !mm_hit_d;
  assign mm_walk_i = mm_st_i && !mm_fl_i && !(mm_fl_d && idex_valid && (ce_ld||ce_st||ce_amo));
  assign mm_walk_d = mm_st_d && !mm_fl_d && !(idex_itpf && idex_valid);
  assign mm_inject = mm_fl_i && !(idex_itpf && idex_valid) && !(ifid_itpf && ifid_valid);
  assign fetch_pa = (mm_mode && mm_hit_i) ? mm_pa_i : pc_if;
`endif
  // The SFENCE.VMA / satp-write flush must fire ONCE, on the cycle the CSR/SFENCE
  // insn actually advances (retires); pulsing it every cycle while the insn sits in
  // EX would cancel an in-progress TLB walk forever (deadlock).
`ifdef FPGA
  /* verilator lint_off UNUSEDSIGNAL */
`endif
  logic flush_now, sf_now, satp_now, fencei_now;
  // FENCE.I in EX: retire it and refetch from the next instruction, so code
  // written by earlier stores is fetched again (the I$ dropped those lines).
  assign fencei_now = idex_valid && ce_fence && idex_insn[14:12] == 3'b001 && !stall && !m_stall;
`ifdef FPGA
  /* verilator lint_on UNUSEDSIGNAL */
`endif
`ifndef FPGA
  assign flush_now = (mm_sfence || mm_satpwr) && !stall && !m_stall; // mmu TLB flush pulse
  assign sf_now    = mm_sfence && !stall && !m_stall;   // pipeline flush: sfence in idex
  assign satp_now  = mm_satpwr && mm_mode && !stall;  // satp wr pulse (S/U): pipe flush (idempotent across m_stall cycles)
`else
  assign flush_now = 1'b0; assign sf_now = 1'b0; assign satp_now = 1'b0;
`endif
  cache32 MM(.clk(clk), .reset(reset), .halt(halt), .lwe(lwe), .lwa(lwa), .lwd(lwd),
`ifdef DOOM_BIG
             .dbg_re(dbg_re), .dbg_ra(dbg_ra), .dbg_rd(dbg_rd),
             .key_in(key_in), .key_hit(key_hit),
             .stat_icm(stat_icm), .stat_dcm(stat_dcm),
`endif
`ifdef FPGA
             .pc_if(pc_if),
`else
             .pc_if(fetch_pa),
`endif
             .fetch_insn(fetch_insn), .fetch_ready(fetch_ready),
             // No memory access while a load-use stall holds this instruction: its address/data operands
             // are not valid yet, and a store would write a wrong address (it is redone after the stall).
`ifdef FPGA
             .idex_valid(idex_valid && !stall && !mem_kill_now), .idex_ld(idex_ld), .idex_st(idex_st),
             .ea(idex_ea), .sd_raw(idex_sd_raw), .ssz(idex_ssz),
`else
             .idex_valid((idex_valid && !stall && !mem_kill_now && !mm_dmiss) || mm_act),
             .idex_ld(mm_act ? mm_pld : idex_ld), .idex_st(mm_act ? mm_pwe : idex_st),
             .ea(mm_act ? (mm_pwe ? mm_wa : mm_paddr) : (mm_hit_d ? mm_pa_d : idex_ea)),
             .sd_raw(mm_act ? mm_wd : idex_sd_raw), .ssz(mm_act ? 2'b10 : idex_ssz),
`endif
`ifndef FPGA
             .amo_v(idex_valid && ce_amo && !ce_ex_ill && !stall && !mem_kill_now && !mm_act && !mm_dmiss),
             .amo_lr(ce_lr && idex_valid && !ce_ex_ill && !stall && !mem_kill_now),
             .amo_sc(ce_sc && idex_valid && !ce_ex_ill && !stall && !mem_kill_now), .amo5(ce_amo5),
             .amo_new(amo_new), .amo_sc_ok(amo_sc_ok),
`endif
`ifdef FPGA
             .ld_f3(ce_f3),
`else
             .ld_f3(mm_act ? 3'b010 : ce_f3),
`endif
`ifdef SOC
             .wb_cyc(wb_cyc), .wb_stb(wb_stb), .wb_we(wb_we), .wb_adr(wb_adr), .wb_dat_o(wb_dat_o),
             .wb_sel(wb_sel), .wb_cti(wb_cti), .wb_ack(wb_ack), .wb_err(wb_err), .wb_dat_i(wb_dat_i),
             .dc_busy(dc_busy),
`endif
             .ld_raw(ldx_raw), .mem_ready(mem_ready),
              .clint_commit(clint_commit), .clint_ld_in(clint_ld)
`ifdef LINUX
              , .uart_rx_ready(uart_rx_ready), .uart_rx_in(uart_rx_in),
              .uart_tx_valid(uart_tx_valid), .uart_tx_out(uart_tx_out),
              .uart_rx_pending(uart_rx_pending), .uart_tx_ready(uart_tx_ready)
`endif
);
`ifndef FPGA
  mmu MMU(.clk(clk), .reset(reset), .mode(mm_mode), .dm(mm_dmode), .sppn(mm_sppn),
          .priv(mm_priv), .dpriv(mm_dpriv), .sum(mm_sum_b), .mxr(mm_mxr_b),
           .flush(flush_now), .cancel(trap_flush || timer_flush || mret_flush || sret_flush),
           .stm_v(exmem_valid && exmem_st), .stm_pa(exmem_ea),
          .if_va(pc_if), .if_on(1'b1),
          .if_hit(mm_hit_i), .if_fault(mm_fl_i), .if_stall(mm_st_i), .if_pa(mm_pa_i),
           .df_va(idex_ea), .df_on(idex_valid && !stall && !mem_kill_now && (ce_ld || ce_st || ce_amo)),
          .df_r(ce_ld || (ce_amo && !ce_sc)), .df_w(ce_st || (ce_amo && !ce_lr)),
          .df_hit(mm_hit_d), .df_fault(mm_fl_d), .df_stall(mm_st_d), .df_pa(mm_pa_d),
          .df_cause(mm_dcause),
          .p_ld(mm_pld), .p_a(mm_paddr), .p_we(mm_pwe), .p_wa(mm_wa), .p_wd(mm_wd),
          .p_data(ldx_raw), .p_ready(mem_ready));
`endif
  /* verilator lint_off PINCONNECTEMPTY */
  ctrl   CE(.alu_op(ce_alu_op), .f3(ce_f3), .op7(), .rs1(ce_rs1), .rs2(ce_rs2), .rd(ce_rd),
            .a_sel(), .b_sel(ce_bsel), .is_ld(ce_ld), .is_st(ce_st), .is_br(ce_br),
            .is_jal(ce_jal), .is_jalr(ce_jalr), .is_lui(ce_lui), .is_auipc(ce_auipc),
            .is_opi(ce_opi), .is_op(ce_op),              .is_sys(ce_sys), .is_fence(ce_fence),
              .is_m(ce_m), .m_op(ce_m_op),              .is_mret(ce_mret), .is_ill(ce_ill),
              .is_sret(ce_sret), .is_csr(ce_csr), .csr_req(ce_csr_req), .csr_def(csr_def_id), .csr_ro(csr_ro_id), .csr_num(), .is_wfi(ce_wfi),
             .is_amo(ce_amo), .is_lr(ce_lr), .is_sc(ce_sc), .amo5(ce_amo5), .i(idex_insn));
`ifdef FPGA
`ifdef GOWIN
  mdiu_gw5a MD(.clk(clk), .reset(reset), .idex_valid(idex_valid), .is_m(idex_m_go), .is_ill(1'b0), .abort(1'b0),
`else
  mdiu_fpga MD(.clk(clk), .reset(reset), .idex_valid(idex_valid), .is_m(idex_m_go), .is_ill(1'b0),
`endif
           .idex_done(idex_m_done), .op(ce_m_op), .a(a_ex), .b(b_ex), .ex_stall(stall),
           /* verilator lint_off PINCONNECTEMPTY */
           .md_active(), .md_done_now(m_done_now), .result(md_result));
           /* verilator lint_on PINCONNECTEMPTY */
`else
  mdiu_fast MD(.clk(clk), .reset(reset), .idex_valid(idex_valid), .is_m(ce_m), .is_ill(ce_ill),
           .idex_done(idex_m_done), .op(ce_m_op), .a(a_ex), .b(b_ex), .ex_stall(stall),
           /* verilator lint_off PINCONNECTEMPTY */
           .md_active(), .md_done_now(m_done_now), .result(md_result));
           /* verilator lint_on PINCONNECTEMPTY */
`endif
  /* verilator lint_on PINCONNECTEMPTY */
  /* verilator lint_off PINCONNECTEMPTY */
  ctrl   CEID(.alu_op(), .f3(), .op7(), .rs1(ceif_rs1), .rs2(ceif_rs2), .rd(),
              .a_sel(), .b_sel(), .is_ld(ceif_ld), .is_st(ceif_st),
              .is_br(ceif_br), .is_jal(), .is_jalr(ceif_jalr),
               .is_lui(), .is_auipc(), .is_opi(ceif_opi), .is_op(ceif_op),
               .is_sys(), .is_fence(), .is_m(ceif_m), .m_op(),
                .is_mret(), .is_sret(), .is_ill(ceif_ill), .is_csr(ceif_csr), .csr_req(), .csr_def(), .csr_ro(),
                .is_wfi(),
                .is_amo(ceif_amo), .is_lr(), .is_sc(), .amo5(), .csr_num(), .i(ifid_insn));
  /* verilator lint_on PINCONNECTEMPTY */
  ldst  LDST(.is_ld(ce_ld), .is_st(ce_st), .is_amo(ce_amo), .is_ill(ce_ill), .ld_ok(ld_ok), .st_ok(st_ok));
  // CSR results are not forwarded from EX/MEM. The value a CSR producer writes to
  // its rd is cs_old, read while it sits in EX/MEM; time/timeh change every cycle,
  // so a distance-1 consumer must see that exact value, not the latched
  // idex_cs_old (bug seen in Linux: csrr time; sw stored 0). Forwarding cs_old
  // live put the CSR read mux in front of the forwarding mux, the AGU adder and
  // the cache (the GW2AR-18 critical path, 49.5 MHz). Instead a CSR result is
  // treated like a load: a dependent instruction stalls one cycle (see `stall`)
  // and forwards from mwb_wv, which latches cs_old at MEM->WB.
  assign csr_as_ld = exmem_ld || exmem_csr_en;
  fwd   FWDD(.idex_valid(idex_valid), .ce_br(ce_br), .ce_jalr(ce_jalr), .ce_opi(ce_opi),
             .ce_op(ce_op), .ce_m(ce_m), .ce_csr(ce_csr), .ld_ok(ld_ok), .st_ok(st_ok),
`ifdef FPGA
             .ce_rs1(ce_rs1), .ce_rs2(ce_rs2),
`else
             .ce_amo(ce_amo), .ce_rs1(ce_rs1), .ce_rs2(ce_rs2),
`endif
             .idex_r1(idex_r1), .idex_r2(idex_r2),
             .exmem_valid(exmem_valid), .exmem_rd(exmem_rd), .exmem_wben(exmem_wben),
              .exmem_ld(csr_as_ld), .exmem_st(exmem_st), .exmem_stop(exmem_stop),
              .exmem_result(exmem_result), .mwb_valid(mwb_valid), .mwb_rd(mwb_rd),
             .mwb_wben(mwb_wben), .mwb_wv(mwb_wv),
             .ifid_valid(ifid_valid), .ifid_r1(rf_r1_use), .ifid_r2(rf_r2_use),
             .ceif_br(ceif_br), .ceif_jalr(ceif_jalr), .ceif_ld(ceif_ld), .ceif_st(ceif_st),
`ifdef FPGA
`else
             .ceif_amo(ceif_amo),
`endif
              .ceif_opi(ceif_opi), .ceif_op(ceif_op), .ceif_m(ceif_m), .ceif_csr(ceif_csr), .ceif_rs1(ceif_rs1), .ceif_rs2(ceif_rs2),
             .sel_a_ex(fa_ex), .sel_a_wb(fa_wb), .sel_b_ex(fb_ex), .sel_b_wb(fb_wb),
             .id_read_a_o(id_read_a), .id_read_b_o(id_read_b),
             /* verilator lint_off PINCONNECTEMPTY */
             .a_ex(a_ex), .b_ex(b_ex), .read_a(), .read_b(),
             /* verilator lint_on PINCONNECTEMPTY */
             .ifid_r1_fwd(ifid_r1_fwd), .ifid_r2_fwd(ifid_r2_fwd));
  imm32  IM(.i(idex_insn), .iimm(iimm), .simm(simm), .bimm(bimm), .uimm(uimm), .jimm(jimm));
  alu    AL(.a(a_ex), .b(aluB_ex), .op(ce_alu_op), .res(alu_res), .eq(alu_eq),
             .slt_r(alu_slt_r), .sltu_r(alu_slt_u));

  fetch_pred FP(.clk(clk), .reset(reset), .fetch_insn(fetch_insn), .pc_if(pc_if),
              .idex_pc(idex_pc), .bp_upd_enable(bp_upd_enable),               .idex_pred_taken(idex_pred_taken),
              .branch_act_taken(branch_act_taken),
              .branch_upd_tgt(branch_upd_tgt), .wrong_pred(wrong_pred),
              .bp_pred_if(bp_pred_if), .bp_pred_tgt_if(bp_pred_tgt_if),
              .bp_branches(bp_branches), .bp_taken_preds(bp_taken_preds), .bp_mispreds(bp_mispreds));

  always_comb begin
    if (st_ok) aluB_ex = simm;
    else if (ce_bsel) aluB_ex = iimm;
    else aluB_ex = b_ex;
  end

`ifdef FPGA
  assign idex_ea = alu_res;
`else
  assign idex_ea = ce_amo ? a_ex : alu_res;   // atomics have no offset (i[24:20] = rs2), rs1 forwarded
`endif
`ifdef FPGA
  assign amo_mmio_bad = 1'b0;
  assign ce_ex_ill = ce_ill;
`else
`ifdef DOOM_BIG
  localparam logic [31:0] UART_MMIO_PAGE = 32'h1FF0_0000;
`else
  localparam logic [31:0] UART_MMIO_PAGE = 32'h1000_0000;
`endif
  assign amo_mmio_bad = ce_amo &&
      (((a_ex & 32'hFFFF_0000) == 32'h0200_0000) ||
       ((a_ex & 32'hFFFF_F000) == UART_MMIO_PAGE));
  assign ce_ex_ill = ce_ill | amo_mmio_bad;
`endif
`ifdef FPGA
  assign amo_new = 32'h0;   // atomics are Linux-only; FPGA card keeps this dead
`else
  always_comb begin // AMO result ALU (MEM-side store of op(old,src); sim CPU only)
    case (ce_amo5)
      5'b00000: amo_new = ldx_raw + b_ex;   // AMOADD
      5'b00001: amo_new = b_ex;             // AMOSWAP
      5'b00100: amo_new = ldx_raw ^ b_ex;   // AMOXOR
      5'b01000: amo_new = ldx_raw | b_ex;   // AMOOR
      5'b01100: amo_new = ldx_raw & b_ex;   // AMOAND
      5'b10000: amo_new = ($signed(ldx_raw) < $signed(b_ex)) ? ldx_raw : b_ex; // AMOMIN
      5'b10100: amo_new = ($signed(ldx_raw) > $signed(b_ex)) ? ldx_raw : b_ex; // AMOMAX
      5'b11000: amo_new = (ldx_raw < b_ex) ? ldx_raw : b_ex;  // AMOMINU
      5'b11100: amo_new = (ldx_raw > b_ex) ? ldx_raw : b_ex;  // AMOMAXU
      5'b00011: amo_new = b_ex;            // SC.W: store value = rs2 (flag itself is ld_raw)
      default:  amo_new = ldx_raw;
    endcase
  end
`endif
  store  ST(.st_ok(st_ok), .ce_f3(ce_f3), .ea(idex_ea), .b_ex(b_ex),
            .ssz(idex_ssz), .sd_raw(idex_sd_raw), .sd_log(idex_sd_log), .sbe(idex_sbe_st));
`ifdef FPGA
  assign idex_sbe = idex_sbe_st;
`else
  assign idex_sbe = ce_amo ? 4'hF : idex_sbe_st;  // atomics: full-word store enable
`endif
  branch BR(.idex_valid(idex_valid), .idex_stop(idex_stop), .ce_br(ce_br), .ce_ill(ce_ill),
            .ce_jal(ce_jal), .ce_jalr(ce_jalr), .ce_f3(ce_f3), .idex_pc(idex_pc),
            .a_ex(a_ex), .iimm(iimm), .bimm(bimm), .jimm(jimm),
            .alu_eq(alu_eq), .alu_slt_r(alu_slt_r), .alu_slt_u(alu_slt_u),
            .pred_taken(idex_pred_taken), .pred_tgt(idex_pred_tgt),
            .branch_is(branch_is), .branch_act_taken(branch_act_taken),
            .branch_upd_tgt(branch_upd_tgt), .wrong_pred(wrong_pred),
            .flush_ex(flush_ex), .br_tgt_ex(br_tgt_ex));

  always_comb begin
    idex_wben = idex_valid && ((ce_rd != 5'd0) || ce_csr) &&
                ((ld_ok) || ce_lui || ce_auipc || ce_jal || (ce_jalr && !ce_ex_ill) ||
                 (ce_opi && !ce_ex_ill) || (ce_op && !ce_ex_ill) || ce_csr) && !ce_fence &&
                 !idex_stop && !idex_trap;
    idex_wbval = alu_res;
    if (ce_m && !ce_ill) idex_wbval = md_result;
    else if (ce_lui) idex_wbval = uimm;
    else if (ce_auipc) idex_wbval = idex_pc + uimm;
    else if (ce_jal || (ce_jalr && !ce_ill)) idex_wbval = idex_pc + 32'd4;
    else if (ce_csr) idex_wbval = 32'h0;

    // A CSR instruction used to take an EX producer's result straight from the
    // ALU here. Its write data is exmem_r1 <= a_ex, the normally forwarded rs1,
    // so EX forwarding already covers it; the shortcut put forwarding + ALU +
    // this mux into one cycle (the GW2AR-18 core critical path).
    idex_r1_cs = ifid_r1_fwd;
  end

  always_comb begin
    // load-use (and CSR/AMO-result) stall, decided one cycle early: stall_q
    stall = stall_q && idex_valid && exmem_valid;
    mem_pend = idex_valid && (idex_ld || idex_st) && !mem_ready;
    // WFI retires as a nop; a pending IRQ traps before it (mepc = WFI pc).
`ifdef FPGA
    m_stall = (idex_m_go && (!idex_m_done || !fetch_ready)) || mem_pend;
`else
    m_stall = (idex_valid && ce_m && !ce_ill && !idex_m_done) || mem_pend || wfi_wait || mm_walk_i || mm_walk_d;
`endif
  end

  always_comb begin
    bp_upd_enable = branch_is && !stall && !m_stall;
    idex_fetch_bad = 1'b0;
    if (idex_valid && !ce_ill) begin
      if (ce_jal && (((idex_pc + jimm) & 32'h3) != 0))
        idex_fetch_bad = 1'b1;
      else if (ce_jalr && ((((a_ex + iimm) & 32'hFFFFFFFE) & 32'h3) != 0))
        idex_fetch_bad = 1'b1;
      else if (ce_br && ((((idex_pc + bimm) & 32'hFFFFFFFE) & 32'h3) != 0)) begin
        case (ce_f3)
          3'b000: if (alu_eq) idex_fetch_bad = 1'b1;
          3'b001: if (!alu_eq) idex_fetch_bad = 1'b1;
          3'b100: if (alu_slt_r) idex_fetch_bad = 1'b1;
          3'b101: if (!alu_slt_r) idex_fetch_bad = 1'b1;
          3'b110: if (alu_slt_u) idex_fetch_bad = 1'b1;
          3'b111: if (!alu_slt_u) idex_fetch_bad = 1'b1;
          default: idex_fetch_bad = 1'b0;
        endcase
      end
    end
    flush = !stall && flush_ex && !trap_flush && !timer_flush && !mret_flush && !sret_flush;
    // Instruction fetch sees earlier stores after FENCE.I (refetch below),
    // as the ISA requires; there is no store-address vs pc_if check, which
    // put the EX adder in front of fetch.
    conflict = 1'b0;
  end

  csrs_pipe CSR1(.clk(clk), .reset(reset), .halt(halt),
            .idex_valid(idex_valid), .idex_insn(idex_insn), .idex_pc(idex_pc),
            .ce_sys(ce_sys), .ce_ill(ce_ex_ill), .ce_fetch_bad(idex_fetch_bad), .ce_mret(ce_mret), .ce_sret(ce_sret), .ce_csr(ce_csr), .ce_csr_req(ce_csr_req), .ce_csr_def(csr_def_id), .ce_csr_ro(csr_ro_id), .ce_f3(ce_f3), .ce_rs1(ce_rs1),
            .ld_ok(ld_ok), .st_ok(st_ok), .stall(stall), .m_stall(m_stall),
            .exmem_valid(exmem_valid), .exmem_csr_en(exmem_csr_en), .exmem_csr_wen(exmem_csr_wen),
            .exmem_insn(exmem_insn), .exmem_pc(exmem_pc), .exmem_f3(exmem_f3), .exmem_r1(exmem_r1),
            .idex_ld(idex_ld), .idex_st(idex_st), .idex_trap(idex_trap), .idex_stop(idex_stop),
            .idex_csr_en(idex_csr_en), .idex_csr_wen(idex_csr_wen),
            .idex_ea(idex_ea), .idex_sd_raw(idex_sd_raw),
            .clint_commit(clint_commit), .clint_ld_data(clint_ld), .irq_pending(irq_pend),
`ifdef SOC
            .ext_mip({20'h0, ext_meip, 3'b000, ext_mtip, 3'b000, ext_msip, 3'b000}), .irq_block(dc_busy),
`endif
            .timer_ready(timer_ready), .wfi_tick(wfi_tick),
`ifndef FPGA
            .dpf(mm_fl_d), .dpf_cause(mm_dcause), .itpf(idex_itpf),
`endif
            .cs_sfence(mm_sfence), .mmu_mode(mm_mode), .mmu_dmode(mm_dmode), .mmu_dpriv(mm_dpriv), .mmu_ppn(mm_sppn),
            .cs_satp_wr(mm_satpwr), .cs_priv(mm_priv), .mmu_sum(mm_sum_b), .mmu_mxr(mm_mxr_b),
            .trap_flush(trap_flush), .timer_flush(timer_flush), .mret_flush(mret_flush), .sret_flush(sret_flush), .mret_pc(mret_pc),
            .idex_cs_old(idex_cs_old), .cs_old(cs_old), .cs_sepc(cs_sepc),
            .cs_trap_pc(cs_trap_pc), .halt_out(halt_out));
`ifdef FPGA
  assign exmem_is_amo = 1'b0; assign exmem_is_lr = 1'b0; assign exmem_is_sc = 1'b0;
  assign amo_log_wr   = 1'b0;
  ldext LDX(.f3(exmem_f3), .raw(exmem_ld_raw), .ext(ldx_ex));
`else
  assign exmem_is_amo = ATOMIC && (exmem_insn[6:0] == 7'b010_1111);
  assign exmem_is_lr  = exmem_is_amo && exmem_insn[31:27] == 5'b00010 && exmem_insn[24:20] == 5'd0
                        && exmem_f3 == 3'b010;
  assign exmem_is_sc  = exmem_is_amo && exmem_insn[31:27] == 5'b00011 && exmem_f3 == 3'b010;
  assign amo_log_wr   = exmem_is_amo && !exmem_is_lr && (!exmem_is_sc || exmem_sc_ok);
  ldext LDX(.f3(exmem_is_amo ? 3'b010 : exmem_f3), .raw(exmem_ld_raw), .ext(ldx_ex));

`endif
`ifdef SCDBG
  always_comb if (idex_valid && ce_amo)
    $display("DBGTOP idex=%08x valid=%0d stall=%0d ce_sc=%0d ce_lr=%0d idex_ld=%0d idex_st=%0d",
             idex_insn, idex_valid, stall, ce_sc, ce_lr, idex_ld, idex_st);
  always_comb begin
    static int dbg_cyc = 0;
    dbg_cyc = dbg_cyc + 1;
    if (mm_mode || dbg_cyc < 400)
      $display("MMUD pld=%b pwe=%b pa=%08x hit_i=%b hit_d=%b st_i=%b st_d=%b fl_i=%b fl_d=%b mode=%b pc=%08x ldx=%08x idexv=%b idex=%08x stall=%b mstall=%b",
               mm_pld, mm_pwe, mm_paddr, mm_hit_i, mm_hit_d, mm_st_i, mm_st_d, mm_fl_i, mm_fl_d, mm_mode, pc_if,
               ldx_raw, idex_valid, idex_insn, stall, m_stall);
  end
`endif
`ifdef SCDBG3
  logic [63:0] tdbg3 = 0;
  always_ff @(posedge clk) if (!reset) tdbg3 <= tdbg3 + 1;
  always_comb begin
    if (tdbg3 >= 64'd211665395 && tdbg3 < 64'd211665415)
      $display("SCDBGT t=%0d irqp=%b tim_rdy=%b stall=%b mst=%b mkn=%b mmiss=%b act=%b pld=%b pwe=%b paddr=%08x wa=%08x hitd=%b idex=%08x idpc=%08x id_st=%b id_ld=%b exv=%b ex_st=%b expc=%08x id_ea=%08x sd=%08x",
               tdbg3, irq_pend, timer_ready, stall, m_stall, mem_kill_now, mm_dmiss,
               mm_act, mm_pld, mm_pwe, mm_paddr, mm_wa, mm_hit_d,
               idex_insn, idex_pc, idex_st, idex_ld, exmem_valid, exmem_st,
               exmem_pc, idex_ea, idex_sd_raw);
  end
`endif
`ifdef IFHDBG
  always_comb
    if (pc_if >= 32'h8000_0400 && pc_if < 32'h8000_0420)
      $display("IFHIT pc=%08x mode=%b priv=%b hit=%b walk=%b fault=%b ifidv=%b ifidpc=%08x idexp=%08x st=%b mst=%b",
               pc_if, mm_mode, mm_priv, mm_hit_i, mm_st_i, mm_fl_i, ifid_valid, ifid_pc, idex_pc,
               stall, m_stall);
  always_comb
    if (pc_if >= 32'h58e8_0 && pc_if < 32'h58f0_0)
      $display("IFHU0 pc=%08x fetchpa=%08x mode=%b hit=%b walk=%b fault=%b pa_i=%08x",
               pc_if, fetch_pa, mm_mode, mm_hit_i, mm_st_i, mm_fl_i, mm_pa_i);
  always_comb
    if (pc_if > 32'h10000 && pc_if < 32'h4000_0000)
      $display("IFHUSR pc=%08x fetchpa=%08x mode=%b hit=%b walk=%b fault=%b pa_i=%08x ex=%08x",
               pc_if, fetch_pa, mm_mode, mm_hit_i, mm_st_i, mm_fl_i, mm_pa_i, ex_pc);
  //IFHPR disabled (spam):
  //always_comb
  //  if (mm_priv == 2'd1 && mm_mode == 1'b1)
  //    $display("IFHPR iv=%08x ex=%08x id=%08x hit=%b fetch=%08x", pc_if, ex_pc, idex_pc, mm_hit_i, fetch_pa);
  always_comb
    if ((ex_pc >= 32'h58e8_0 && ex_pc < 32'h58f0_0) || (idex_pc >= 32'h58e8_0 && idex_pc < 32'h58f0_0) || (ifid_pc >= 32'h58e8_0 && ifid_pc < 32'h58f0_0))
      $display("IFHW iv=%08x id=%08x ex=%08x ivi=%08x di=%08x exi=%08x hit=%b fetch=%08x pa=%08x",
               ifid_pc, idex_pc, ex_pc, ifid_insn, idex_insn, ex_insn, mm_hit_i, fetch_pa, mm_pa_i);
  always_comb
    if (idex_pc < 32'h8000_0000 && idex_pc > 32'h10000)
      $display("IFHLOW id=%08x di=%08x ex=%08x exi=%08x iv=%08x ivi=%08x priv=%0b fetch=%08x hit=%b walk=%b fault=%b",
               idex_pc, idex_insn, ex_pc, ex_insn, ifid_pc, ifid_insn, mm_priv, fetch_pa, mm_hit_i, mm_st_i, mm_fl_i);
  always_comb
    if (mwb_pc < 32'h8000_0000 && mwb_pc > 32'h10000)
      $display("IFHMW mw=%08x id=%08x iv=%08x pcif=%08x fetch=%08x hit=%b mode=%b priv=%b",
               mwb_pc, idex_pc, ifid_pc, pc_if, fetch_pa, mm_hit_i, mm_mode, mm_priv);
  always_comb
    if (pc_if < 32'h4000_0000)
      $display("IFHANY pcif=%08x id=%08x mw=%08x fetch=%08x mode=%b",
               pc_if, idex_pc, mwb_pc, fetch_pa, mm_mode);
`endif
  // ---- hazard decisions made one cycle early ----
  // EX forwarding selects and the load-use stall for the instruction that will
  // be in EX next cycle, so EX sees registered selects instead of register-
  // number compares. After an EX hold the MEM slot is a bubble: only the WB
  // forward (from today's MEM instruction) can apply and no stall can arise.
  // After EX moves: next MEM = today's ID/EX, next WB = today's EX/MEM, next EX
  // = today's IF/ID. A flushed or trapped EX slot is invalid, so stall is
  // masked with idex_valid.
  logic hold_ex;
  assign hold_ex = mem_pend || stall || m_stall;
  logic fa_ex, fa_wb, fb_ex, fb_wb, stall_q;
  logic id_read_a, id_read_b, ex_fwd_next, wb_fwd_next, ex_ld_next;
  assign ex_fwd_next = idex_valid && (ce_rd != 5'd0) && idex_wben && !idex_ld && !idex_st &&
                       !idex_stop && !idex_csr_en;
  assign wb_fwd_next = exmem_valid && (exmem_rd != 5'd0) && exmem_wben && !exmem_stop;
`ifdef FPGA
  assign ex_ld_next  = idex_valid && (ce_rd != 5'd0) && (idex_ld || idex_csr_en);
`else
  assign ex_ld_next  = idex_valid && (ce_rd != 5'd0) &&
                       (idex_ld || idex_csr_en || (ATOMIC && idex_insn[6:0] == 7'b010_1111));
`endif
  always_ff @(posedge clk) begin
    if (reset) begin
      fa_ex <= 1'b0; fa_wb <= 1'b0; fb_ex <= 1'b0; fb_wb <= 1'b0; stall_q <= 1'b0;
    end else if (!halt) begin
      if (hold_ex) begin
        fa_ex <= 1'b0; fb_ex <= 1'b0; stall_q <= 1'b0;
        fa_wb <= wb_fwd_next && exmem_rd == ce_rs1;
        fb_wb <= wb_fwd_next && exmem_rd == ce_rs2;
      end else begin
        fa_ex <= ex_fwd_next && ce_rd == ceif_rs1;
        fb_ex <= ex_fwd_next && ce_rd == ceif_rs2;
        fa_wb <= wb_fwd_next && exmem_rd == ceif_rs1;
        fb_wb <= wb_fwd_next && exmem_rd == ceif_rs2;
        stall_q <= ex_ld_next && ((id_read_a && ceif_rs1 == ce_rd) || (id_read_b && ceif_rs2 == ce_rd));
      end
    end
  end

  // ---- fetch PC ----
  // A redirect (mispredict, trap, MRET/SRET, SFENCE/satp refetch) is decided
  // in EX and registered: pc_if takes the target one cycle later and that
  // cycle's fetch is dropped. So branch resolution never reaches pc_if, whose
  // update depends only on EX holds, store/fetch conflicts and fetch_ready.
  logic        redirect_q;
  logic [31:0] redirect_pc_q;
  always_ff @(posedge clk) begin
    if (reset) begin
`ifdef LINUX
      pc_if <= 32'h8000_0000;
`elsif SOC
      pc_if <= 32'h0001_0000;              // boot ROM (contract §2)
`else
      pc_if <= 32'h0;
`endif
    end else if (!halt) begin
      if (redirect_q) pc_if <= redirect_pc_q;
      else if (!hold_ex && !conflict && fetch_ready) pc_if <= bp_pred_if ? bp_pred_tgt_if : (pc_if + 32'd4);
    end
  end

  // ---- pipeline data registers ----
  // Data registers load on simple conditions; the control block below only
  // decides what is valid. EX/MEM data load every cycle (a held or flushed
  // slot is marked invalid there), ID/EX data whenever EX moves, IF/ID data
  // when EX moves and a fetch lands. Branch outcome, traps and fetch/store
  // conflicts therefore never reach these ~600 enables.
  always_ff @(posedge clk) begin
`ifndef FPGA
    if (reset) begin ifid_itpf <= 1'b0; idex_itpf <= 1'b0; end
`endif
    if (!reset && !halt) begin
      exmem_pc <= idex_pc; exmem_insn <= idex_insn;
      exmem_f3 <= ce_f3; exmem_ea <= idex_ea;
      exmem_sd_log <= idex_sd_log; exmem_sbe <= idex_sbe;
`ifdef FPGA
      exmem_spa <= idex_ea;
`else
      exmem_spa <= (mm_hit_d ? mm_pa_d : idex_ea);
`endif
      exmem_wbval <= idex_wbval; exmem_result <= idex_csr_en ? idex_cs_old : idex_wbval;
      exmem_r1 <= a_ex;   // CSR write data: the forwarded rs1 (lw t0,..; csrw mepc,t0 needs the load)
      if (hold_ex) begin
        // Keep the forwarded operands: a value forwarded from MEM/WB this cycle is gone next cycle
        // (e.g. lw s6; lw a5; blt a5,s6 - s6 leaves WB during the load-use stall on a5).
        idex_r1 <= a_ex; idex_r2 <= b_ex;
      end else begin
        idex_pc <= ifid_pc; idex_insn <= ifid_insn; idex_r1 <= idex_r1_cs; idex_r2 <= ifid_r2_fwd;
        idex_pred_taken <= ifid_pred_taken; idex_pred_tgt <= ifid_pred_tgt;
`ifndef FPGA
        idex_itpf <= ifid_itpf;
`endif
        if (fetch_ready) begin
          ifid_pc <= pc_if; ifid_insn <= fetch_insn;
          ifid_pred_taken <= bp_pred_if; ifid_pred_tgt <= bp_pred_tgt_if;
`ifndef FPGA
          ifid_itpf <= 1'b0;
`endif
        end
`ifndef FPGA
        if (mm_inject) begin
          ifid_insn <= 32'h0; ifid_pc <= pc_if;
          ifid_pred_taken <= 1'b0; ifid_pred_tgt <= 32'h0; ifid_itpf <= 1'b1;
        end
`endif
      end
    end
  end

  always_ff @(posedge clk) begin
`ifdef LINUX_DEBUG
    if (mm_satpwr && mm_mode) $display("SPOBS expc=%08x idexp=%08x st=%b ms=%b t=%b sf=%b f=%b", exmem_pc, idex_pc, stall, m_stall, trap_flush, sf_now, flush);
`endif
    if (reset) begin
      redirect_q <= 1'b0;
      halt <= 1'b0;
      ifid_valid <= 1'b0; idex_valid <= 1'b0; exmem_valid <= 1'b0; mwb_valid <= 1'b0;
      idex_m_done <= 1'b1;
`ifdef FPGA
      idex_m_go <= 1'b0;
`endif
`ifdef DOOM_BIG
      mst_cnt <= 32'd0;
      st_cnt <= 32'd0;
`endif
    end else if (!halt) begin
      redirect_q <= 1'b0;
      halt <= halt || exmem_stop || halt_out;
`ifdef DOOM_BIG
      // P3 counters: M-unit + mem-pending stalls and load-use stalls
      mst_cnt <= mst_cnt + (m_stall ? 32'd1 : 32'd0);
      st_cnt <= st_cnt + (stall ? 32'd1 : 32'd0);
`endif
      mwb_valid <= exmem_valid;
      mwb_pc <= exmem_pc; mwb_insn <= exmem_insn; mwb_rd <= exmem_rd;
      mwb_wben <= exmem_wben && !exmem_stop;
      mwb_wv <= exmem_csr_en ? cs_old : (exmem_stop ? 32'h0
               : ((exmem_ld || exmem_is_amo) ? ldx_ex : exmem_wbval));
      mwb_stop <= exmem_stop;
      mwb_st <= (exmem_st || (exmem_is_amo && amo_log_wr)) && !exmem_stop;
      mwb_spa <= exmem_spa;
      mwb_sd <= exmem_is_amo ? exmem_amo_new : exmem_sd_log;
      mwb_sbe <= exmem_sbe;
      exmem_ld_raw <= ldx_raw;
`ifdef FPGA
      exmem_amo_new <= 32'h0; exmem_sc_ok <= 1'b0;
`else
      exmem_amo_new <= ATOMIC ? amo_new : 32'h0; exmem_sc_ok <= ATOMIC ? amo_sc_ok : 1'b0;
`endif

      if (mem_pend) begin
        exmem_valid <= 1'b0; idex_valid <= idex_valid; idex_m_done <= idex_m_done;
`ifdef FPGA
        idex_m_go <= idex_m_go;
`endif
        ifid_valid <= conflict ? 1'b0 : ifid_valid;
      end else if (stall || m_stall) begin
`ifdef LINUX_DEBUG
        if (mm_satpwr) $display("BRSTALL spc=%08x idexp=%08x ms=%b st=%b", exmem_pc, idex_pc, m_stall, stall);
`endif
        exmem_valid <= 1'b0; idex_valid <= idex_valid; idex_m_done <= idex_m_done;
`ifdef FPGA
        idex_m_go <= idex_m_go;
`endif
        ifid_valid <= ifid_valid;
        if (satp_now) begin
          // satp write sitting in exmem (stalled): insns in idex/ifid were fetched under
          // the OLD satp -> drop them and re-fetch from idex_pc under the NEW satp state.
`ifdef LINUX_DEBUG
          $display("FLUSHSP spc=%08x idexpc=%08x (stall branch)", exmem_pc, idex_pc);
`endif
          idex_valid <= 1'b0; ifid_valid <= 1'b0; idex_m_done <= 1'b1;
`ifdef FPGA
          idex_m_go <= 1'b0;
`endif
          redirect_q <= 1'b1; redirect_pc_q <= idex_pc & 32'hFFFFFFFE;
        end
      end else if (trap_flush || timer_flush || mret_flush || sret_flush) begin
`ifdef LINUX_DEBUG
        if (mm_satpwr) $display("BRTRAP spc=%08x tf=%b mret=%b sret=%b t=%b", exmem_pc, timer_flush, mret_flush, sret_flush, trap_flush);
`endif
        exmem_valid <= mret_flush || sret_flush;   // MRET/SRET retire with no side effects
        exmem_rd <= 5'd0;
        exmem_wben <= 1'b0; exmem_ld <= 1'b0; exmem_st <= 1'b0; exmem_stop <= 1'b0;
        exmem_csr_en <= 1'b0; exmem_csr_wen <= 1'b0;
        idex_valid <= 1'b0; ifid_valid <= 1'b0; idex_m_done <= 1'b1;
`ifdef FPGA
        idex_m_go <= 1'b0;
`endif
        redirect_q <= 1'b1; redirect_pc_q <= mret_flush ? mret_pc : (sret_flush ? cs_sepc : cs_trap_pc);
      end else if (sf_now || fencei_now) begin
        // SFENCE.VMA in idex: promote it (it retires next cycle) and squash the two
        // younger insns that may have been fetched/translated under the old page sets.
`ifdef LINUX_DEBUG
        $display("FLUSHSF sfpc=%08x", idex_pc);
`endif
        exmem_valid <= idex_valid;
        exmem_rd <= ce_rd;
        exmem_wben <= idex_wben; exmem_ld <= idex_ld; exmem_st <= idex_st; exmem_stop <= idex_stop;
        exmem_csr_en <= idex_csr_en; exmem_csr_wen <= idex_csr_wen;
        idex_valid <= 1'b0; ifid_valid <= 1'b0; idex_m_done <= 1'b1;
`ifdef FPGA
        idex_m_go <= 1'b0;
`endif
        redirect_q <= 1'b1; redirect_pc_q <= (idex_pc + 32'd4) & 32'hFFFFFFFE;
      end else if (satp_now) begin
        // satp write is retiring (it sits in exmem): its WB already happened this
        // cycle, so do not promote idex (stale pre-satp fetch) -- squash idex+ifid and
        // re-fetch from idex_pc so the next insns translate under the NEW satp.
`ifdef LINUX_DEBUG
        $display("FLUSHSP spc=%08x idexpc=%08x", exmem_pc, idex_pc);
`endif
        exmem_valid <= 1'b0;
        idex_valid <= 1'b0; ifid_valid <= 1'b0; idex_m_done <= 1'b1;
`ifdef FPGA
        idex_m_go <= 1'b0;
`endif
        redirect_q <= 1'b1; redirect_pc_q <= idex_pc & 32'hFFFFFFFE;
      end else if (flush) begin
`ifdef LINUX_DEBUG
        if (mm_satpwr) $display("BRFLUSH spc=%08x idexp=%08x brtgt=%08x", exmem_pc, idex_pc, br_tgt_ex);
`endif
        exmem_valid <= idex_valid;
        exmem_rd <= ce_rd;
        exmem_wben <= idex_wben; exmem_ld <= idex_ld; exmem_st <= idex_st; exmem_stop <= idex_stop;
        exmem_csr_en <= idex_csr_en; exmem_csr_wen <= idex_csr_wen;
        idex_valid <= 1'b0; ifid_valid <= 1'b0; idex_m_done <= 1'b1;
`ifdef FPGA
        idex_m_go <= 1'b0;
`endif
        redirect_q <= 1'b1; redirect_pc_q <= br_tgt_ex & 32'hFFFFFFFE;
      end else begin
`ifdef LINUX_DEBUG
        if (mm_satpwr) $display("BRNORM spc=%08x idexp=%08x ms=%b st=%b", exmem_pc, idex_pc, m_stall, stall);
`endif
        exmem_valid <= idex_valid;
        exmem_rd <= ce_rd;
        exmem_wben <= idex_wben; exmem_ld <= idex_ld; exmem_st <= idex_st; exmem_stop <= idex_stop;
        exmem_csr_en <= idex_csr_en; exmem_csr_wen <= idex_csr_wen;

        idex_valid <= ifid_valid;
        idex_m_done <= ifid_valid ? !(ceif_m && !ceif_ill) : 1'b1;
`ifdef FPGA
        idex_m_go   <= ifid_valid && ceif_m && !ceif_ill;
`endif
        // the fetch in a redirect cycle came from the old path: drop it
        ifid_valid <= !(conflict || !fetch_ready || redirect_q);
`ifndef FPGA
        if (mm_inject) ifid_valid <= 1'b1;   // data: the IF/ID block above
`endif
      end
      if (m_done_now) idex_m_done <= 1'b1;
    end
  end

  assign ex_pc    = mwb_pc;
  assign ex_insn  = mwb_insn;
  assign ex_rd    = mwb_valid && !mwb_stop ? mwb_rd : 5'd0;
  assign ex_wben  = mwb_valid && mwb_wben;
  assign ex_wv    = mwb_wv;
  assign ex_st    = mwb_valid && mwb_st;
  assign ex_sa    = ex_st ? mwb_spa : 32'h0;
  assign ex_sd    = ex_st ? mwb_sd : 32'h0;
  assign ex_ea    = mwb_valid ? mwb_spa : 32'h0;
  assign ex_sbe   = ex_st ? mwb_sbe : 4'h0;
  assign rv_valid = mwb_valid && !reset;
endmodule
