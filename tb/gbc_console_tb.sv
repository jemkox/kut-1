// gbc_console_tb.sv — the whole GBC console bitstream (rtl/gbc/gbc_shell.sv
// with the core and the shell firmware) against models of the watch board:
// the PSRAM, the SPI NAND holding the game, the AMOLED (+panel_real), and the
// ESP32's end of the link (tb/esp_console_dpi.sv). make gbc_console_test
//   +nand_img=ROM +nand_at=OFFSET   the game in the NAND model
//   +asset_len=N                    its size, for CONSOLE_START
//   +down_ms=T  +press_ms=T          the ESP32's script (esp_console_sim.c)
//   +save_in=F +save_out=F           the save sent in / received back
//   +dump=F                          the panel's frame memory at the end
//   +max_ms=T                        stop after T ms of shell time
// Clocks as in the SoC bench: the shell's clk is 2 time units (one "75 MHz"
// cycle), the core's clk_g 4.5 (33.3 MHz).
`default_nettype none
/* verilator lint_off BLKSEQ */
module gbc_console_tb;
  logic clk = 1'b0, clk_g = 1'b0, rst = 1'b1, rst_g = 1'b1;
  always #1 clk <= ~clk;
  always #2.25 clk_g <= ~clk_g;
  logic clk90;
  assign #0.5 clk90 = clk;

  // PSRAM
  logic        ps_ce_n, ps_ck, ps_oe, ps_dqs_oe, ps_dqs_oen, ps_dqs_o, m_dq_oe, m_dqs_oe, m_dqs;
  logic [7:0]  ps_do, ps_oen, m_dq;
  int          ps_errors, ps_push, ps_reads, ps_writes;
  assign ps_oe     = !(&ps_oen);
  assign ps_dqs_oe = !ps_dqs_oen;
  wire  [7:0]  ps_dq  = ps_oe ? ps_do : m_dq_oe ? m_dq : 8'h00;
  wire         ps_dqs = ps_dqs_oe ? ps_dqs_o : m_dqs_oe ? m_dqs : 1'b0;
  aps_psram_model RAMM(.ce_n(ps_ce_n), .ck(ps_ck), .dq_i(ps_dq), .dq_host_oe(ps_oe),
    .dq_o(m_dq), .dq_oe(m_dq_oe), .dqs_i(ps_dqs), .dqs_host_oe(ps_dqs_oe), .dqs_o(m_dqs),
    .dqs_oe(m_dqs_oe), .errors(ps_errors), .reads(ps_reads), .writes(ps_writes), .pushouts(ps_push));

  // NAND
  logic       n_sck, n_cs, n_ctl_oe;
  logic [3:0] n_io_o, n_io_oe, nm_o, nm_oe, n_io;
  int         n_errors, n_rd, n_pg, n_er;
  always_comb for (int i = 0; i < 4; i++)
    n_io[i] = n_io_oe[i] ? n_io_o[i] : nm_oe[i] ? nm_o[i] : 1'b1;
  spinand_model NANDM(.clk(clk), .sck(n_ctl_oe ? n_sck : 1'b0), .cs_n(n_ctl_oe ? n_cs : 1'b1),
    .io_i(n_io), .host_oe(n_io_oe), .io_o(nm_o), .io_oe(nm_oe), .errors(n_errors),
    .n_read(n_rd), .n_prog(n_pg), .n_erase(n_er));

  // the panel
  logic       q_sclk, q_cs_n, q_te;
  logic [3:0] q_d;
  int         p_frames, p_errors, p_cmds;
  co5300_model PANEL(.clk(clk), .sclk(q_sclk), .cs_n(q_cs_n), .d(q_d), .te(q_te),
                     .frames(p_frames), .errors(p_errors), .cmds(p_cmds));

  // the ESP32
  logic u1_txd, u1_rxd;
  int   e_errors, e_state, e_hb;
  esp_console_dpi ESP(.clk(clk), .rxd(u1_txd), .txd(u1_rxd), .errors(e_errors), .state(e_state),
                      .heartbeats(e_hb));

  logic        th_we;
  logic [31:0] th;
  gbc_shell #(.PS_INIT_US(2), .FW_HEX(`FW_HEX), .SIM(1'b1)) DUT(
    .clk, .clk90, .rst, .clk_g, .rst_g,
    .uart1_txd(u1_txd), .uart1_rxd(u1_rxd),
    .nand_sck(n_sck), .nand_cs_n(n_cs), .nand_ctl_oe(n_ctl_oe), .nand_io_o(n_io_o),
    .nand_io_oe(n_io_oe), .nand_io_i(n_io),
    .q_sclk, .q_cs_n, .q_d, .te(q_te),
    .ps_ce_n, .ps_ck, .ps_dq_o(ps_do), .ps_dq_oen(ps_oen), .ps_dq_i(ps_dq),
    .ps_dqs_o, .ps_dqs_oen, .ps_dqs_i(ps_dqs),
    .tohost_we(th_we), .tohost(th));

  // the core's frames, counted where they leave it
  int gb_frames = 0, mcyc = 0, stalls = 0;
  always @(posedge clk_g) begin
    if (DUT.fstart) gb_frames++;
    if (DUT.CORE.cpu_ce) mcyc++;
    if (DUT.CORE.ce && DUT.CORE.stall) stalls++;
  end

  longint cyc = 0;
  int     max_ms = 3000;
  string  df = "";
  initial begin
    void'($value$plusargs("max_ms=%d", max_ms));
    void'($value$plusargs("dump=%s", df));
    repeat (10) @(posedge clk);
    rst = 1'b0; rst_g = 1'b0;
  end
  always @(posedge clk) begin
    cyc++;
    if (th_we) $display("#SHELL tohost %h at %0d ms", th, cyc / 75000);
    if (cyc % 750_000 == 0)
      $display("#TB %0d ms: core frames %0d, panel frames %0d, heartbeats %0d; core pc %h run %0d lcd %0d cart req %0d ready %0d; M-cycles %0d, stalled ticks %0d",
               cyc / 75000, gb_frames, p_frames, e_hb, DUT.CORE.cpu.pc, DUT.run, DUT.lcd_on, DUT.c_req, DUT.c_ready, mcyc, stalls);
    if ((e_state & 4) != 0 || cyc / 75000 >= max_ms) begin
      $display("#TB end at %0d ms: esp state %0d, core frames %0d, panel frames %0d, heartbeats %0d",
               cyc / 75000, e_state, gb_frames, p_frames, e_hb);
      $display("#TB errors: esp %0d, panel %0d, psram %0d, nand %0d (nand reads %0d)",
               e_errors, p_errors, ps_errors, n_errors, n_rd);
      if (df != "") PANEL.dump(df);
      if ((e_state & 4) != 0 && e_errors == 0 && p_errors == 0 && ps_errors == 0 && n_errors == 0)
        $display("TEST PASSED");
      else $display("TEST FAILED");
      $finish;
    end
  end
endmodule
`default_nettype wire
