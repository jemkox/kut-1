// gbc_dev_tb.sv — the devkit console (rtl/gbc/gbc_dev.sv) with the Dock's
// SDRAM model and a PC on the serial port (`make gbc_dev_test`).
//   +host_in=FILE  what the PC sends (tools/gbc_dev.py script): records of
//                  gap (4 bytes, LE, clocks of silence before it), n (2), n bytes
//   +out=FILE      every byte the FPGA sends, one hex byte a line
//   +frames=N      stop once N frames are written and the streamer is done
//   +max_ms=N      give up after N ms of simulated time
// 36 MHz, 2 Mbaud, as on the board.
`default_nettype none
/* verilator lint_off BLKSEQ */
module gbc_dev_tb;
  localparam int DIV = 18;
  logic clk = 1'b0, rst = 1'b1;
  always #1 clk = ~clk;
  int cyc = 0;
  always @(posedge clk) begin cyc <= cyc + 1; if (cyc == 20) rst <= 1'b0; end

  logic        txd, rxd = 1'b1, led;
  logic        cs_n, ras_n, cas_n, we_n, dq_oe;
  logic [1:0]  ba, dqm;
  logic [12:0] a;
  logic [15:0] dq_o, dq_i;
  int          sd_errors, sd_refreshes;
`ifndef SD_RD_EARLY
`define SD_RD_EARLY 0
`endif
  // SD_RD_EARLY=1: the SDRAM answers a cycle early and the controller reads
  // a cycle early (RD_EXTRA -1), as on the board at 36 MHz
  gbc_dev #(.CLK_HZ(36_000_000), .BAUD_DIV(DIV), .SD_INIT_US(10), .SD_RD_EXTRA(-`SD_RD_EARLY)) DUT(
    .clk, .rst, .txd, .rxd, .led,
    .sd_cs_n(cs_n), .sd_ras_n(ras_n), .sd_cas_n(cas_n), .sd_we_n(we_n), .sd_ba(ba), .sd_a(a),
    .sd_dqm(dqm), .sd_dq_o(dq_o), .sd_dq_oe(dq_oe), .sd_dq_i(dq_i));
  // 36 MHz: tRCD/tRP 15 ns = 1, tRAS 42 ns = 2, tRC 60 ns = 3, 7.8 us = 281
  sdram_model #(.T_RCD(1), .T_RP(1), .T_RAS(2), .T_RC(3), .TREFI_MAX(290), .RD_EARLY(`SD_RD_EARLY)) M(
    .clk, .cke(1'b1), .cs_n, .ras_n, .cas_n, .we_n, .ba, .a, .dqm, .dq_i(dq_o), .dq_oe,
    .dq_o(dq_i), .errors(sd_errors), .refreshes(sd_refreshes));

  // ---- the PC's side: records from +host_in, 8N1 at DIV clocks a bit ----
  int     sent = 0;
  logic   in_done = 1'b0;
  initial begin
    string fn;
    int fd, c, gap, n;
    if (!$value$plusargs("host_in=%s", fn)) in_done = 1'b1;
    else begin
      fd = $fopen(fn, "rb");
      if (fd == 0) begin $display("host_in: cannot open %s", fn); $finish; end
      @(negedge rst);
      for (;;) begin
        c = $fgetc(fd);
        if (c < 0) break;
        gap = c | $fgetc(fd) << 8 | $fgetc(fd) << 16 | $fgetc(fd) << 24;
        n = $fgetc(fd) | $fgetc(fd) << 8;
        repeat (gap) @(posedge clk);
        for (int i = 0; i < n; i++) begin
          logic [9:0] f;
          f = {1'b1, 8'($fgetc(fd)), 1'b0};
          for (int k = 0; k < 10; k++) begin rxd = f[k]; repeat (DIV) @(posedge clk); end
          sent++;
        end
      end
      $display("host: %0d bytes sent by %0d us", sent, cyc / 36);
      in_done = 1'b1;
    end
  end

  // ---- what the FPGA sends ----
  int out_fd = 0, rbit = 0, rt = 0, nout = 0;
  logic [7:0] rsh;
  logic [2:0] ts = 3'b111;
  initial begin
    string fn;
    if ($value$plusargs("out=%s", fn)) out_fd = $fopen(fn, "w");
  end
  always @(posedge clk) begin
    ts <= {ts[1:0], txd};
    if (rbit == 0) begin
      if (ts[2:1] == 2'b10) begin rbit <= 10; rt <= DIV / 2; end
    end else if (rt == DIV - 1) begin
      rt <= 0; rbit <= rbit - 1;
      if (rbit >= 2 && rbit <= 9) rsh <= {ts[2], rsh[7:1]};
      if (rbit == 1) begin
        if (!ts[2]) $display("rx: framing error at %0d", cyc);
        if (out_fd != 0) $fwrite(out_fd, "%02x\n", rsh);
        nout <= nout + 1;
      end
    end else rt <= rt + 1;
  end

  // ---- the end ----
  int want_frames = 4, max_ms = 2000, idle = 0;
  initial begin
    void'($value$plusargs("frames=%d", want_frames));
    void'($value$plusargs("max_ms=%d", max_ms));
  end
  always @(posedge clk) begin
    // (0: ST_IDLE and T_IDLE; naming them through the hierarchy crashes Verilator 5)
    idle <= (DUT.st == 0 && DUT.ts == 0 && !DUT.tq_v && !DUT.u_busy && rbit == 0) ? idle + 1 : 0;
    if ((in_done && int'(DUT.frames) >= want_frames && idle > 40 * DIV) || cyc / 36000 >= max_ms) begin
      $display("gbc_dev_tb: %0d frames, %0d bytes out, %0d ms, SDRAM model errors %0d, refreshes %0d%s",
               DUT.frames, nout, cyc / 36000, sd_errors, sd_refreshes,
               cyc / 36000 >= max_ms ? " (time limit)" : "");
      if (out_fd != 0) $fclose(out_fd);
      $finish;
    end
  end
endmodule
`default_nettype wire
