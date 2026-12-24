// top_pipe_v2.sv — the v2 core (w1_core) behind top_pipe's ports, so the
// existing testbenches run it unchanged (CPU=v2 in the Makefile).
// SOC builds: the Wishbone master and interrupt lines go to w1_soc.
// Simulation builds: a RAM slave with the program loader (byte-addressed,
// masked to RAM_WORDS) and a CLINT model whose mtime counts retired
// instructions, as the ISS does. Stores to the UART word 0x1000_0000 are
// dropped (the testbench prints them from the trace).
`default_nettype none
/* verilator lint_off DECLFILENAME */
module top_pipe (
/* verilator lint_on DECLFILENAME */
  input  logic        clk,
  input  logic        reset,
  input  logic        lwe,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] lwa,                  // byte address, masked to the RAM size
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] lwd,
`ifdef DOOM_BIG
  // Doom / CoreMark harness (tb/run_doom.sv): RAM readback, key FIFO word,
  // statistics
  input  logic        dbg_re,
  input  logic [31:0] dbg_ra,
  output logic [31:0] dbg_rd,
  input  logic [31:0] key_in,
  output logic        key_hit,
  output logic [31:0] stat_icm,
  output logic [31:0] stat_dcm,
  output logic [31:0] mst_cnt,
  output logic [31:0] st_cnt,
`endif
`ifdef SOC
  output logic        wb_cyc, wb_stb, wb_we,
  output logic [31:0] wb_adr, wb_dat_o,
  output logic [3:0]  wb_sel,
  output logic [2:0]  wb_cti,
  input  logic        wb_ack, wb_err,
  input  logic [31:0] wb_dat_i,
  input  logic        ext_mtip, ext_msip, ext_meip,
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
  // branch statistics: mispredicts and JAL redirects from the counters
  assign bp_branches = hpm[7]; assign bp_taken_preds = hpm[6]; assign bp_mispreds = hpm[0];

  logic        tr_valid, tr_wben, tr_st, retire;
  /* verilator lint_off UNUSEDSIGNAL */
  logic [7:0][31:0] hpm;
  /* verilator lint_on UNUSEDSIGNAL */
  logic [31:0] tr_pc, tr_insn, tr_wv, tr_sa, tr_sd;
  logic [4:0]  tr_rd;
  logic [3:0]  tr_sbe;
  assign rv_valid = tr_valid && !reset;
  assign ex_pc = tr_pc; assign ex_insn = tr_insn; assign ex_rd = tr_rd;
  assign ex_wben = tr_wben; assign ex_wv = tr_wv;
  assign ex_st = tr_st; assign ex_sa = tr_st ? tr_sa : 32'h0; assign ex_sd = tr_st ? tr_sd : 32'h0;
  assign ex_sbe = tr_st ? tr_sbe : 4'h0; assign ex_ea = tr_sa;

  // a WFI is waiting (SoC builds only; the testbench counts these cycles,
  // and the FPGA top could gate the core's clock with it)
  /* verilator lint_off UNUSEDSIGNAL */
  logic core_sleep;
  /* verilator lint_on UNUSEDSIGNAL */
`ifdef SOC
  /* verilator lint_off UNUSEDSIGNAL */
  logic unused_l;
  assign unused_l = lwe ^ (^lwa) ^ (^lwd) ^ retire;
  /* verilator lint_on UNUSEDSIGNAL */
`ifdef W1_RAM_PSRAM
  w1_core #(.RESET_PC(32'h0001_0000), .SOC(1'b1), .RAM_BYTES(32'h0400_0000)) CORE(
`else
  w1_core #(.RESET_PC(32'h0001_0000), .SOC(1'b1), .RAM_BYTES(32'h0200_0000)) CORE(
`endif
    .clk(clk), .rst(reset),
    .wb_cyc(wb_cyc), .wb_stb(wb_stb), .wb_we(wb_we), .wb_adr(wb_adr), .wb_dat_o(wb_dat_o),
    .wb_sel(wb_sel), .wb_cti(wb_cti), .wb_ack(wb_ack), .wb_err(wb_err), .wb_dat_i(wb_dat_i),
    .mtip(ext_mtip), .msip(ext_msip), .meip(ext_meip), .time_in(64'h0),
    .retire(retire), .sleep(core_sleep), .hpm(hpm), .halt(halt),
    .tr_valid(tr_valid), .tr_pc(tr_pc), .tr_insn(tr_insn), .tr_wv(tr_wv), .tr_sa(tr_sa),
    .tr_sd(tr_sd), .tr_rd(tr_rd), .tr_wben(tr_wben), .tr_st(tr_st), .tr_sbe(tr_sbe));
`else
`ifdef CACHE_LAT
  localparam int LAT = `CACHE_LAT;
`else
  localparam int LAT = 1;
`endif
`ifdef DOOM_BIG
  localparam int BACK_WORDS = 8 * 1024 * 1024;  // 32 MB, as the v1 Doom build
  localparam logic [31:0] UART_ADDR = 32'h1FF0_0000;
  localparam logic [31:0] KEY_ADDR  = 32'h1FF0_0008;
`else
  localparam int BACK_WORDS = 65536;
  localparam logic [31:0] UART_ADDR = 32'h1000_0000;
`endif
  localparam int BW = $clog2(BACK_WORDS);

  logic        cyc, stb, we, ack, err;
  logic [31:0] adr, dat_w, dat_r;
  logic [3:0]  sel;
  logic [2:0]  cti;
  logic        mtip, msip;
  logic [63:0] mtime;
  w1_core #(.RESET_PC(32'h0), .SOC(1'b0)) CORE(
    .clk(clk), .rst(reset),
    .wb_cyc(cyc), .wb_stb(stb), .wb_we(we), .wb_adr(adr), .wb_dat_o(dat_w),
    .wb_sel(sel), .wb_cti(cti), .wb_ack(ack), .wb_err(err), .wb_dat_i(dat_r),
    .mtip(mtip), .msip(msip), .meip(1'b0), .time_in(mtime + 64'(retire)),
    .retire(retire), .sleep(core_sleep), .hpm(hpm), .halt(halt),
    .tr_valid(tr_valid), .tr_pc(tr_pc), .tr_insn(tr_insn), .tr_wv(tr_wv), .tr_sa(tr_sa),
    .tr_sd(tr_sd), .tr_rd(tr_rd), .tr_wben(tr_wben), .tr_st(tr_st), .tr_sbe(tr_sbe));
  assign err = 1'b0;

  // ---- CLINT model (0x0200_xxxx): mtime counts retired instructions ----
  logic        c_sel;
  logic [63:0] mtimecmp;
  logic [31:0] c_dat;
  logic        c_ack;
  assign c_sel = cyc && stb && adr[31:16] == 16'h0200;
  assign mtip = mtime >= mtimecmp;
  always_ff @(posedge clk) begin
    c_ack <= c_sel && !c_ack;
    if (reset) begin mtime <= 64'h0; mtimecmp <= '1; msip <= 1'b0; end
    else begin
      if (retire && !halt) mtime <= mtime + 64'd1;
      if (c_sel && we && !c_ack) begin
        case (adr[15:0])
          16'h0000: msip <= dat_w[0];
          16'h0800, 16'h4000: mtimecmp[31:0]  <= dat_w;
          16'h0804, 16'h4004: mtimecmp[63:32] <= dat_w;
          16'h0808, 16'hBFF8: mtime[31:0]     <= dat_w;
          16'h080C, 16'hBFFC: mtime[63:32]    <= dat_w;
          default: ;
        endcase
      end
    end
  end
  always_comb begin
    case (adr[15:0])
      16'h0000:           c_dat = {31'h0, msip};
      16'h0800, 16'h4000: c_dat = mtimecmp[31:0];
      16'h0804, 16'h4004: c_dat = mtimecmp[63:32];
      16'h0808, 16'hBFF8: c_dat = mtime[31:0];
      16'h080C, 16'hBFFC: c_dat = mtime[63:32];
      default:            c_dat = 32'h0;
    endcase
  end

  // ---- RAM slave (all other addresses, masked) with the loader ----
  logic [31:0] rw [0:BACK_WORDS-1];
  logic        burst, r_ack, first;
  logic [7:0]  wcnt;
  logic [BW-1:0] badr, sw;
  logic [31:0] r_dat;
  logic        r_sel;
  assign r_sel = cyc && stb && !c_sel;
  assign sw    = adr[BW+1:2];
  assign first = r_sel && !burst && !r_ack && wcnt == 8'(LAT - 1);
  always_ff @(posedge clk) begin
    r_ack <= 1'b0;
    if (lwe) begin
      // byte-addressed word write, may straddle two words
      logic [BW-1:0] w0;
      logic [31:0]   m;
      w0 = lwa[BW+1:2];
      m  = 32'hFFFF_FFFF << {lwa[1:0], 3'b000};
      rw[w0] <= (rw[w0] & ~m) | (lwd << {lwa[1:0], 3'b000});
      if (lwa[1:0] != 2'b00)
        rw[w0 + 1'b1] <= (rw[w0 + 1'b1] & m) | (lwd >> {3'd4 - {1'b0, lwa[1:0]}, 3'b000});
    end
    if (reset || !r_sel) begin
      burst <= 1'b0; wcnt <= 8'd0;
    end else if (burst) begin
      if (!(r_ack && cti == 3'b111)) begin
        r_ack <= 1'b1; r_dat <= rw[badr]; badr <= badr + 1'b1;
      end else burst <= 1'b0;
    end else if (!r_ack) begin
      if (first) begin
        wcnt <= 8'd0; r_ack <= 1'b1;
        if (we) begin
          if (adr != UART_ADDR) begin               // UART data: dropped
            if (sel[0]) rw[sw][7:0]   <= dat_w[7:0];
            if (sel[1]) rw[sw][15:8]  <= dat_w[15:8];
            if (sel[2]) rw[sw][23:16] <= dat_w[23:16];
            if (sel[3]) rw[sw][31:24] <= dat_w[31:24];
          end
        end else begin
          r_dat <= rw[sw];
`ifdef DOOM_BIG
          if (adr == KEY_ADDR) r_dat <= key_in;
`endif
          if (cti == 3'b010) begin burst <= 1'b1; badr <= sw + 1'b1; end
        end
      end else wcnt <= wcnt + 8'd1;
    end
  end
  assign ack   = c_ack || r_ack;
`ifdef DOOM_BIG
  // key FIFO pop: a load of KEY_ADDR is answered this cycle
  logic key_rd;
  always_ff @(posedge clk) key_rd <= first && !we && adr == KEY_ADDR;
  assign key_hit = key_rd;
  /* verilator lint_off UNUSEDSIGNAL */
  function automatic logic [31:0] rbwb(input logic [31:0] a);
    logic [BW-1:0] w;
    w = a[BW+1:2];
    if (a[1:0] == 2'b00) rbwb = rw[w];
    else rbwb = (rw[w] >> {a[1:0], 3'b000}) | (rw[w + 1'b1] << {3'd4 - {1'b0, a[1:0]}, 3'b000});
  endfunction
  /* verilator lint_on UNUSEDSIGNAL */
  assign dbg_rd = dbg_re ? rbwb(dbg_ra) : 32'h0;
  // harness statistics: I$ misses, D$ refills, M-unit + M2 stall cycles,
  // load-use stall cycles; fetch bubbles in bp_branches
  assign stat_icm = hpm[1]; assign stat_dcm = hpm[2];
  assign mst_cnt  = hpm[4] + hpm[5]; assign st_cnt = hpm[3];
`endif
  assign dat_r = c_ack ? c_dat : r_dat;
`endif
endmodule
`default_nettype wire
