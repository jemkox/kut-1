// w1_soc.sv — Watch 1 home-bitstream SoC (contract §2–§6): CPU (top_pipe,
// SOC build) + w1_bus + boot ROM, RAM, CLINT, PLIC, UART0/1, DISP_DMA, SYSCTL.
// RAM is the sandbox's 32 MB x16 SDRAM through sdram_ctrl (the board top adds
// the DQ tri-state buffers and the inverted SDRAM clock), or with
// -DW1_RAM_PSRAM the watch's 64 MB Octal DDR PSRAM through psram_ctrl, behind
// the same Wishbone port.
// The watch's SPI NAND is NAND_CTRL / NAND_BUF (nand_ctrl, HAS_NAND).
`default_nettype none
module w1_soc #(
  parameter logic [31:0] SYS_CLK_HZ = 32'd75_000_000,
  parameter int          TICK_DIV   = 75,            // sys_clk / 1 MHz for mtime
  /* verilator lint_off UNUSEDPARAM */
  parameter int          SDRAM_CL   = 2,             // SDRAM builds only
  /* verilator lint_on UNUSEDPARAM */
  parameter int          SDRAM_INIT_US = 200,       // power-up wait (simulation shortens it)
  parameter              ROM_HEX    = "",
  // DISP_DMA drives the sandbox's GC9A01 SPI panel (contract §5.3). The watch
  // display is GFX's (§5.7); a build without that panel leaves DISP_DMA out
  // (its window then answers ERR)
  parameter bit          HAS_DISP_DMA = 1'b1,
  // NAND_CTRL / NAND_BUF (contract §5.4): the watch's SPI NAND. The Primer
  // sandbox has none; a build without it answers ERR in both windows
  parameter bit          HAS_NAND     = 1'b1,
  // GFX tile and sprite engine (contract §5.7): in the GAME image; the HOME
  // image leaves it out (rev 1.15, D-23) and both windows answer ERR
  parameter bit          HAS_GFX      = 1'b1,
  // DISP_QSPI framebuffer streamer (w1_fbq): the HOME image's display; it
  // uses the GFX engine's bus master port, so only without HAS_GFX
  parameter bit          HAS_FBQ      = !HAS_GFX,
  // AGB2D (docs/watch1/AGB2D.md): the Gen 3 image's GBA-style 2D engine, in
  // GFX's place (slave 8, at 0x1100_0000) with VRAM in RAM at AGB_VRAM; its
  // lines go to DISP_QSPI's ring. Needs HAS_FBQ and no HAS_GFX
  parameter bit          HAS_AGB      = 1'b0,
  // UART0, the console: the Gen 3 image leaves it out (its window answers
  // ERR); its logs go over the link instead
  parameter bit          HAS_UART0    = 1'b1,
  // UART1, the ESP32 link: the Gen 3 image on the devkit (nothing on its
  // pins there) leaves it out to make room for UART0 (its window answers ERR)
  parameter bit          HAS_UART1    = 1'b1,
  parameter logic [31:0] AGB_VRAM     = 32'h8100_0000
) (
  input  logic        clk,
`ifdef W1_RAM_PSRAM
  input  logic        clk90,               // clk shifted by 90 degrees (PSRAM CK)
`endif
  input  logic        rst,
  output logic        uart0_txd,
  input  logic        uart0_rxd,
  output logic        uart1_txd,
  input  logic        uart1_rxd,
  output logic        lcd_sclk, lcd_mosi, lcd_cs_n, lcd_dc,
  // AMOLED (QSPI) from GFX, and the panel's tearing-effect output
  output logic        disp_sclk, disp_cs_n,
  output logic [3:0]  disp_d,
  input  logic        disp_te,
  output logic [5:0]  leds,
  // SPI NAND (the board top adds the tri-state buffers; all high-Z until
  // NAND_CTRL.CTRL.BUS_EN)
  output logic        nand_sck, nand_cs_n, nand_ctl_oe,
  output logic [3:0]  nand_io_o, nand_io_oe,
  input  logic [3:0]  nand_io_i,
`ifdef W1_RAM_PSRAM
  // the watch's x8 Octal DDR PSRAM (contract D-22)
  output logic        ps_ce_n, ps_ck,
  output logic [7:0]  ps_dq_o,
  output logic [7:0]  ps_dq_oen,           // to the IOBUFs' OEN (1 = high-Z)
  input  logic [7:0]  ps_dq_i,
  output logic        ps_dqs_o, ps_dqs_oen,
  input  logic        ps_dqs_i,
`else
  // SDRAM
  output logic        sd_cke, sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n,
  output logic [1:0]  sd_ba,
  output logic [12:0] sd_a,
  output logic [1:0]  sd_dqm,
  output logic [15:0] sd_dq_o,
  output logic        sd_dq_oe,
  input  logic [15:0] sd_dq_i,
`endif
  output logic        halt,                // test-halt CSR (simulation)
  // testbench taps
  output logic        uart0_tap_valid,
  output logic [7:0]  uart0_tap_byte
);
  // ---- reset: power-on/PLL reset or SYSCTL.SOFT_RESET ----
  logic soft_reset, srst;
  assign srst = rst || soft_reset;

  // ---- CPU ----
  logic        c_cyc, c_stb, c_we, c_ack, c_err;
  logic [31:0] c_adr, c_dat_w, c_dat_r;
  logic [3:0]  c_sel;
  logic [2:0]  c_cti;
  logic        mtip, msip, meip;
  /* verilator lint_off UNUSEDSIGNAL */
  logic [31:0] ex_pc, ex_insn, ex_wv, ex_sa, ex_sd, ex_ea, bp_b, bp_t, bp_m;
  logic [4:0]  ex_rd;
  logic [3:0]  ex_sbe;
  logic        ex_wben, ex_st, rv_valid;
  /* verilator lint_on UNUSEDSIGNAL */
  top_pipe CPU(.clk(clk), .reset(srst), .lwe(1'b0), .lwa(32'h0), .lwd(32'h0),
               .wb_cyc(c_cyc), .wb_stb(c_stb), .wb_we(c_we), .wb_adr(c_adr), .wb_dat_o(c_dat_w),
               .wb_sel(c_sel), .wb_cti(c_cti), .wb_ack(c_ack), .wb_err(c_err), .wb_dat_i(c_dat_r),
               .ext_mtip(mtip), .ext_msip(msip), .ext_meip(meip),
               .halt(halt), .ex_pc(ex_pc), .ex_insn(ex_insn), .ex_wben(ex_wben), .ex_rd(ex_rd),
               .ex_wv(ex_wv), .ex_st(ex_st), .ex_sa(ex_sa), .ex_sd(ex_sd), .ex_ea(ex_ea),
               .ex_sbe(ex_sbe), .rv_valid(rv_valid),
               .bp_branches(bp_b), .bp_taken_preds(bp_t), .bp_mispreds(bp_m));

  // ---- display DMA and GFX VRAM DMA share bus master M1 (both read only) ----
  logic        d_cyc, d_stb, d_we, d_ack, d_err;
  logic [31:0] d_adr, d_dat_r;
  logic [3:0]  d_sel;
  logic [2:0]  d_cti;
  logic        p_cyc, p_stb;                  // DISP_DMA
  /* verilator lint_off UNUSEDSIGNAL */
  logic        p_ack, p_err;                  // (unused without DISP_DMA)
  /* verilator lint_on UNUSEDSIGNAL */
  logic [31:0] p_adr;
  logic [2:0]  p_cti;
  logic        g_cyc, g_stb, g_ack, g_err;    // GFX
  logic [31:0] g_adr;
  logic [2:0]  g_cti;
  /* verilator lint_off UNUSEDSIGNAL */
  logic [1:0]  d_bte;
  logic [3:0]  p_sel;
  logic        p_we;
  logic [31:0] d_dat_unused;
  logic        lcd_rst_n, lcd_bl_en;            // not connected (contract §5.3)
  /* verilator lint_on UNUSEDSIGNAL */
  logic        dma_irq, gfx_irq, fbq_irq;
  // with AGB2D, DISP_QSPI reads through master 0 (DISP_DMA's: the watch has
  // no GC9A01) and AGB2D through master 1
  logic        q_cyc, q_stb;                  // DISP_QSPI's own reads
  logic [31:0] q_adr;
  logic [2:0]  q_cti;
  logic        a0_cyc, a0_stb, a0_ack, a0_err;
  logic [31:0] a0_adr;
  logic [2:0]  a0_cti;
  assign a0_cyc = HAS_AGB ? q_cyc : p_cyc;
  assign a0_stb = HAS_AGB ? q_stb : p_stb;
  assign a0_adr = HAS_AGB ? q_adr : p_adr;
  assign a0_cti = HAS_AGB ? q_cti : p_cti;
  assign p_ack = HAS_AGB ? 1'b0 : a0_ack;
  assign p_err = HAS_AGB ? 1'b0 : a0_err;
  wb_arb2 MARB(.clk(clk), .reset(srst),
    .m0_cyc(a0_cyc), .m0_stb(a0_stb), .m0_adr(a0_adr), .m0_cti(a0_cti), .m0_ack(a0_ack), .m0_err(a0_err),
    .m1_cyc(g_cyc), .m1_stb(g_stb), .m1_we(1'b0), .m1_adr(g_adr), .m1_dat(32'h0), .m1_sel(4'hF),
    .m1_cti(g_cti), .m1_ack(g_ack), .m1_err(g_err),
    .s_cyc(d_cyc), .s_stb(d_stb), .s_we(d_we), .s_adr(d_adr), .s_dat(d_dat_unused),
    .s_sel(d_sel), .s_cti(d_cti), .s_ack(d_ack), .s_err(d_err));

  // ---- interconnect ----
  localparam int NS = 11;
  logic [31:0] s_adr, s_dat_w;
  logic        s_we;
  logic [3:0]  s_sel;
  logic [2:0]  s_cti;
  logic [NS-1:0] s_stb, s_ack, s_err;
  logic [NS-1:0][31:0] s_dat_r;
  logic        bus_timeout;
`ifdef W1_RAM_PSRAM
  w1_bus #(.RAM_BYTES(32'h0400_0000), .NS(NS)) BUS(.clk(clk), .rst(srst),
`else
  w1_bus #(.RAM_BYTES(32'h0200_0000), .NS(NS)) BUS(.clk(clk), .rst(srst),
`endif
    .m0_cyc(c_cyc), .m0_stb(c_stb), .m0_we(c_we), .m0_adr(c_adr), .m0_dat(c_dat_w),
    .m0_sel(c_sel), .m0_cti(c_cti), .m0_ack(c_ack), .m0_err(c_err), .m0_dat_r(c_dat_r),
    .m1_cyc(d_cyc), .m1_stb(d_stb), .m1_we(d_we), .m1_adr(d_adr), .m1_dat(32'h0),
    .m1_sel(d_sel), .m1_cti(d_cti), .m1_ack(d_ack), .m1_err(d_err), .m1_dat_r(d_dat_r),
    .s_adr(s_adr), .s_dat_w(s_dat_w), .s_we(s_we), .s_sel(s_sel), .s_cti(s_cti),
    .s_stb(s_stb), .s_ack(s_ack), .s_err(s_err), .s_dat_r(s_dat_r), .timeout(bus_timeout));

  // slave 0: boot ROM (12 KB populated in the 16 KB window; the bus returns
  // ERR above it)
  wb_mem #(.WORDS(3072), .READONLY(1'b1), .LAT(1), .INIT_HEX(ROM_HEX)) ROM(
    .clk(clk), .rst(srst), .stb(s_stb[0]), .we(s_we), .adr(s_adr), .dat_w(s_dat_w),
    .sel(s_sel), .cti(s_cti), .ack(s_ack[0]), .err(s_err[0]), .dat_r(s_dat_r[0]));
  // slave 1: RAM. Only a power-on reset restarts its power-up sequence; a
  // soft reset leaves RAM contents (and the SDRAM's refresh) running.
  logic ram_ready;
  logic [1:0] ram_cal;
`ifdef W1_RAM_PSRAM
  // 64 MB PSRAM (-DW1_RAM_PSRAM); addresses above it answer ERR
  psram_ctrl #(.CLK_HZ(int'(SYS_CLK_HZ)), .INIT_US(SDRAM_INIT_US)) RAM(
    .clk(clk), .clk90(clk90), .rst(rst), .stb(s_stb[1]), .we(s_we), .adr(s_adr), .dat_w(s_dat_w),
    .sel(s_sel), .cti(s_cti), .ack(s_ack[1]), .err(s_err[1]), .dat_r(s_dat_r[1]),
    .ready(ram_ready), .cal_ok(ram_cal),
    .ps_ce_n(ps_ce_n), .ps_ck(ps_ck), .ps_dq_o(ps_dq_o), .ps_dq_oen(ps_dq_oen), .ps_dq_i(ps_dq_i),
    .ps_dqs_o(ps_dqs_o), .ps_dqs_oen(ps_dqs_oen), .ps_dqs_i(ps_dqs_i));
`else
  assign ram_cal = 2'b00;
  // 32 MB SDRAM
  sdram_ctrl #(.CLK_HZ(int'(SYS_CLK_HZ)), .CL(SDRAM_CL), .INIT_US(SDRAM_INIT_US)) RAM(
    .clk(clk), .rst(rst), .stb(s_stb[1]), .we(s_we), .adr(s_adr), .dat_w(s_dat_w),
    .sel(s_sel), .cti(s_cti), .ack(s_ack[1]), .dat_r(s_dat_r[1]), .ready(ram_ready),
    .sd_cke(sd_cke), .sd_cs_n(sd_cs_n), .sd_ras_n(sd_ras_n), .sd_cas_n(sd_cas_n),
    .sd_we_n(sd_we_n), .sd_ba(sd_ba), .sd_a(sd_a), .sd_dqm(sd_dqm),
    .sd_dq_o(sd_dq_o), .sd_dq_oe(sd_dq_oe), .sd_dq_i(sd_dq_i));
  assign s_err[1] = 1'b0;
`endif
  // slave 2: CLINT
  clint_wb #(.TICK_DIV(TICK_DIV)) CLINT(.clk(clk), .rst(srst), .stb(s_stb[2]), .we(s_we),
    .adr(s_adr), .sel(s_sel), .dat_w(s_dat_w), .ack(s_ack[2]), .dat_r(s_dat_r[2]),
    .mtip(mtip), .msip(msip));
  assign s_err[2] = 1'b0;
  // slave 3: PLIC
  logic uart0_irq, uart1_irq, nand_irq;
  plic #(.NSRC(7)) PLIC(.clk(clk), .rst(srst), .stb(s_stb[3]), .we(s_we), .adr(s_adr),
    .sel(s_sel), .dat_w(s_dat_w), .ack(s_ack[3]), .dat_r(s_dat_r[3]),
    .src({1'b0, fbq_irq, gfx_irq, nand_irq, dma_irq, uart1_irq, uart0_irq}), .meip(meip));
  assign s_err[3] = 1'b0;
  // slaves 4, 5: UART0 (console), UART1 (ESP32 link)
  if (HAS_UART0) begin : g_uart0
    uart16550 UART0(.clk(clk), .rst(srst), .stb(s_stb[4]), .we(s_we), .adr(s_adr), .sel(s_sel),
      .dat_w(s_dat_w), .ack(s_ack[4]), .dat_r(s_dat_r[4]), .txd(uart0_txd), .rxd(uart0_rxd),
      .irq(uart0_irq), .tap_valid(uart0_tap_valid), .tap_byte(uart0_tap_byte));
    assign s_err[4] = 1'b0;
  end else begin : g_no_uart0
    logic e4;
    always_ff @(posedge clk) e4 <= s_stb[4] && !e4;
    assign s_err[4] = e4; assign s_ack[4] = 1'b0; assign s_dat_r[4] = 32'h0;
    assign uart0_txd = 1'b1; assign uart0_irq = 1'b0;
    assign uart0_tap_valid = 1'b0; assign uart0_tap_byte = 8'h0;
    /* verilator lint_off UNUSEDSIGNAL */
    logic unused_rxd;
    assign unused_rxd = uart0_rxd;
    /* verilator lint_on UNUSEDSIGNAL */
  end
  if (HAS_UART1) begin : g_uart1
    /* verilator lint_off PINCONNECTEMPTY */
    uart16550 UART1(.clk(clk), .rst(srst), .stb(s_stb[5]), .we(s_we), .adr(s_adr), .sel(s_sel),
      .dat_w(s_dat_w), .ack(s_ack[5]), .dat_r(s_dat_r[5]), .txd(uart1_txd), .rxd(uart1_rxd),
      .irq(uart1_irq), .tap_valid(), .tap_byte());
    /* verilator lint_on PINCONNECTEMPTY */
    assign s_err[5] = 1'b0;
  end else begin : g_no_uart1
    logic e5;
    always_ff @(posedge clk) e5 <= s_stb[5] && !e5;
    assign s_err[5] = e5; assign s_ack[5] = 1'b0; assign s_dat_r[5] = 32'h0;
    assign uart1_txd = 1'b1; assign uart1_irq = 1'b0;
    /* verilator lint_off UNUSEDSIGNAL */
    logic unused_rxd1;
    assign unused_rxd1 = uart1_rxd;
    /* verilator lint_on UNUSEDSIGNAL */
  end
  // slave 6: DISP_DMA registers (or, without it, ERR)
  if (HAS_DISP_DMA) begin : g_disp_dma
    disp_dma DMA(.clk(clk), .rst(srst),
      .s_adr(s_adr[7:0]), .s_sel(s_sel), .s_dat_i(s_dat_w), .s_dat_o(s_dat_r[6]), .s_we(s_we),
      .s_cyc(s_stb[6]), .s_stb(s_stb[6]), .s_ack(s_ack[6]),
      .m_adr(p_adr), .m_dat_i(d_dat_r), .m_sel(p_sel), .m_we(p_we), .m_cyc(p_cyc), .m_stb(p_stb),
      .m_cti(p_cti), .m_bte(d_bte), .m_ack(p_ack), .m_err(p_err),
      .lcd_sclk(lcd_sclk), .lcd_mosi(lcd_mosi), .lcd_cs_n(lcd_cs_n), .lcd_dc(lcd_dc),
      .lcd_rst_n(lcd_rst_n), .lcd_bl_en(lcd_bl_en), .irq(dma_irq));
    assign s_err[6] = 1'b0;
  end else begin : g_no_disp_dma
    logic e6;
    always_ff @(posedge clk) e6 <= s_stb[6] && !e6;
    assign s_err[6] = e6; assign s_ack[6] = 1'b0; assign s_dat_r[6] = 32'h0;
    assign p_cyc = 1'b0; assign p_stb = 1'b0; assign p_adr = 32'h0; assign p_cti = 3'b000;
    assign p_sel = 4'h0; assign p_we = 1'b0; assign d_bte = 2'b00; assign dma_irq = 1'b0;
    assign lcd_sclk = 1'b0; assign lcd_mosi = 1'b0; assign lcd_cs_n = 1'b1; assign lcd_dc = 1'b0;
    assign lcd_rst_n = 1'b1; assign lcd_bl_en = 1'b0;
  end
  // slave 7: SYSCTL (reset only by power-on: SCRATCH survives soft reset)
  sysctl #(.SYS_CLK_HZ(SYS_CLK_HZ)) SYS(.clk(clk), .rst(rst), .stb(s_stb[7]), .we(s_we),
    .adr(s_adr), .sel(s_sel), .dat_w(s_dat_w), .ack(s_ack[7]), .dat_r(s_dat_r[7]),
    .bus_timeout(bus_timeout), .ram_ready(ram_ready), .ram_cal(ram_cal),
    .soft_reset(soft_reset), .leds(leds));
  assign s_err[7] = 1'b0;
  // the line ring from AGB2D to DISP_QSPI
  logic        lw_v, ld_v;
  logic [8:0]  lw_a;
  logic [31:0] lw_d;
  logic [7:0]  ld_y;
  // slave 8: GFX (registers and GFX_VRAM), master: its VRAM DMA; or AGB2D
  // (its window at 0x1100_0000, in GFX_VRAM's place), master: its VRAM reads
  if (HAS_AGB) begin : g_agb
    /* verilator lint_off PINCONNECTEMPTY */
    // the GBA's line timing at this clock: 228 lines at 59.73 Hz (5 507
    // cycles at 75 MHz, 4 700 at 64), HBlank at the same 82 % of the line
    localparam int AGB_LINE = int'(SYS_CLK_HZ / 32'd13618);
    agb2d #(.VRAM_BASE(AGB_VRAM), .LINE_CYC(AGB_LINE), .HBL_CYC(AGB_LINE * 4500 / 5507))
      AGB(.clk(clk), .rst(srst), .stb(s_stb[8]), .we(s_we),
      .adr(s_adr[13:0]), .sel(s_sel), .dat_w(s_dat_w), .ack(s_ack[8]), .dat_r(s_dat_r[8]),
      .m_cyc(g_cyc), .m_stb(g_stb), .m_adr(g_adr), .m_cti(g_cti), .m_ack(g_ack), .m_dat(d_dat_r),
      // every write the RAM takes, for the VRAM cache
      .sn_v(s_stb[1] && s_we && s_ack[1]), .sn_adr(s_adr),
      .px_v(), .px_x(), .px_y(), .px_c(),
      .lw_v(lw_v), .lw_a(lw_a), .lw_d(lw_d), .ld_v(ld_v), .ld_y(ld_y), .irq(gfx_irq));
    /* verilator lint_on PINCONNECTEMPTY */
    assign s_err[8] = 1'b0;
    /* verilator lint_off UNUSEDSIGNAL */
    logic unused_agb;
    assign unused_agb = g_err;
    /* verilator lint_on UNUSEDSIGNAL */
  end else if (HAS_GFX) begin : g_gfx
    w1_gfx GFX(.clk(clk), .rst(srst), .stb(s_stb[8]), .we(s_we), .adr(s_adr), .sel(s_sel),
      .dat_w(s_dat_w), .ack(s_ack[8]), .err(s_err[8]), .dat_r(s_dat_r[8]),
      .m_cyc(g_cyc), .m_stb(g_stb), .m_adr(g_adr), .m_cti(g_cti), .m_ack(g_ack), .m_err(g_err),
      .m_dat(d_dat_r), .q_sclk(disp_sclk), .q_cs_n(disp_cs_n), .q_d(disp_d), .te(disp_te),
      .irq(gfx_irq));
  end else begin : g_no_gfx
    logic e8;
    always_ff @(posedge clk) e8 <= s_stb[8] && !e8;
    assign s_err[8] = e8; assign s_ack[8] = 1'b0; assign s_dat_r[8] = 32'h0;
    assign gfx_irq = 1'b0;
  end
  if (!HAS_AGB) begin : g_no_ring
    assign lw_v = 1'b0; assign lw_a = 9'd0; assign lw_d = 32'd0; assign ld_v = 1'b0; assign ld_y = 8'd0;
  end
  if (!(HAS_FBQ && !HAS_GFX)) begin : g_no_ring_reader   // no DISP_QSPI to take the line ring
    /* verilator lint_off UNUSEDSIGNAL */
    logic unused_ring;
    assign unused_ring = ^{lw_v, ld_v, lw_a, lw_d, ld_y};
    /* verilator lint_on UNUSEDSIGNAL */
  end
  // slave 10: DISP_QSPI, the framebuffer streamer, on the same master port
  // and display pins (HOME image)
  if (HAS_FBQ && !HAS_GFX) begin : g_fbq
    logic        f_cyc, f_stb, f_ack, f_err;
    logic [31:0] f_adr;
    logic [2:0]  f_cti;
    w1_fbq #(.RAM_SRC(!HAS_AGB)) FBQ(.clk(clk), .rst(srst), .stb(s_stb[10]), .we(s_we), .adr(s_adr), .sel(s_sel),
      .dat_w(s_dat_w), .ack(s_ack[10]), .dat_r(s_dat_r[10]),
      .m_cyc(f_cyc), .m_stb(f_stb), .m_adr(f_adr), .m_cti(f_cti), .m_ack(f_ack), .m_err(f_err),
      .m_dat(d_dat_r), .q_sclk(disp_sclk), .q_cs_n(disp_cs_n), .q_d(disp_d), .te(disp_te),
      .lw_v(lw_v), .lw_a(lw_a), .lw_d(lw_d), .ld_v(ld_v), .ld_y(ld_y), .irq(fbq_irq));
    if (HAS_AGB) begin : g_fbq_m0
      assign q_cyc = f_cyc; assign q_stb = f_stb; assign q_adr = f_adr; assign q_cti = f_cti;
      assign f_ack = a0_ack; assign f_err = a0_err;
    end else begin : g_fbq_m1
      assign g_cyc = f_cyc; assign g_stb = f_stb; assign g_adr = f_adr; assign g_cti = f_cti;
      assign f_ack = g_ack; assign f_err = g_err;
      assign q_cyc = 1'b0; assign q_stb = 1'b0; assign q_adr = 32'h0; assign q_cti = 3'b000;
    end
    assign s_err[10] = 1'b0;
  end else begin : g_no_fbq
    logic e10;
    always_ff @(posedge clk) e10 <= s_stb[10] && !e10;
    assign s_err[10] = e10; assign s_ack[10] = 1'b0; assign s_dat_r[10] = 32'h0;
    assign fbq_irq = 1'b0;
    assign q_cyc = 1'b0; assign q_stb = 1'b0; assign q_adr = 32'h0; assign q_cti = 3'b000;
    if (!HAS_GFX) begin : g_no_display
      assign g_cyc = 1'b0; assign g_stb = 1'b0; assign g_adr = 32'h0; assign g_cti = 3'b000;
      assign disp_sclk = 1'b0; assign disp_cs_n = 1'b1; assign disp_d = 4'h0;
      /* verilator lint_off UNUSEDSIGNAL */
      logic unused_disp;
      assign unused_disp = disp_te ^ g_ack ^ g_err;
      /* verilator lint_on UNUSEDSIGNAL */
    end
  end
  // slave 9: NAND_CTRL and NAND_BUF
  if (HAS_NAND) begin : g_nand
    nand_ctrl #(.CLK_HZ(int'(SYS_CLK_HZ))) NAND(.clk(clk), .rst(srst), .stb(s_stb[9]), .we(s_we),
      .adr(s_adr), .dat_w(s_dat_w), .sel(s_sel), .ack(s_ack[9]), .dat_r(s_dat_r[9]),
      .irq(nand_irq), .nand_sck(nand_sck), .nand_cs_n(nand_cs_n), .nand_ctl_oe(nand_ctl_oe),
      .nand_io_o(nand_io_o), .nand_io_oe(nand_io_oe), .nand_io_i(nand_io_i));
    assign s_err[9] = 1'b0;
  end else begin : g_no_nand
    logic e9;
    always_ff @(posedge clk) e9 <= s_stb[9] && !e9;
    assign s_err[9] = e9; assign s_ack[9] = 1'b0; assign s_dat_r[9] = 32'h0;
    assign nand_irq = 1'b0;
    assign nand_sck = 1'b0; assign nand_cs_n = 1'b1; assign nand_ctl_oe = 1'b0;
    assign nand_io_o = 4'b0; assign nand_io_oe = 4'b0;
    /* verilator lint_off UNUSEDSIGNAL */
    logic unused_nand;
    assign unused_nand = ^nand_io_i;
    /* verilator lint_on UNUSEDSIGNAL */
  end
endmodule
`default_nettype wire
