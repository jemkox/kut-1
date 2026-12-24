// psram_ctrl.sv — Wishbone slave for the watch's RAM: one x8 Octal DDR PSRAM
// (contract D-22: AP Memory APS512XXN class, 64 MB; the protocol is that of
// the APS256XXN-OBx9 datasheet rev 1.2, the 512 Mbit part being two such dies).
// Same Wishbone port as sdram_ctrl, so the SoC takes either.
//
// CK runs at the full system clock: psram_phy puts two bytes on the pins
// each cycle (DDR output registers, CK from clk90) and samples the read data
// at four phases, of which the calibration keeps the pair that reads back.
// Cycle c of an access is CK clock c + 1 of the datasheet.
//
// Access (datasheet §7.3-7.6): INST in cycle 0, address A3 A2 / A1 A0 in
// cycles 1 / 2. Linear burst read 20h: the PSRAM drives DQS low, then after
// LC to 2 x LC clocks (variable latency: a refresh may push it out) data with
// DQS high on byte 0, low on byte 1, ...; the first DQS high marks byte 0, so
// pushout needs no special case. Linear burst write A0h: data from cycle 3 +
// WLC, DQS/DM driven by us as the byte mask. Mode register write C0h:
// latency 1, the byte in cycle 4. Global Reset FFh: INST over 4 cycles.
//
// * Reads: a burst (CTI 010) fetches up to 8 words, not past the 2 KB page
//   (a longer burst continues in a new access); a classic cycle one word.
// * Writes: single words, posted (acknowledged at once), DM masks bytes.
// * Addresses at or above MEM_BYTES answer ERR (contract §4). A read whose
//   data never comes (no DQS) answers ERR too.
// * Power-up: wait INIT_US (tPU 150 us), Global Reset, tRST 2 us, MR0
//   (variable latency LC, half drive), MR4 (WLC; 1x refresh when the
//   temperature allows, not the default 4x), MR8 (x8), calibration (4
//   words written to the top 64 bytes and read back with each sample phase).
// * The PSRAM refreshes itself; every access keeps CE# low far below tCEM
//   (4 us), and CE# stays high 2 cycles between accesses (tCPH 15 ns).
`default_nettype none
module psram_ctrl #(
  parameter int CLK_HZ    = 75_000_000,
  parameter int INIT_US   = 150,          // power-up wait (simulation may shorten it)
  parameter int MEM_BYTES = 64 << 20,
  parameter bit CAP_PREF  = 1'b1          // sample phase kept when both work
) (
  input  logic        clk,
  input  logic        clk90,              // clk shifted by 90 degrees (PLL)
  input  logic        rst,
  // Wishbone slave (region decoded by the bus)
  input  logic        stb, we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,                // byte address inside the RAM window
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] dat_w,
  input  logic [3:0]  sel,
  input  logic [2:0]  cti,
  output logic        ack,
  output logic        err,
  output logic [31:0] dat_r,
  output logic        ready,              // power-up and calibration done (SYSCTL.RAM_READY)
  output logic [1:0]  cal_ok,             // [0] phase (0, 180) worked, [1] phase (90, 270)
  // PSRAM pins (the board top adds IOBUFs: *_o to I, *_oen to OEN)
  output logic        ps_ce_n,
  output logic        ps_ck,
  output logic [7:0]  ps_dq_o,
  output logic [7:0]  ps_dq_oen,
  input  logic [7:0]  ps_dq_i,
  output logic        ps_dqs_o,
  output logic        ps_dqs_oen,
  input  logic        ps_dqs_i
);
  // ---- latencies for CK = CLK_HZ (datasheet tables 5 and 15) ----
  localparam int CK_MHZ = CLK_HZ / 1_000_000;
  localparam int LC     = CK_MHZ <= 66 ? 3 : CK_MHZ <= 109 ? 4 : CK_MHZ <= 133 ? 5 : 6;
  localparam logic [2:0] LC_CODE  = 3'(LC - 3);                              // MR0[4:2]
  localparam logic [2:0] WLC_CODE = LC == 3 ? 3'b000 : LC == 4 ? 3'b100 :
                                    LC == 5 ? 3'b010 : 3'b110;               // MR4[7:5]
  localparam int D_CYC    = 3 + LC;               // first write data cycle (WLC = LC)
  localparam int RD_LIMIT = 3 + 2 * LC + 16;      // no DQS by this cycle: no data
  localparam int T_INIT   = INIT_US * (CLK_HZ / 1_000_000);
  localparam int T_RST    = 2 * (CLK_HZ / 1_000_000) + 1;

  localparam logic [7:0] I_RD = 8'h20, I_WR = 8'hA0, I_MRW = 8'hC0, I_RESET = 8'hFF;
  typedef enum logic [1:0] {K_READ, K_WRITE, K_MRW, K_RESET} kind_t;

  // calibration pattern: 4 words in the top 64 bytes of the PSRAM (nothing
  // is loaded there at boot), read back with each sample phase
  localparam logic [31:0] CAL_A = 32'(MEM_BYTES - 64);
  function automatic logic [31:0] pat(input logic [1:0] i);
    case (i)
      2'd0: pat = 32'h00FF_55AA;
      2'd1: pat = 32'hA55A_0FF0;
      2'd2: pat = 32'h1234_5678;
      default: pat = 32'hEDCB_A987;
    endcase
  endfunction

  typedef enum logic [3:0] {S_PU, S_TRST, S_MR4, S_MR8, S_CALW, S_CALR,
                            S_IDLE, S_OP, S_GAP, S_FAIL} st_t;
  st_t s, s_after;
  logic [16:0] t;

  // ---- PHY ----
  logic       p_ce_n, p_ck_en, p_dq_oe, p_dqs0, p_dqs1, p_dqs_oe, phase;
  logic [7:0] p_dq0, p_dq1, rq0, rq1;
  logic       rs0, rs1;
  psram_phy PHY(.clk(clk), .clk90(clk90), .ce_n(p_ce_n), .ck_en(p_ck_en), .dq0(p_dq0),
    .dq1(p_dq1), .dq_oe(p_dq_oe), .dqs0(p_dqs0), .dqs1(p_dqs1), .dqs_oe(p_dqs_oe),
    .phase(phase), .rq0(rq0), .rq1(rq1), .rs0(rs0), .rs1(rs1),
    .ps_ce_n(ps_ce_n), .ps_ck(ps_ck), .ps_dq_o(ps_dq_o), .ps_dq_oen(ps_dq_oen),
    .ps_dq_i(ps_dq_i), .ps_dqs_o(ps_dqs_o), .ps_dqs_oen(ps_dqs_oen), .ps_dqs_i(ps_dqs_i));

  // ---- the access being run ----
  kind_t       k;
  logic [7:0]  inst;
  logic [31:0] a;                         // PSRAM byte address
  logic [31:0] wd;                        // write word, or the MR byte in [7:0]
  logic [3:0]  wm;                        // write byte mask (1 = write)
  logic [3:0]  nwords;                    // words to read
  logic [7:0]  c;                         // cycle of the access just set up
  logic        from_wb;                   // a Wishbone read (else calibration)

  // ---- read data ----
  logic        rd_on, rd_go;              // watching for data / byte 0 seen
  logic [4:0]  rd_n;                      // bytes taken so far
  logic [3:0]  rd_w;                      // words completed
  logic [39:0] rd_buf;                    // bytes not yet in a word, oldest lowest
  logic [2:0]  rd_cnt;                    // how many
  logic        rd_bad;                    // DQS out of step with the bytes
  logic        rd_timeout;
  logic        done_rd;                   // the master wants no more words
  logic [31:0] next_a;                    // where a continued burst resumes
  logic        cont;                      // a burst continues in a new access
  logic [1:0]  cal_i;                     // calibration word / pass
  logic        cal_pass_bad;

  logic [7:0] nc;
  assign nc = c + 8'd1;

  function automatic logic [7:0] byte_of(input logic [31:0] w, input logic [1:0] i);
    byte_of = w[8 * i +: 8];
  endfunction

  // the cycle in which CE# goes high again, for the non-read kinds
  logic [7:0] end_cyc;
  always_comb
    case (k)
      K_WRITE: end_cyc = 8'(D_CYC + 2);
      K_MRW:   end_cyc = 8'd5;
      default: end_cyc = 8'd4;           // Global Reset: INST over 4 cycles
    endcase

  // ---- start an access: cycle 0 ----
  task automatic start(input kind_t kk, input logic [7:0] ii, input logic [31:0] aa,
                       input logic [31:0] dd, input logic [3:0] mm, input logic [3:0] nw,
                       input logic wb);
    k <= kk; inst <= ii; a <= aa; wd <= dd; wm <= mm; nwords <= nw; from_wb <= wb;
    c <= 8'd0;
    p_ce_n <= 1'b0; p_ck_en <= 1'b1; p_dq0 <= ii; p_dq1 <= ii; p_dq_oe <= 1'b1; p_dqs_oe <= 1'b0;
    rd_on <= kk == K_READ; rd_go <= 1'b0; rd_n <= '0; rd_w <= '0; rd_cnt <= '0;
    rd_bad <= 1'b0; rd_timeout <= 1'b0;
    s <= S_OP;
  endtask

  // ---- read stream: this cycle's two samples, in time order ----
  // take0 / take1: the sample is a data byte; byte i must have DQS = !i[0]
  logic        take0, take1;
  always_comb begin
    take0 = 1'b0; take1 = 1'b0;
    if (rd_on && s == S_OP) begin
      if (rd_go) begin
        take0 = 1'b1; take1 = 1'b1;
      end else if (c >= 8'd6) begin
        take0 = rs0;
        take1 = rs0 || rs1;
      end
    end
  end
  logic [39:0] buf_n;                     // rd_buf with this cycle's bytes appended
  logic [2:0]  cnt_n;
  logic        dqs_bad;
  always_comb begin
    buf_n = rd_buf; cnt_n = rd_cnt; dqs_bad = 1'b0;
    if (take0) begin
      buf_n[8 * cnt_n +: 8] = rq0; cnt_n = cnt_n + 3'd1;
      if (rs0 != !rd_n[0]) dqs_bad = 1'b1;
    end
    if (take1) begin
      buf_n[8 * cnt_n +: 8] = rq1; cnt_n = cnt_n + 3'd1;
      if (rs1 != !(rd_n[0] ^ take0)) dqs_bad = 1'b1;
    end
  end

  always_ff @(posedge clk) begin
    ack <= 1'b0;
    err <= 1'b0;
    if (t != '0) t <= t - 17'd1;

    if (rst) begin
      s <= S_PU; t <= 17'(T_INIT); ready <= 1'b0; cal_ok <= 2'b00; phase <= CAP_PREF;
      p_ce_n <= 1'b1; p_ck_en <= 1'b0; p_dq_oe <= 1'b0; p_dqs_oe <= 1'b0;
      p_dq0 <= '0; p_dq1 <= '0; p_dqs0 <= 1'b0; p_dqs1 <= 1'b0;
      rd_on <= 1'b0; cont <= 1'b0; done_rd <= 1'b1; cal_i <= '0;
    end else begin
      // the master ended its burst (last beat acked with CTI 111, classic
      // cycle acked, or it dropped STB)
      if ((ack && cti != 3'b010) || !stb) done_rd <= 1'b1;
      if (!stb) cont <= 1'b0;

      case (s)
        // ---- power-up ----
        S_PU:    if (t == '0) start(K_RESET, I_RESET, '0, '0, '0, '0, 1'b0);
        S_TRST:  if (t == '0) begin s_after <= S_MR4;
                   start(K_MRW, I_MRW, 32'h0, {24'h0, 2'b00, 1'b0, LC_CODE, 2'b01}, '0, '0, 1'b0); end
        S_MR4:   begin s_after <= S_MR8;
                   start(K_MRW, I_MRW, 32'h4, {24'h0, WLC_CODE, 2'b01, 3'b000}, '0, '0, 1'b0); end
        S_MR8:   begin s_after <= S_CALW; cal_i <= '0;
                   start(K_MRW, I_MRW, 32'h8, 32'h0, '0, '0, 1'b0); end
        S_CALW:  begin
                   s_after <= cal_i == 2'd3 ? S_CALR : S_CALW;
                   cal_i <= cal_i + 2'd1;
                   start(K_WRITE, I_WR, CAL_A + {28'h0, cal_i, 2'b00}, pat(cal_i), 4'hF, '0, 1'b0);
                 end
        S_CALR:  begin                   // cal_i: 0 phase (0, 180), 1 phase (90, 270)
                   phase <= cal_i[0]; cal_pass_bad <= 1'b0; s_after <= S_CALR;
                   start(K_READ, I_RD, CAL_A, '0, '0, 4'd4, 1'b0);
                 end
        // ---- normal operation ----
        S_IDLE: begin
          if (stb && !(ack || err)) begin
            if (cont) begin
              start(K_READ, I_RD, next_a, '0, '0,
                    4'(next_a[10:2] > 9'd504 ? 10'd512 - {1'b0, next_a[10:2]} : 10'd8), 1'b1);
            end else if ({5'b0, adr[26:0]} >= 32'(MEM_BYTES)) begin
              err <= 1'b1;
            end else if (we) begin
              ack <= 1'b1;                // posted
              start(K_WRITE, I_WR, {5'b0, adr[26:2], 2'b00}, dat_w, sel, '0, 1'b0);
            end else begin
              done_rd <= 1'b0;
              start(K_READ, I_RD, {5'b0, adr[26:2], 2'b00}, '0, '0,
                    cti != 3'b010 ? 4'd1 :
                    4'(adr[10:2] > 9'd504 ? 10'd512 - {1'b0, adr[10:2]} : 10'd8), 1'b1);
            end
          end
        end
        S_OP: begin
          c <= nc;
          // DQ / DQS for the next cycle
          if (nc == 8'd1) begin
            p_dq0 <= byte_of(a, 2'd3); p_dq1 <= byte_of(a, 2'd2);
          end else if (nc == 8'd2) begin
            p_dq0 <= byte_of(a, 2'd1); p_dq1 <= byte_of(a, 2'd0);
          end else if (k == K_READ) begin
            p_dq_oe <= 1'b0; p_dqs_oe <= 1'b0;
          end else if (k == K_RESET) begin
            p_dq0 <= inst; p_dq1 <= inst;
          end else if (k == K_MRW) begin
            p_dq0 <= wd[7:0]; p_dq1 <= wd[7:0]; p_dqs_oe <= 1'b1; p_dqs0 <= 1'b0; p_dqs1 <= 1'b0;
          end else begin                  // write: latency, then the masked bytes
            p_dqs_oe <= 1'b1;
            if (nc == 8'(D_CYC)) begin
              p_dq0 <= byte_of(wd, 2'd0); p_dq1 <= byte_of(wd, 2'd1);
              p_dqs0 <= !wm[0]; p_dqs1 <= !wm[1];
            end else if (nc == 8'(D_CYC + 1)) begin
              p_dq0 <= byte_of(wd, 2'd2); p_dq1 <= byte_of(wd, 2'd3);
              p_dqs0 <= !wm[2]; p_dqs1 <= !wm[3];
            end else begin
              p_dq0 <= '0; p_dq1 <= '0; p_dqs0 <= 1'b0; p_dqs1 <= 1'b0;
            end
          end
          // end of the access
          if ((k != K_READ && nc == end_cyc) || (k == K_READ && (!rd_on || rd_timeout))) begin
            p_ce_n <= 1'b1; p_ck_en <= 1'b0; p_dq_oe <= 1'b0; p_dqs_oe <= 1'b0;
            rd_on <= 1'b0;
            t <= 17'd1; s <= S_GAP;
            if (k == K_RESET) begin t <= 17'(T_RST); s <= S_TRST; end
          end
        end
        S_FAIL: begin
          // Calibration failed on both phases: never expose uncalibrated RAM
          if (stb && !(ack || err)) err <= 1'b1;
        end
        S_GAP: if (t == '0) begin         // CE# high for 2 cycles (tCPH)
          if (from_wb || s_after == S_IDLE) s <= S_IDLE;
          else if (s_after == S_CALR && k == K_READ) begin
            // a calibration read has finished: score it
            logic p_ok;
            p_ok = !cal_pass_bad && !rd_timeout;
            cal_ok[cal_i[0]] <= p_ok;
            if (cal_i == 2'd1) begin
              // both phases tried: only assert ready if at least one worked
              if (CAP_PREF) phase <= p_ok || !cal_ok[0];
              else          phase <= !cal_ok[0] && p_ok;
              if (cal_ok[0] || p_ok) begin
                s <= S_IDLE; ready <= 1'b1; s_after <= S_IDLE;
              end else begin
                s <= S_FAIL; ready <= 1'b0; s_after <= S_FAIL;
              end
            end else begin
              cal_i <= 2'd1; s <= S_CALR;
            end
          end else begin
            if (s_after == S_CALR) cal_i <= 2'd0;
            s <= s_after;
          end
        end
        default: s <= S_IDLE;
      endcase

      // ---- read data: from the first DQS high, two bytes a cycle ----
      if (rd_on && s == S_OP) begin
        if (take0 || take1) begin
          rd_go <= 1'b1;
          rd_n  <= rd_n + 5'(take0) + 5'(take1);
          if (dqs_bad) rd_bad <= 1'b1;
          if (cnt_n >= 3'd4) begin        // a whole word
            rd_buf <= {32'h0, buf_n[39:32]}; rd_cnt <= cnt_n - 3'd4;
            rd_w <= rd_w + 4'd1;
            if (from_wb) begin
              if (!done_rd && stb) begin
                if (rd_bad || dqs_bad) begin
                  err <= 1'b1; done_rd <= 1'b1; rd_on <= 1'b0;
                end else begin
                  ack <= 1'b1; dat_r <= buf_n[31:0];
                  next_a <= a + {26'd0, rd_w, 2'b00} + 32'd4;
                end
              end
            end else if (buf_n[31:0] != pat(rd_w[1:0]) || rd_bad || dqs_bad) begin
              cal_pass_bad <= 1'b1;
            end
            if (rd_w + 4'd1 == nwords) rd_on <= 1'b0;
          end else begin
            rd_buf <= buf_n; rd_cnt <= cnt_n;
          end
        end else if (!rd_go && c >= 8'(RD_LIMIT)) begin
          rd_timeout <= 1'b1;
        end
        if (from_wb && (done_rd || !stb)) rd_on <= 1'b0;   // the master ended early
      end
      // no data came: the beat ends in ERR
      if (rd_on && s == S_OP && rd_timeout && from_wb && !done_rd && stb) begin
        err <= 1'b1; done_rd <= 1'b1;
      end
      // a burst that still wants words after this access continues
      if (s == S_OP && k == K_READ && from_wb && !rd_on && !done_rd && stb &&
          !(ack && cti != 3'b010))
        cont <= 1'b1;
    end
  end
endmodule
`default_nettype wire
