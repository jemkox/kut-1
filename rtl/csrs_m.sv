// csrs_m.sv - machine-mode-only CSR file for the watch CPU (FPGA builds).
// Same ports and timing as csrs.sv, so csrs_pipe can use either: cs_old reads
// the MEM-stage CSR, cs_old_idex reads the EX-stage CSR with the MEM-stage
// write already applied ("after" values). The CPU never leaves M-mode: MPP
// reads as M, MRET stays in M, and the S-mode/MMU outputs are constant.
// Implemented: mstatus (MIE, MPIE, MPP=M), misa, mie, mtvec, mcountinhibit,
// mscratch, mepc, mcause, mtval, mip (read-only), mcycle, minstret(h), mhartid=0, the
// cycle/instret/time read-only views, and the 0x3ff test-halt CSR.
`default_nettype none
module csrs_m #(
  parameter bit HAS_A = 1'b1          // v1 core has A extension; v2 core sets 0
) (
  input  logic        clk,
  input  logic        reset,
  input  logic        halt_in,
  input  logic        trap_en,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic        trap_to_sup,    // always 0 without S-mode
  input  logic        sret_en,        // SRET is illegal without S-mode
  input  logic [31:0] cs_pc,
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] trap_pc,
  input  logic [31:0] trap_cause,
  input  logic [31:0] trap_tval,
  input  logic        mret_en,

  input  logic        cs_read_en,
  input  logic [11:0] cs_rsel,
  output logic [31:0] cs_old,
  input  logic        cs_write_en,
  input  logic [11:0] cs_wsel,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] cs_winsn,       // only the zimm field [19:15]
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [2:0]  cs_wop,
  input  logic [31:0] cs_wrs1,
  input  logic        retire_en,
  input  logic        idex_read_en,
  input  logic [11:0] idex_rsel,
  input  logic [63:0] cs_time_mt64,
  input  logic [31:0] mip_in,         // live CLINT pending bits (MTIP, MSIP)
  input  logic [255:0] hpm_in,        // mhpmcounter3..10 (v2 core; v1 ties 0)
  output logic [31:0] cs_old_idex,
  output logic [31:0] mstatus_next,
  output logic [31:0] irq_mstatus,     // interrupt enables from registered state;
  output logic [31:0] irq_mie,         //   MIE reads 0 while a CSR write is in MEM
  output logic        reg_mie_bit,     // registered mstatus.MIE (v2 core: decides at commit)
  output logic [31:0] reg_mie,         // registered mie
  output logic [31:0] mie_next,
  output logic [31:0] mtvec_next,
  output logic [31:0] mepc_next,
  output logic [31:0] stvec_next,
  output logic [31:0] sepc_next,
  output logic [1:0]  priv_cur,
  output logic [31:0] cs_medeleg,
  output logic [31:0] cs_mideleg,
  output logic        halt_out,
  output logic        mmu_mode,
  output logic        mmu_dmode,
  output logic [1:0]  mmu_dpriv,
  output logic [21:0] mmu_ppn,
  output logic        cs_satp_wr
);
  localparam logic [11:0] CSR_MSTATUS  = 12'h300, CSR_MISA    = 12'h301,
                          CSR_MIE      = 12'h304, CSR_MTVEC   = 12'h305,
                          CSR_MCOUNTHI = 12'h320, CSR_MSCRATCH = 12'h340,
                          CSR_MEPC     = 12'h341, CSR_MCAUSE  = 12'h342,
                          CSR_MTVAL    = 12'h343, CSR_MIP     = 12'h344,
                          CSR_XHALT    = 12'h3ff,
                          CSR_MCYCLE   = 12'hb00, CSR_MINSTRT = 12'hb02,
                          CSR_MINSTRTH = 12'hb82, CSR_CYCLE   = 12'hc00,
                          CSR_TIME     = 12'hc01, CSR_INSTRET = 12'hc02,
                          CSR_TIMEH    = 12'hc81, CSR_INSTRETH = 12'hc82;
  localparam logic [31:0] MISA_VAL = HAS_A ? 32'h4000_1101 : 32'h4000_1100; // RV32IM(A), M-mode only
  localparam logic [31:0] MS_MASK  = 32'h0000_0088;   // MIE, MPIE writable
  localparam logic [31:0] MS_MPP   = 32'h0000_1800;   // MPP fixed at M

  logic [31:0] st_mstatus, st_mie, st_mtvec, st_mscratch, st_mepc, st_mcause, st_mtval;
  logic [31:0] st_mcycle, st_minstret, st_minstret_hi;
  logic [2:0]  st_mcountinhibit;
  logic        st_halt;

  // ---- one CSR read mux, used for both read ports ----
  function automatic logic [31:0] rd(input logic [11:0] sel,
      input logic [31:0] ms, mie, mtvec, mscr, mepc, mcause, mtval, mcyc, minst, minsth,
      input logic [2:0] minh, input logic hlt, input logic [63:0] mt, input logic [31:0] mip,
      input logic [255:0] hpm);
    case (sel)
      CSR_MSTATUS:  rd = ms | MS_MPP;
      CSR_MISA:     rd = MISA_VAL;
      CSR_MIE:      rd = mie;
      CSR_MTVEC:    rd = mtvec;
      CSR_MCOUNTHI: rd = {29'h0, minh};
      CSR_MSCRATCH: rd = mscr;
      CSR_MEPC:     rd = mepc;
      CSR_MCAUSE:   rd = mcause;
      CSR_MTVAL:    rd = mtval;
      CSR_MIP:      rd = mip & 32'h0000_0888;
      CSR_MCYCLE, CSR_CYCLE:      rd = mcyc;
      CSR_MINSTRT, CSR_INSTRET:   rd = minst;
      CSR_MINSTRTH, CSR_INSTRETH: rd = minsth;
      CSR_TIME:     rd = mt[31:0];
      CSR_TIMEH:    rd = mt[63:32];
      CSR_XHALT:    rd = {31'h0, hlt};
      12'hb03:      rd = hpm[ 31:  0];
      12'hb04:      rd = hpm[ 63: 32];
      12'hb05:      rd = hpm[ 95: 64];
      12'hb06:      rd = hpm[127: 96];
      12'hb07:      rd = hpm[159:128];
      12'hb08:      rd = hpm[191:160];
      12'hb09:      rd = hpm[223:192];
      12'hb0a:      rd = hpm[255:224];
      // the platform ID, in the custom read-only machine range
`ifndef W1_NO_PLATFORM_ID   // (-DW1_NO_PLATFORM_ID: only make platform_guard_test)
      12'hfc0:      rd = 32'h5EA1_5EA1;
`endif
      default:      rd = 32'h0;                        // mhartid and unknowns read 0
    endcase
  endfunction

  logic [31:0] old, newv;
  assign old = cs_read_en ? rd(cs_rsel, st_mstatus, st_mie, st_mtvec, st_mscratch, st_mepc,
                               st_mcause, st_mtval, st_mcycle, st_minstret, st_minstret_hi,
                               st_mcountinhibit, st_halt, cs_time_mt64, mip_in, hpm_in) : 32'h0;
  always_comb begin
    case (cs_wop)
      3'b010:  newv = cs_wrs1 | old;
      3'b011:  newv = old & ~cs_wrs1;
      3'b101:  newv = {27'b0, cs_winsn[19:15]};
      3'b110:  newv = {27'b0, cs_winsn[19:15]} | old;
      3'b111:  newv = old & ~{27'b0, cs_winsn[19:15]};
      default: newv = cs_wrs1;
    endcase
  end

  // ---- state after this cycle's MEM-stage CSR write ----
  logic        wr, xret_write;
  logic [31:0] a_mstatus, a_mie, a_mtvec, a_mscratch, a_mepc, a_mcause;
  logic [31:0] a_mcycle, a_minstret, a_minstret_hi;
  logic [2:0]  a_mcountinhibit;
  logic        a_halt;
  assign wr = cs_write_en && !halt_in && !reset;
  assign xret_write = cs_write_en && (cs_wsel == CSR_MINSTRT || cs_wsel == CSR_MINSTRTH ||
                                      cs_wsel == CSR_INSTRET || cs_wsel == CSR_INSTRETH);
  always_comb begin
    a_mstatus = st_mstatus; a_mie = st_mie; a_mtvec = st_mtvec; a_mscratch = st_mscratch;
    a_mepc = st_mepc; a_mcause = st_mcause; a_mcountinhibit = st_mcountinhibit;
    a_halt = st_halt;
    a_mcycle = st_mcycle; a_minstret = st_minstret; a_minstret_hi = st_minstret_hi;
    if (retire_en) begin
      if (!st_mcountinhibit[0]) a_mcycle = st_mcycle + 32'd1;
      if (!st_mcountinhibit[2] && !xret_write) a_minstret = st_minstret + 32'd1;
    end
    if (wr) begin
      case (cs_wsel)
        CSR_MSTATUS:  a_mstatus = newv & MS_MASK;
        CSR_MIE:      a_mie = newv;
        CSR_MTVEC:    a_mtvec = newv;
        CSR_MSCRATCH: a_mscratch = newv;
        CSR_MEPC:     a_mepc = newv;
        CSR_MCAUSE:   a_mcause = newv;
        CSR_MCOUNTHI: a_mcountinhibit = newv[2:0] & 3'b101;
        CSR_XHALT:    a_halt = st_halt | newv[0];
        CSR_MCYCLE:   a_mcycle = newv;
        CSR_MINSTRT, CSR_INSTRET:   a_minstret = newv;
        CSR_MINSTRTH, CSR_INSTRETH: a_minstret_hi = newv;
        default: ;
      endcase
    end
  end

  assign cs_old       = old;
  assign cs_old_idex  = idex_read_en ? rd(idex_rsel, a_mstatus, a_mie, a_mtvec, a_mscratch, a_mepc,
                                          a_mcause, st_mtval, a_mcycle, a_minstret, a_minstret_hi,
                                          a_mcountinhibit, a_halt, cs_time_mt64, mip_in, hpm_in) : 32'h0;
  assign mstatus_next = a_mstatus | MS_MPP;
  // The CLINT sees registered mstatus/mie, so the CSR read-modify-write chain
  // stays out of the interrupt path. Blocking interrupts while any CSR write
  // is in MEM keeps disabling exact (nothing is taken right after
  // `csrci mstatus, MIE`); enabling takes effect one cycle later.
  assign irq_mstatus  = (cs_write_en ? 32'h0 : st_mstatus) | MS_MPP;
  assign irq_mie      = st_mie;
  assign reg_mie_bit  = st_mstatus[3];
  assign reg_mie      = st_mie;
  assign mie_next     = a_mie;
  assign mtvec_next   = a_mtvec;
  assign mepc_next    = a_mepc;
  assign stvec_next   = 32'h0;
  assign sepc_next    = 32'h0;
  assign priv_cur     = 2'b11;
  assign cs_medeleg   = 32'h0;
  assign cs_mideleg   = 32'h0;
  assign halt_out     = (wr && cs_wsel == CSR_XHALT && newv[0]) || st_halt;
  assign mmu_mode     = 1'b0;
  assign mmu_dmode    = 1'b0;
  assign mmu_dpriv    = 2'b11;
  assign mmu_ppn      = 22'h0;
  assign cs_satp_wr   = 1'b0;

  always_ff @(posedge clk) begin
    if (reset) begin
      st_mstatus <= 32'h0; st_mie <= 32'h0; st_mtvec <= 32'h0; st_mscratch <= 32'h0;
      st_mepc <= 32'h0; st_mcause <= 32'h0; st_mtval <= 32'h0;
      st_mcycle <= 32'h0; st_minstret <= 32'h0; st_minstret_hi <= 32'h0;
      st_mcountinhibit <= 3'h0; st_halt <= 1'b0;
    end else if (!halt_in) begin
      st_mie <= a_mie; st_mtvec <= a_mtvec; st_mscratch <= a_mscratch;
      st_mcountinhibit <= a_mcountinhibit; st_halt <= a_halt;
      st_mcycle <= a_mcycle; st_minstret <= a_minstret;
      st_minstret_hi <= a_minstret_hi +
        32'(retire_en && !st_mcountinhibit[2] && !xret_write && st_minstret == 32'hFFFF_FFFF);
      if (trap_en) begin
        // MPIE <- MIE, MIE <- 0
        st_mstatus <= {24'h0, a_mstatus[3], 7'h0};
        st_mepc <= trap_pc; st_mcause <= trap_cause; st_mtval <= trap_tval;
      end else begin
        st_mepc <= a_mepc; st_mcause <= a_mcause;
        // MRET: MIE <- MPIE, MPIE <- 0 (as csrs.sv and the ISS do)
        st_mstatus <= mret_en ? {28'h0, a_mstatus[7], 3'h0} : a_mstatus;
      end
    end
  end
endmodule
`default_nettype wire
