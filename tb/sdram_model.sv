// sdram_model.sv — behavioural x16 SDR SDRAM (W9825G6KH class: 4 banks,
// 8192 rows, 512 columns) for testing sdram_ctrl. The SDRAM clock is the
// inverted system clock, so commands are sampled on the falling edge of
// `clk`. Read data for a READ sampled at falling edge n0 is driven at falling
// edge n0+CL (+1 per beat) and held for one SDRAM clock.
// Checks, counted in `errors` and printed: power-up order (precharge-all,
// two or more refreshes, mode register before use), tRCD, tRP, tRAS, tRC,
// tWR, tMRD, access to a closed bank, ACT to an open bank, and the refresh
// interval (8192 refreshes per 64 ms -> at most TREFI_MAX cycles apart).
`default_nettype none
/* verilator lint_off BLKSEQ */
/* verilator lint_off UNUSEDSIGNAL */
module sdram_model #(
  parameter int ROWS      = 8192,
  parameter int COLS      = 512,
  parameter int T_RCD     = 2,
  parameter int T_RP      = 2,
  parameter int T_RAS     = 4,
  parameter int T_RC      = 5,
  parameter int T_WR      = 2,
  parameter int T_MRD     = 2,
  parameter int TREFI_MAX = 600,       // cycles between refreshes (7.8 us at 75 MHz ≈ 585)
  parameter int RD_EARLY  = 0          // read data this many edges early (the board at 36 MHz: 1)
) (
  input  logic        clk,                  // system clock; SDRAM samples on its falling edge
  input  logic        cke,
  input  logic        cs_n, ras_n, cas_n, we_n,
  input  logic [1:0]  ba,
  input  logic [12:0] a,
  input  logic [1:0]  dqm,
  input  logic [15:0] dq_i,                 // from the controller
  input  logic        dq_oe,                // controller drives dq
  output logic [15:0] dq_o,                 // to the controller
  output int          errors,
  output int          refreshes
);
  logic [15:0] mem [0:4*ROWS*COLS-1];
  int          now = 0;
  int          act_t [4], pre_t [4], wr_t [4];
  logic        open_b [4];
  logic [12:0] row_b [4];
  int          last_ref = 0, mrs_t = -100, ref_n = 0;
  bit          pre_all_seen = 0, mrs_seen = 0;
  int          cl = 2, bl = 1;
  // pending read beats: data valid at falling edge `due`
  int          rd_due [$];
  int          rd_adr [$];
  // second beat of a BL=2 write lands one edge after the command
  logic [1:0]  dqm_h [0:3];                // DQM of the last edges (read masking, latency 2)
  bit          wr_beat_pending = 0;
  int          wr_beat_now = 0, wr_b = 0, wr_c = 0;
  logic [12:0] wr_row = 13'h0;

  initial begin
    errors = 0; refreshes = 0;
    for (int i = 0; i < 4; i++) begin act_t[i] = -100; pre_t[i] = -100; wr_t[i] = -100; open_b[i] = 0; end
  end

  // load a word-per-line hex image at RAM offset 0 (testbench preload),
  // using the controller's address map: row [24:12], bank [11:10], column [9:1]
  logic [31:0] pre_img [0:(1 << 22) - 1];    // staging for preload (up to 16 MB: Doom is 4.8, pokeemerald 14.6)
  task automatic preload(string file, int words);
    $readmemh(file, pre_img);
    for (int w = 0; w < words; w++) begin
      int ba_ = w * 4;
      int r = (ba_ >> 12) & 8191, b = (ba_ >> 10) & 3, c = (ba_ >> 1) & 511;
      mem[idx(b, 13'(r), c)]     = pre_img[w][15:0];
      mem[idx(b, 13'(r), c + 1)] = pre_img[w][31:16];
    end
  endtask

  task automatic fail(string what);
    errors++;
    if (errors <= 10) $display("SDRAM model: %s at cycle %0d", what, now);
  endtask

  function automatic int idx(int b, logic [12:0] r, int c);
    return (b * ROWS + int'(r)) * COLS + c;
  endfunction

  logic [3:0] cmd;
  assign cmd = {cs_n, ras_n, cas_n, we_n};
  localparam logic [3:0] C_ACT = 4'b0011, C_RD = 4'b0101, C_WR = 4'b0100,
                         C_PRE = 4'b0010, C_REF = 4'b0001, C_MRS = 4'b0000;

  always @(negedge clk) begin
    now++;
    dq_o = 16'hxxxx;
    dqm_h[now & 3] = dqm;
    if (rd_due.size() != 0 && rd_due[0] == now) begin
      dq_o = mem[rd_adr[0]];
      if (dqm_h[(now - 2 + RD_EARLY) & 3] != 2'b00) fail("read data masked by DQM");
      void'(rd_due.pop_front()); void'(rd_adr.pop_front());
    end
    if (wr_beat_pending && wr_beat_now == now) begin
      int c1 = (wr_c & ~1) | ((wr_c + 1) & 1);
      if (!dqm[0]) mem[idx(wr_b, wr_row, c1)][7:0]  = dq_i[7:0];
      if (!dqm[1]) mem[idx(wr_b, wr_row, c1)][15:8] = dq_i[15:8];
      if (!dq_oe) fail("write beat 1 without driven data");
      wr_beat_pending = 0;
    end
    if (cke && !cs_n) begin
      int b = int'(ba);
      case (cmd)
        C_MRS: begin
          if (!pre_all_seen || ref_n < 2) fail("MRS before precharge-all + 2 refreshes");
          for (int i = 0; i < 4; i++) if (open_b[i]) fail("MRS with an open bank");
          cl = int'(a[6:4]); bl = 1 << int'(a[2:0]);
          if (cl != 2 && cl != 3) fail("CAS latency not 2 or 3");
          mrs_seen = 1; mrs_t = now;
        end
        C_REF: begin
          for (int i = 0; i < 4; i++) begin
            if (open_b[i]) fail("REFRESH with an open bank");
            if (now - pre_t[i] < T_RP) fail("tRP before REFRESH");
            if (now - act_t[i] < T_RC) fail("tRC before REFRESH");
          end
          if (mrs_seen && now - last_ref > TREFI_MAX) fail("refresh interval exceeded");
          last_ref = now; ref_n++; refreshes++;
          for (int i = 0; i < 4; i++) act_t[i] = now;   // tRFC ~ tRC
        end
        C_ACT: begin
          if (!mrs_seen) fail("ACTIVATE before the mode register");
          if (now - mrs_t < T_MRD) fail("tMRD");
          if (open_b[b]) fail("ACTIVATE to an open bank");
          if (now - pre_t[b] < T_RP) fail("tRP");
          if (now - act_t[b] < T_RC) fail("tRC");
          open_b[b] = 1; row_b[b] = a; act_t[b] = now;
        end
        C_RD, C_WR: begin
          if (!open_b[b]) fail("READ/WRITE to a closed bank");
          if (now - act_t[b] < T_RCD) fail("tRCD");
          for (int k = 0; k < bl; k++) begin
            int c = (int'(a[8:0]) & ~(bl - 1)) | ((int'(a[8:0]) + k) & (bl - 1));   // sequential, wraps
            if (cmd == C_RD) begin
              rd_due.push_back(now + cl + k - RD_EARLY);
              rd_adr.push_back(idx(b, row_b[b], c));
            end
          end
          if (cmd == C_WR) begin
            // beat 0 with the command, beat 1 on the next edge (above)
            wr_beat_pending = (bl > 1); wr_beat_now = now + 1;
            wr_b = b; wr_row = row_b[b]; wr_c = int'(a[8:0]);
            if (!dqm[0]) mem[idx(b, row_b[b], wr_c)][7:0]  = dq_i[7:0];
            if (!dqm[1]) mem[idx(b, row_b[b], wr_c)][15:8] = dq_i[15:8];
            if (!dq_oe) fail("WRITE without driven data");
            wr_t[b] = now + bl - 1;
          end
          if (a[10]) fail("auto-precharge not expected from this controller");
        end
        C_PRE: begin
          if (a[10]) begin
            for (int i = 0; i < 4; i++) begin
              if (open_b[i] && now - act_t[i] < T_RAS) fail("tRAS");
              if (open_b[i] && now - wr_t[i] <= T_WR - 1) fail("tWR");
              if (open_b[i]) pre_t[i] = now;
              open_b[i] = 0;
            end
            if (!mrs_seen) begin pre_all_seen = 1; for (int i = 0; i < 4; i++) pre_t[i] = now; end
          end else begin
            if (open_b[b] && now - act_t[b] < T_RAS) fail("tRAS");
            if (open_b[b] && now - wr_t[b] <= T_WR - 1) fail("tWR");
            open_b[b] = 0; pre_t[b] = now;
          end
        end
        default: ;
      endcase
    end
  end
endmodule
/* verilator lint_on UNUSEDSIGNAL */
/* verilator lint_on BLKSEQ */
`default_nettype wire
