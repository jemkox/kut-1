// w1_soc_tb.sv — runs a boot-ROM program on w1_soc (`make soc_test`).
// Prints UART0 output, decodes the display SPI stream, and passes when the
// program printed "PASS" and the SPI carried SPI_BYTES bytes summing to
// SPI_SUM (the self-test streams bytes 0..255).
`default_nettype none
/* verilator lint_off BLKSEQ */
module w1_soc_tb;
`ifndef ROM_HEX
  `define ROM_HEX "build/soc/soc_selftest.hex"
`endif
// Zephyr mode: RAM_HEX is preloaded into the SDRAM model, the run stops when
// the console shows PASS_STR, and the SPI check is skipped.
`ifndef MAX_CYCLES
  `define MAX_CYCLES 2_000_000
`endif
  logic clk = 1'b0, rst = 1'b1;
  always #1 clk <= ~clk;

  /* verilator lint_off UNUSEDSIGNAL */
  logic       u0_txd, u1_txd, lcd_cs_n, lcd_dc;
  logic [5:0] leds;
  /* verilator lint_on UNUSEDSIGNAL */
  logic       lcd_sclk, lcd_mosi, halt, tap_v;
  logic [7:0] tap_b;
  // RAM: the SDRAM model, or with -DW1_RAM_PSRAM the PSRAM model (its
  // protocol errors count as sdram_errors, its refresh pushouts as refreshes;
  // build with --timescale 1ns/1ps)
  int          sd_errors, sd_refreshes;
`ifdef W1_RAM_PSRAM
  logic        clk90;
  assign #0.5 clk90 = clk;                  // the PLL's 90-degree output
  logic        ps_ce_n, ps_ck, ps_oe, ps_dqs_oe, ps_dqs_oen, ps_dqs_o, m_dq_oe, m_dqs_oe, m_dqs;
  logic [7:0]  ps_do, ps_oen, m_dq;
  assign ps_oe     = !(&ps_oen);            // the bits switch together
  assign ps_dqs_oe = !ps_dqs_oen;
  /* verilator lint_off UNUSEDSIGNAL */
  int          ps_reads, ps_writes;
  /* verilator lint_on UNUSEDSIGNAL */
  wire  [7:0]  ps_dq  = ps_oe ? ps_do : m_dq_oe ? m_dq : 8'h00;
  wire         ps_dqs = ps_dqs_oe ? ps_dqs_o : m_dqs_oe ? m_dqs : 1'b0;
  aps_psram_model RAMM(.ce_n(ps_ce_n), .ck(ps_ck), .dq_i(ps_dq), .dq_host_oe(ps_oe),
    .dq_o(m_dq), .dq_oe(m_dq_oe), .dqs_i(ps_dqs), .dqs_host_oe(ps_dqs_oe), .dqs_o(m_dqs),
    .dqs_oe(m_dqs_oe), .errors(sd_errors), .reads(ps_reads), .writes(ps_writes),
    .pushouts(sd_refreshes));
`else
  logic        sd_cke, sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n, sd_oe;
  logic [1:0]  sd_ba, sd_dqm;
  logic [12:0] sd_a;
  logic [15:0] sd_do, sd_di;
  sdram_model RAMM(.clk(clk), .cke(sd_cke), .cs_n(sd_cs_n), .ras_n(sd_ras_n), .cas_n(sd_cas_n),
    .we_n(sd_we_n), .ba(sd_ba), .a(sd_a), .dqm(sd_dqm), .dq_i(sd_do), .dq_oe(sd_oe), .dq_o(sd_di),
    .errors(sd_errors), .refreshes(sd_refreshes));
`endif
  // the watch's SPI NAND (XT26G08D model); it sees SCK and CS# only while
  // the controller drives them, and the IO lines have pull-ups
  logic       n_sck, n_cs, n_ctl_oe;
  logic [3:0] n_io_o, n_io_oe, nm_o, nm_oe, n_io;
  int         n_errors, n_rd, n_pg, n_er;
  always_comb for (int i = 0; i < 4; i++)
    n_io[i] = n_io_oe[i] ? n_io_o[i] : nm_oe[i] ? nm_o[i] : 1'b1;
  spinand_model NANDM(.clk(clk), .sck(n_ctl_oe ? n_sck : 1'b0), .cs_n(n_ctl_oe ? n_cs : 1'b1),
    .io_i(n_io), .host_oe(n_io_oe), .io_o(nm_o), .io_oe(nm_oe), .errors(n_errors),
    .n_read(n_rd), .n_prog(n_pg), .n_erase(n_er));
  // -DW1_ESP_LINK: the ESP32's end of the UART1 link (tb/esp_link_model.sv),
  // for the NAND boot ROM; otherwise UART1's RX idles high
  logic u1_rxd;
  int   e_errors = 0;
  /* verilator lint_off UNUSEDSIGNAL */
  int   e_hello = 0;               // reported with -DW1_ESP_LINK
  /* verilator lint_on UNUSEDSIGNAL */
`ifdef W1_ESP_FW
  // -DW1_ESP_FW (with -DW1_ESP_LINK): the ESP32 firmware's own code instead
  esp_fw_dpi ESP(.clk(clk), .rxd(u1_txd), .txd(u1_rxd), .errors(e_errors), .n_hello(e_hello));
`elsif W1_ESP_LINK
  esp_link_model ESP(.clk(clk), .rxd(u1_txd), .txd(u1_rxd), .errors(e_errors), .n_hello(e_hello));
`else
  assign u1_rxd = 1'b1;
`endif
  // -DW1_HOME: the HOME image (contract §13.1): no GFX engine, the DISP_QSPI
  // framebuffer streamer on the display pins
`ifdef W1_HOME
  w1_soc #(.TICK_DIV(8), .SDRAM_INIT_US(2), .ROM_HEX(`ROM_HEX), .HAS_GFX(1'b0)) DUT(
`elsif W1_GEN3
  // -DW1_GEN3: the Gen 3 image (docs/watch1/POKEMON.md): AGB2D in GFX's place,
  // its lines to DISP_QSPI; UART0 kept for the console
  w1_soc #(.TICK_DIV(8), .SDRAM_INIT_US(2), .ROM_HEX(`ROM_HEX), .HAS_GFX(1'b0), .HAS_AGB(1'b1)) DUT(
`else
  w1_soc #(.TICK_DIV(8), .SDRAM_INIT_US(2), .ROM_HEX(`ROM_HEX)) DUT(
`endif
    .clk(clk), .rst(rst), .uart0_txd(u0_txd), .uart0_rxd(u0_rxd),
    .uart1_txd(u1_txd), .uart1_rxd(u1_rxd),
    .lcd_sclk(lcd_sclk), .lcd_mosi(lcd_mosi), .lcd_cs_n(lcd_cs_n), .lcd_dc(lcd_dc),
    .disp_sclk(q_sclk), .disp_cs_n(q_cs_n), .disp_d(q_d), .disp_te(q_te),
    .leds(leds),
    .nand_sck(n_sck), .nand_cs_n(n_cs), .nand_ctl_oe(n_ctl_oe), .nand_io_o(n_io_o),
    .nand_io_oe(n_io_oe), .nand_io_i(n_io),
`ifdef W1_RAM_PSRAM
    .clk90(clk90),
    .ps_ce_n(ps_ce_n), .ps_ck(ps_ck), .ps_dq_o(ps_do), .ps_dq_oen(ps_oen), .ps_dq_i(ps_dq),
    .ps_dqs_o(ps_dqs_o), .ps_dqs_oen(ps_dqs_oen), .ps_dqs_i(ps_dqs),
`else
    .sd_cke(sd_cke), .sd_cs_n(sd_cs_n), .sd_ras_n(sd_ras_n), .sd_cas_n(sd_cas_n), .sd_we_n(sd_we_n),
    .sd_ba(sd_ba), .sd_a(sd_a), .sd_dqm(sd_dqm), .sd_dq_o(sd_do), .sd_dq_oe(sd_oe), .sd_dq_i(sd_di),
`endif
    .halt(halt), .uart0_tap_valid(tap_v), .uart0_tap_byte(tap_b));

  // the AMOLED on the GFX engine's QSPI pins
  logic       q_sclk, q_cs_n, q_te;
  logic [3:0] q_d;
  int         p_frames, p_errors, p_cmds;
  co5300_model PANEL(.clk(clk), .sclk(q_sclk), .cs_n(q_cs_n), .d(q_d), .te(q_te),
                     .frames(p_frames), .errors(p_errors), .cmds(p_cmds));

  // +dump_every=N +dump_prefix=P: the panel's picture to P_NNNNN.dump every N
  // frames it receives (tools/panel_png.py makes them PNGs)
  int    dump_every = 0;
  string dump_prefix = "panel";
  initial begin
    void'($value$plusargs("dump_every=%d", dump_every));
    void'($value$plusargs("dump_prefix=%s", dump_prefix));
  end
  int last_dumped = 0;
  always @(posedge clk) if (dump_every > 0 && p_frames != last_dumped && p_frames % dump_every == 0) begin
    last_dumped = p_frames;
    PANEL.dump($sformatf("%s_%05d.dump", dump_prefix, p_frames));
  end

  string out = "";
`ifdef PASS_STR
  bit    seen = 1'b0;                       // PASS_STR has appeared on the console
  string pass_s = `PASS_STR;                // +pass=STR overrides it
  int    pk = 0;                            // characters of PASS_STR matched so far
  initial begin
    string ps;
    if ($value$plusargs("pass=%s", ps)) pass_s = ps;
  end
`endif
  always @(posedge clk) if (tap_v) begin
    $write("%c", tap_b);
    if (tap_b == 8'h0A) $fflush;
    out = {out, string'(tap_b)};
`ifdef PASS_STR
    if (tap_b == pass_s[pk]) pk = pk + 1;
    else pk = (tap_b == pass_s[0]) ? 1 : 0;
    if (pk == pass_s.len()) seen = 1'b1;
`endif
  end

  // UART0 input (+uart_in=FILE +uart_bit=N): once the console shows
  // "ready" (the boot loader's prompt), the file's bytes go out 8N1 at N
  // cycles a bit (16 x the divisor; default 16)
  logic u0_rxd = 1'b1;
  int   rx_fd = 0, rx_ub = 16, rx_c = 0, rx_bit = 0, rx_cnt = 0, rx_rk = 0;
  bit   rx_go = 1'b0;
  string rx_key = "ready";
  initial begin
    string uf;
    if ($value$plusargs("uart_in=%s", uf)) begin
      void'($value$plusargs("uart_bit=%d", rx_ub));
      rx_fd = $fopen(uf, "rb");
      if (rx_fd == 0) begin $display("uart_in: cannot open %s", uf); $finish; end
    end
  end
  always @(posedge clk) begin
    if (rx_fd != 0 && !rx_go && tap_v) begin    // watch the console for "ready"
      if (tap_b == rx_key[rx_rk]) rx_rk = rx_rk + 1;
      else rx_rk = (tap_b == rx_key[0]) ? 1 : 0;
      if (rx_rk == rx_key.len()) begin rx_go = 1'b1; rx_cnt = 2000; rx_bit = 10; end
    end else if (rx_go) begin
      if (rx_cnt > 0) rx_cnt = rx_cnt - 1;
      else if (rx_bit == 10) begin               // next byte: start bit
        rx_c = $fgetc(rx_fd);
        if (rx_c < 0) begin rx_go = 1'b0; $fclose(rx_fd); rx_fd = 0; end
        else begin u0_rxd = 1'b0; rx_bit = 0; rx_cnt = rx_ub - 1; end
      end else begin                             // data bits LSB first, then stop
        u0_rxd = (rx_bit < 8) ? rx_c[rx_bit] : 1'b1;
        rx_bit = rx_bit + 1;
        rx_cnt = rx_ub - 1;
      end
    end
  end

  // SPI mode 0, MSB first: sample MOSI on SCLK rising edges while CS is low
  logic       sclk_q = 1'b0;
  int         nbits = 0, nbytes = 0, sum = 0;
  logic [7:0] sh = 8'h0;
  always @(posedge clk) begin
    sclk_q <= lcd_sclk;
    if (lcd_sclk && !sclk_q && !lcd_cs_n) begin
      sh = {sh[6:0], lcd_mosi};
      nbits = nbits + 1;
      if (nbits == 8) begin nbits = 0; nbytes = nbytes + 1; sum = sum + int'(sh); end
    end
  end

  function automatic bit has(string s, string sub);
    for (int i = 0; i + sub.len() <= s.len(); i++)
      if (s.substr(i, i + sub.len() - 1) == sub) return 1'b1;
    return 1'b0;
  endfunction

  int cyc = 0;
`ifdef W1_SOC_V2
  // cycles the v2 core spends asleep in WFI
  longint slp = 0;
  always @(posedge clk) if (DUT.CPU.core_sleep) slp++;
  // -DW1_PROF with +prof=FILE [+prof_from=CYCLE]: each awake cycle from
  // CYCLE on is charged to the last instruction retired; FILE gets
  // "pc cycles" lines for tools/prof.py
`ifdef W1_PROF
  longint prof[int];
  longint prof_from = 0, prof_cyc = 0;
  logic [31:0] prof_pc = 32'h0;
  bit prof_scratch;
  initial begin
    void'($value$plusargs("prof_from=%d", prof_from));
    prof_scratch = $test$plusargs("prof_scratch") != 0;
  end
  always @(posedge clk) begin
    prof_cyc++;
    if (DUT.CPU.tr_valid) prof_pc = DUT.CPU.tr_pc;
    // +prof_scratch: only while software holds SYSCTL.SCRATCH at 1
    if (prof_cyc >= prof_from && !DUT.CPU.core_sleep &&
        (!prof_scratch || DUT.SYS.scratch == 32'd1)) begin
      if (prof.exists(int'(prof_pc)) != 0) prof[int'(prof_pc)]++;
      else prof[int'(prof_pc)] = 1;
    end
  end
  // +prof_fn=ADDR (hex, a function's entry) +prof_calls=FILE: the cycles
  // of each call charged to its call site (until the return lands on
  // site + 4; the core has no compressed instructions)
  longint calls[int];
  logic [31:0] fn_pc = 32'h0, site = 32'h0, last_pc = 32'h0;
  logic in_fn = 1'b0;
  initial void'($value$plusargs("prof_fn=%h", fn_pc));
  always @(posedge clk) begin
    if (fn_pc != 0 && prof_cyc >= prof_from && (!prof_scratch || DUT.SYS.scratch == 32'd1)) begin
      if (DUT.CPU.tr_valid && !in_fn && DUT.CPU.tr_pc == fn_pc) begin
        in_fn = 1'b1;
        site = last_pc;
      end else if (DUT.CPU.tr_valid && in_fn && DUT.CPU.tr_pc == site + 32'd4) in_fn = 1'b0;
      if (in_fn && !DUT.CPU.core_sleep) begin
        if (calls.exists(int'(site)) != 0) calls[int'(site)]++;
        else calls[int'(site)] = 1;
      end
    end
    if (DUT.CPU.tr_valid) last_pc = DUT.CPU.tr_pc;
  end
  final begin
    string pf;
    int fd;
    if ($value$plusargs("prof_calls=%s", pf)) begin
      fd = $fopen(pf, "w");
      foreach (calls[a]) $fwrite(fd, "%08x %0d\n", a, calls[a]);
      $fclose(fd);
    end
    if ($value$plusargs("prof=%s", pf)) begin
      fd = $fopen(pf, "w");
      foreach (prof[a]) $fwrite(fd, "%08x %0d\n", a, prof[a]);
      $fclose(fd);
    end
  end
`endif
`endif
  initial begin
`ifdef RAM_HEX
    RAMM.preload(`RAM_HEX, `RAM_WORDS);
`endif
    // or at run time: +ram=FILE +words=N (one binary for several programs)
    begin
      string rf;
      int    rw;
      if ($value$plusargs("ram=%s", rf) && $value$plusargs("words=%d", rw)) RAMM.preload(rf, rw);
    end
    repeat (8) @(posedge clk);
    rst = 1'b0;
`ifdef PASS_STR
    while (!seen && cyc < `MAX_CYCLES) begin @(posedge clk); cyc++; end
    repeat (20) @(posedge clk);
    $display("\n#SOC cycles=%0d sdram_errors=%0d refreshes=%0d", cyc, sd_errors, sd_refreshes);
`ifdef W1_SOC_V2
    $display("#SLEEP wfi_cycles=%0d of %0d (%0d per mille)", slp, cyc, slp * 1000 / (longint'(cyc) + 64'sd1));
`endif
    $display("#PANEL frames=%0d commands=%0d errors=%0d", p_frames, p_cmds, p_errors);
`ifdef GFX_DUMP
    PANEL.dump(`GFX_DUMP);
`endif
    begin
      string df;
      if ($value$plusargs("dump=%s", df)) PANEL.dump(df);
    end
    if (n_rd + n_pg + n_er > 0)
      $display("#NAND reads=%0d programs=%0d erases=%0d errors=%0d", n_rd, n_pg, n_er, n_errors);
`ifdef W1_ESP_LINK
    $display("#ESP hellos=%0d errors=%0d", e_hello, e_errors);
`endif
    if (seen && sd_errors == 0 && p_errors == 0 && n_errors == 0 && e_errors == 0) $display("TEST PASSED");
    else $display("TEST FAILED");
    $finish;
`endif
    while (!halt && cyc < `MAX_CYCLES) begin @(posedge clk); cyc++; end
    repeat (20) @(posedge clk);
    $display("#SOC cycles=%0d halt=%0d spi_bytes=%0d spi_sum=%0d sdram_errors=%0d refreshes=%0d",
             cyc, halt, nbytes, sum, sd_errors, sd_refreshes);
`ifdef W1_SOC_V2
    $display("#SLEEP wfi_cycles=%0d of %0d (%0d per mille)", slp, cyc, slp * 1000 / (longint'(cyc) + 64'sd1));
`endif
    $display("#PANEL frames=%0d commands=%0d errors=%0d", p_frames, p_cmds, p_errors);
    begin
      string df;
      if ($value$plusargs("dump=%s", df)) PANEL.dump(df);
    end
    if (n_rd + n_pg + n_er > 0)
      $display("#NAND reads=%0d programs=%0d erases=%0d errors=%0d", n_rd, n_pg, n_er, n_errors);
    if (halt && has(out, "PASS") && nbytes == 256 && sum == 32640 && sd_errors == 0 && p_errors == 0 &&
        n_errors == 0 && e_errors == 0)
      $display("TEST PASSED");
    else $display("TEST FAILED");
    $finish;
  end
endmodule
/* verilator lint_on BLKSEQ */
`default_nettype wire
