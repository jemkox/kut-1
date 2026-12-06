// sdram_ctrl.sv — Wishbone slave for a x16 SDR SDRAM (sandbox RAM, contract
// §15: W9825G6KH-class, 4 banks x 8192 rows x 512 columns = 32 MB).
//
// * Burst length 2 (one 32-bit word per READ/WRITE), sequential, CAS latency
//   CL (2 or 3). The SDRAM clock is the inverted system clock (board top), so
//   the chip samples commands half a cycle after they leave the FPGA, and read
//   data is captured RD_LAT = CL + 1 system cycles after its READ (tunable on
//   the board with RD_EXTRA).
// * One ACTIVATE per access; a burst then issues a READ every two cycles, so
//   words arrive back to back (an 8-word cache line ~22 cycles at CL 2). The
//   controller reads up to 8 words or to the end of the row ahead of the
//   acknowledgements; extra words are dropped when the master ends early.
//   A burst that runs past the end of a row continues in a new access.
// * Writes are single words (the D$ write buffer issues them one at a time),
//   with byte masks on DQM.
// * Explicit PRECHARGE after every access (closed page), auto-refresh every
//   REFI cycles, JEDEC power-up (wait, precharge all, 8 refreshes, mode).
// Address map: byte address [24:0] -> row [24:12], bank [11:10], column [9:1].
`default_nettype none
module sdram_ctrl #(
  parameter int CLK_HZ   = 75_000_000,
  parameter int CL       = 2,
  parameter int RD_EXTRA = 0,               // extra capture delay found on the board
  parameter int INIT_US  = 200              // power-up wait (simulation may shorten it)
) (
  input  logic        clk,
  input  logic        rst,
  // Wishbone slave (region decoded by the bus)
  input  logic        stb, we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,                  // byte address inside the 32 MB window
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] dat_w,
  input  logic [3:0]  sel,
  input  logic [2:0]  cti,
  output logic        ack,
  output logic [31:0] dat_r,
  output logic        ready,                // power-up sequence done (SYSCTL.RAM_READY)
  // SDRAM pins (the board top adds the tri-state DQ buffer and the clock)
  output logic        sd_cke,
  output logic        sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n,
  output logic [1:0]  sd_ba,
  output logic [12:0] sd_a,
  output logic [1:0]  sd_dqm,
  output logic [15:0] sd_dq_o,
  output logic        sd_dq_oe,
  input  logic [15:0] sd_dq_i
);
  // ---- timing in cycles (rounded up) ----
  function automatic int cyc(input int ns);
    cyc = (ns * (CLK_HZ / 1000) + 999_999) / 1_000_000;
    if (cyc < 1) cyc = 1;
  endfunction
  localparam int T_RCD  = cyc(15);
  localparam int T_RP   = cyc(15);
  localparam int T_RAS  = cyc(42);
  localparam int T_RC   = cyc(60);
  localparam int T_WR   = 2;
  localparam int T_MRD  = 2;
  localparam int REFI   = (CLK_HZ / 1000) * 7800 / 1_000_000 - 40;  // margin for a busy access
  localparam int T_INIT = INIT_US * (CLK_HZ / 1_000_000);
  localparam int RD_LAT = CL + 1 + RD_EXTRA;

  localparam logic [3:0] C_NOP = 4'b0111, C_ACT = 4'b0011, C_RD = 4'b0101, C_WR = 4'b0100,
                         C_PRE = 4'b0010, C_REF = 4'b0001, C_MRS = 4'b0000;

  typedef enum logic [3:0] {S_INIT, S_INIT_PRE, S_INIT_REF, S_INIT_MRS, S_IDLE, S_REF,
                            S_ACT, S_READ, S_WRITE, S_DRAIN, S_PRE, S_WAIT} st_t;
  st_t s, s_after;
  logic [15:0] t;                           // general wait counter
  logic [3:0]  nref;
  logic [15:0] refc;
  logic        ref_due;

  // ---- request ----
  logic [12:0] row;
  logic [1:0]  bank;
  logic [7:0]  wcol;                        // word index inside the row (column / 2)
  assign row  = adr[24:12];
  assign bank = adr[11:10];

  // reads in flight: one bit per READ issued, marks the capture slots
  localparam int PL = RD_LAT + 2;
  logic [PL-1:0] rd_pipe;                   // bit k: a READ was issued k cycles ago
  logic [3:0]    issued, delivered;         // words issued / acknowledged in this access
  logic          stop_issue, done_rd;
  logic [15:0]   lo_half;
  logic          cap_lo, cap_hi;
  assign cap_lo = rd_pipe[RD_LAT - 1];      // first halfword on the pins this cycle
  assign cap_hi = rd_pipe[RD_LAT];          // second halfword
  logic [3:0]    ras_t;                     // cycles since ACTIVATE (saturating)
  logic          hi_pend;                   // second halfword of a write goes out next
  logic [15:0]   hi_dat;
  logic [1:0]    hi_dqm;

  always_ff @(posedge clk) begin
    // defaults: NOP, nothing driven
    {sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n} <= C_NOP;
    sd_dq_oe <= 1'b0;
    sd_dqm   <= 2'b11;
    ack      <= 1'b0;
    rd_pipe  <= {rd_pipe[PL-2:0], 1'b0};
    if (ras_t != 4'hF) ras_t <= ras_t + 4'd1;
    if (t != 16'd0) t <= t - 16'd1;
    refc <= refc + 16'd1;
    if (refc >= 16'(REFI)) ref_due <= 1'b1;

    if (rst) begin
      s <= S_INIT; t <= 16'(T_INIT); sd_cke <= 1'b0; ready <= 1'b0;
      refc <= '0; ref_due <= 1'b0; rd_pipe <= '0; nref <= '0; hi_pend <= 1'b0;
    end else begin
      // read capture (in every state: the pipeline drains on its own)
      if (cap_lo) lo_half <= sd_dq_i;
      if (cap_hi) begin
        dat_r <= {sd_dq_i, lo_half};
        // acknowledge while the master still wants words
        if (s == S_READ || s == S_DRAIN) begin
          if (!done_rd && stb) begin
            ack <= 1'b1; delivered <= delivered + 4'd1;
          end
        end
      end
      // the master ended the burst (last beat acked with CTI 111, classic
      // cycle acked, or it dropped STB)
      if ((ack && (cti != 3'b010)) || !stb) done_rd <= 1'b1;

      case (s)
        // ---- power-up ----
        S_INIT: begin
          sd_cke <= 1'b1;
          if (t == 16'd0) begin
            {sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n} <= C_PRE; sd_a[10] <= 1'b1;
            t <= 16'(T_RP); s <= S_INIT_PRE;
          end
        end
        S_INIT_PRE: if (t == 16'd0) s <= S_INIT_REF;
        S_INIT_REF: if (t == 16'd0) begin
          if (nref == 4'd8) begin
            {sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n} <= C_MRS; sd_ba <= 2'b00;
            // burst length 2, sequential, CAS latency CL, burst writes
            sd_a <= {3'b000, 1'b0, 2'b00, 3'(CL), 1'b0, 3'b001};
            t <= 16'(T_MRD); s <= S_WAIT; s_after <= S_IDLE; ready <= 1'b1;
            refc <= '0; ref_due <= 1'b0;
          end else begin
            {sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n} <= C_REF;
            nref <= nref + 4'd1; t <= 16'(T_RC);
          end
        end
        // ---- normal operation ----
        S_IDLE: begin
          if (ref_due) begin
            {sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n} <= C_REF;
            refc <= '0; ref_due <= 1'b0;
            t <= 16'(T_RC); s <= S_WAIT; s_after <= S_IDLE;
          end else if (stb) begin
            {sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n} <= C_ACT;
            sd_ba <= bank; sd_a <= row;
            wcol <= adr[9:2];
            ras_t <= 4'd0;
            issued <= 4'd0; delivered <= 4'd0; done_rd <= 1'b0; stop_issue <= 1'b0;
            t <= 16'(T_RCD - 1); s <= we ? S_WRITE : S_READ;
          end
        end
        S_WRITE: if (t == 16'd0) begin
          // BL 2: low halfword with the command, high halfword next cycle
          {sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n} <= C_WR;
          sd_a <= {4'b0000, wcol, 1'b0};        // A10 = 0: no auto-precharge
          sd_dq_o <= dat_w[15:0]; sd_dqm <= ~sel[1:0]; sd_dq_oe <= 1'b1;
          ack <= 1'b1;                           // posted
          t <= 16'd1; s <= S_PRE; s_after <= S_IDLE;
          hi_pend <= 1'b1; hi_dat <= dat_w[31:16]; hi_dqm <= ~sel[3:2];
        end
        S_READ: begin
          sd_dqm <= 2'b00;                       // DQM masks read data two clocks later
          // a READ every other cycle, ahead of the acknowledgements
          if (t == 16'd0 && !stop_issue) begin
            {sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n} <= C_RD;
            sd_a <= {4'b0000, wcol, 1'b0}; sd_dqm <= 2'b00;
            rd_pipe[0] <= 1'b1;
            issued <= issued + 4'd1;
            wcol <= wcol + 8'd1;
            // classic cycle: one word; burst: up to 8 words, not past the row
            if (cti != 3'b010 || issued == 4'd7 || wcol == 8'hFF) stop_issue <= 1'b1;
            t <= 16'd1;
          end
          if (t == 16'd0 && (stop_issue || done_rd)) s <= S_DRAIN;
          if (!stop_issue && (done_rd || ((ack && cti != 3'b010) || !stb))) stop_issue <= 1'b1;
        end
        S_DRAIN: begin
          // keep DQM low while read data is still coming out
          sd_dqm <= 2'b00;
          if (rd_pipe == '0 && !cap_hi) begin
            s <= S_PRE; s_after <= S_IDLE; t <= 16'd0;
          end
        end
        S_PRE: if (t == 16'd0 && ras_t >= 4'(T_RAS) && !hi_pend) begin
          {sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n} <= C_PRE; sd_a[10] <= 1'b1;
          t <= 16'(T_RP - 1); s <= S_WAIT;
        end
        S_WAIT: if (t == 16'd0) s <= s_after;
        default: s <= S_IDLE;
      endcase

      // second halfword of a write
      if (hi_pend && s != S_WRITE) begin
        sd_dq_o <= hi_dat; sd_dqm <= hi_dqm; sd_dq_oe <= 1'b1;
        hi_pend <= 1'b0; t <= 16'(T_WR);         // write recovery before PRECHARGE
      end
    end
  end
endmodule
`default_nettype wire
