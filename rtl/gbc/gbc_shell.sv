// gbc_shell.sv — the W1 shell around Watch 1's Game Boy Color core (contract
// §13.3, §13.5; docs/watch1/GBC.md): the console bitstream's whole design but
// the pins and the PLL.
//
// Two clocks. The core runs on clk_g (about 33 MHz: it meets timing at 41-43
// MHz, not at the shell's 75), with an 8.39 MHz ce made by a phase
// accumulator, so the game runs at its exact speed whatever clk_g is (it must
// be at least 3 x 8.39 MHz). Everything else runs on clk, the 75 MHz the
// PSRAM, NAND and display blocks were built for:
//   * gbc_mcu, a small RV32I, with 16 KB of RAM holding the shell firmware
//     (fw/gbc_shell): the ESP32 link, the ROM loader, saves, the panel
//   * UART1 (the link), NAND_CTRL, DISP_QSPI (w1_fbq, with its 2x mode) and
//     the PSRAM controller, at their HOME image addresses
//   * GBC_CTRL at 0x1000_5000 (below)
//   * the PSRAM, shared by four masters in this priority: the cartridge
//     port, the frame writer, the display streamer, the controller
//
// PSRAM layout (offsets in the 64 MB):
//   0x000_0000  cartridge ROM (up to 8 MB)
//   0x080_0000  cartridge RAM (up to 128 KB)
//   0x090_0000  three 160 x 144 RGB565 frames, 0x1_0000 apart
//
// The cartridge port crosses clocks with a request toggle and an answer
// toggle; the core waits (cart_ready) until the byte is back. ROM reads keep
// the last word, so most opcode fetches answer without the PSRAM.
// Pixels cross in a 256-entry FIFO and the frame writer stores them in the
// frame the firmware chose (FB_WR) as the frame's first pixel goes out; the
// firmware points DISP_QSPI at the last finished frame, which it streams at
// 2x, timed from the panel's TE, so a frame is never shown half drawn.
//
// GBC_CTRL registers (32-bit):
//   0x00 CTRL      [0] RUN: the core out of reset, [1] CGB mode, [2] MBC1M
//   0x04 HEADER    [7:0] cartridge type (0147h), [15:8] ROM size, [23:16] RAM size
//   0x08 BUTTONS   [7:0] {Start, Select, B, A, Down, Up, Left, Right}, 1 = pressed
//   0x0C FRAMES    [15:0] frames written (RO), [17:16] the last one's buffer (RO)
//   0x10 FB_WR     [1:0] buffer for the next frame (taken at its first pixel)
//   0x14 MS        milliseconds since reset (RO)
//   0x18 RTC_IN_LO, 0x1C RTC_IN_HI  MBC3 clock to load: {dh, dl, h, m, s}
//   0x20 RTC_LOAD  write: load RTC_IN into the cartridge clock
//   0x24 SEC       write: one second passes for the cartridge clock
//   0x28 RTC_LO, 0x2C RTC_HI  the cartridge clock now (RO; read twice to be sure)
//   0x30 STATUS    [0] PSRAM ready, [2:1] PSRAM calibration, [3] simulation
`default_nettype none
module gbc_shell #(
  parameter int    CLK_HZ   = 75_000_000,
  parameter int    GB_HZ    = 33_333_333,    // clk_g
  parameter int    PS_INIT_US = 150,
  parameter        FW_HEX   = "build/gbc/fw/gbc_shell.hex",
  parameter bit    SIM      = 1'b0             // STATUS[3]: the firmware may cut its waits short
) (
  input  logic        clk, clk90, rst,
  input  logic        clk_g, rst_g,
  // the ESP32 link
  output logic        uart1_txd,
  input  logic        uart1_rxd,
  // SPI NAND (the top adds the tri-states)
  output logic        nand_sck, nand_cs_n, nand_ctl_oe,
  output logic [3:0]  nand_io_o, nand_io_oe,
  input  logic [3:0]  nand_io_i,
  // AMOLED
  output logic        q_sclk, q_cs_n,
  output logic [3:0]  q_d,
  input  logic        te,
  // PSRAM
  output logic        ps_ce_n, ps_ck,
  output logic [7:0]  ps_dq_o, ps_dq_oen,
  input  logic [7:0]  ps_dq_i,
  output logic        ps_dqs_o, ps_dqs_oen,
  input  logic        ps_dqs_i,
  // simulation: the firmware's CSR 3FFh writes
  output logic        tohost_we,
  output logic [31:0] tohost
);
  localparam logic [25:0] RAM_OFS = 26'h080_0000, FB_OFS = 26'h090_0000;

  // ======================================================================== core domain
  // ---- controls from the shell, brought over ----
  logic        run;                    // shell domain registers (below)
  logic        cgb_r, mbc1m_r;
  logic [7:0]  hdr_type, hdr_rom, hdr_ram, buttons_r;
  logic        sec_t, rtcl_t;          // toggles
  logic [47:0] rtc_in_r, rtc_out_g;
  logic [2:0]  run_g;
  logic [7:0]  btn_g1, btn_g;
  logic [2:0]  sec_g, rtcl_g;
  always_ff @(posedge clk_g) begin
    run_g  <= {run_g[1:0], run};
    btn_g1 <= buttons_r; btn_g <= btn_g1;
    sec_g  <= {sec_g[1:0], sec_t};
    rtcl_g <= {rtcl_g[1:0], rtcl_t};
  end
  wire core_rst = rst_g || !run_g[2];

  // ---- the 8.39 MHz enable ----
  logic [31:0] acc;
  logic        ce_g;
  always_ff @(posedge clk_g) begin
    if (core_rst) begin acc <= 32'd0; ce_g <= 1'b0; end
    else if (acc + 32'd8_388_608 >= 32'(GB_HZ)) begin acc <= acc + 32'd8_388_608 - 32'(GB_HZ); ce_g <= 1'b1; end
    else begin acc <= acc + 32'd8_388_608; ce_g <= 1'b0; end
  end

  // ---- the core ----
  logic        c_req, c_go, c_ram, c_we, c_ready;
  logic [22:0] c_off;
  logic [7:0]  c_wd, c_rd;
  logic        px_v, fstart, lcd_on;
  logic [7:0]  px_x, px_y;
  logic [14:0] px_rgb;
  logic        ser_v;
  logic [7:0]  ser_d;
  logic signed [15:0] aud_l, aud_r;
  gbc_core CORE(
    .clk(clk_g), .rst(core_rst), .ce(ce_g), .cgb(cgb_r), .cart_type(hdr_type),
    .rom_size(hdr_rom), .ram_size(hdr_ram), .mbc1m(mbc1m_r),
    .cart_req(c_req), .cart_go(c_go), .cart_ram(c_ram), .cart_off(c_off), .cart_we(c_we),
    .cart_wd(c_wd), .cart_rdata(c_rd), .cart_ready(c_ready),
    .sec_tick(sec_g[2] != sec_g[1]), .rtc_load(rtcl_g[2] != rtcl_g[1]), .rtc_in(rtc_in_r),
    .rtc_out(rtc_out_g), .buttons(btn_g),
    .px_valid(px_v), .px_x, .px_y, .px_rgb, .frame_start(fstart), .lcd_on,
    .aud_l, .aud_r, .ser_valid(ser_v), .ser_data(ser_d));

  // ---- the cartridge port, core side: a request toggle, an answer toggle ----
  logic        req_t, ack_t;            // req_t: core domain, ack_t: shell domain
  logic [1:0]  ack_g;
  logic        q_ram, q_we;
  logic [22:0] q_off;
  logic [7:0]  q_wd, ans;               // ans: shell domain, steady once ack_t has moved
  always_ff @(posedge clk_g) begin
    ack_g <= {ack_g[0], ack_t};
    if (core_rst) req_t <= ack_g[1];
    else if (c_go) begin
      req_t <= ~req_t; q_ram <= c_ram; q_we <= c_we; q_off <= c_off; q_wd <= c_wd;
    end
  end
  assign c_ready = ack_g[1] == req_t && !c_go;
  assign c_rd = ans;

  // ---- pixels into the FIFO ----
  logic [30:0] pf [256];
  logic [8:0]  pw_bin, pw_gray, pr_gray_g1, pr_gray_g;   // write pointer (core domain)
  logic [8:0]  pr_bin, pr_gray, pw_gray_s1, pw_gray_s;   // read pointer (shell domain)
  function automatic logic [8:0] g2b(input logic [8:0] g);
    for (int i = 8; i >= 0; i--) g2b[i] = (i == 8) ? g[8] : g2b[i + 1] ^ g[i];
  endfunction
  wire pf_full = pw_gray == {~pr_gray_g[8:7], pr_gray_g[6:0]};
  always_ff @(posedge clk_g) begin
    pr_gray_g1 <= pr_gray; pr_gray_g <= pr_gray_g1;
    if (rst_g) begin pw_bin <= 9'd0; pw_gray <= 9'd0; end
    else if (px_v && !pf_full) begin
      pf[pw_bin[7:0]] <= {px_y, px_x, px_rgb};
      pw_bin <= pw_bin + 9'd1;
      pw_gray <= (pw_bin + 9'd1) ^ ((pw_bin + 9'd1) >> 1);
    end
  end

  // ======================================================================== shell domain
  // ---- the controller and its RAM ----
  logic        m_cyc, m_stb, m_we, m_ack;
  logic [31:0] m_adr, m_dw, m_dr;
  logic [3:0]  m_sel;
  gbc_mcu MCU(.clk, .rst, .cyc(m_cyc), .stb(m_stb), .we(m_we), .adr(m_adr), .dat_w(m_dw),
              .sel(m_sel), .ack(m_ack), .dat_r(m_dr), .tohost_we, .tohost);

  logic [31:0] fwram [4096];
  initial if (FW_HEX != "") $readmemh(FW_HEX, fwram);

  // slaves on the controller's bus
  localparam int S_RAM = 0, S_UART = 1, S_CTRL = 2, S_NAND = 3, S_FBQ = 4, S_PS = 5, NS = 6;
  int dsel;
  always_comb begin
    if (m_adr[31:14] == 18'h0) dsel = S_RAM;
    else if (m_adr[31:12] == 20'h10001) dsel = S_UART;
    else if (m_adr[31:12] == 20'h10005) dsel = S_CTRL;
    else if (m_adr[31:12] == 20'h10003 || m_adr[31:12] == 20'h10008) dsel = S_NAND;
    else if (m_adr[31:12] == 20'h10007) dsel = S_FBQ;
    else if (m_adr[31:27] == 5'b10000) dsel = S_PS;
    else dsel = -1;
  end
  logic [NS-1:0] s_stb, s_ack;
  logic [31:0]   s_dr [NS];
  logic          ram_ack, ctrl_ack;
  logic [31:0]   ram_dr, ctrl_dr;
  assign s_ack[S_RAM] = ram_ack;   assign s_dr[S_RAM] = ram_dr;
  assign s_ack[S_CTRL] = ctrl_ack; assign s_dr[S_CTRL] = ctrl_dr;
  always_comb for (int i = 0; i < NS; i++) s_stb[i] = m_cyc && m_stb && dsel == i;
  logic bad_ack;
  always_ff @(posedge clk) bad_ack <= m_cyc && m_stb && dsel < 0 && !bad_ack;
  always_comb begin
    m_ack = bad_ack; m_dr = 32'h0;
    for (int i = 0; i < NS; i++) if (s_ack[i]) begin m_ack = 1'b1; m_dr = s_dr[i]; end
  end

  // firmware RAM
  always_ff @(posedge clk) begin
    ram_ack <= s_stb[S_RAM] && !ram_ack;
    if (s_stb[S_RAM] && m_we)
      for (int b = 0; b < 4; b++) if (m_sel[b]) fwram[m_adr[13:2]][8*b +: 8] <= m_dw[8*b +: 8];
    ram_dr <= fwram[m_adr[13:2]];
  end

  // (interrupts are not used: the firmware polls)
  logic uart_irq, uart_tap_v, nand_irq, fbq_irq;
  logic [7:0] uart_tap_b;
  // UART1: the link
  uart16550 UART1(.clk, .rst, .stb(s_stb[S_UART]), .we(m_we), .adr(m_adr), .sel(m_sel),
    .dat_w(m_dw), .ack(s_ack[S_UART]), .dat_r(s_dr[S_UART]), .txd(uart1_txd), .rxd(uart1_rxd),
    .irq(uart_irq), .tap_valid(uart_tap_v), .tap_byte(uart_tap_b));

  // NAND
  nand_ctrl #(.CLK_HZ(CLK_HZ)) NAND(.clk, .rst, .stb(s_stb[S_NAND]), .we(m_we), .adr(m_adr),
    .dat_w(m_dw), .sel(m_sel), .ack(s_ack[S_NAND]), .dat_r(s_dr[S_NAND]),
    .nand_sck, .nand_cs_n, .nand_ctl_oe, .nand_io_o, .nand_io_oe, .nand_io_i, .irq(nand_irq));

  // DISP_QSPI
  logic        d_cyc, d_stb, d_ack, d_err;
  logic [31:0] d_adr, d_dat;
  logic [2:0]  d_cti;
  w1_fbq FBQ(.clk, .rst, .stb(s_stb[S_FBQ]), .we(m_we), .adr(m_adr), .sel(m_sel), .dat_w(m_dw),
    .ack(s_ack[S_FBQ]), .dat_r(s_dr[S_FBQ]), .m_cyc(d_cyc), .m_stb(d_stb), .m_adr(d_adr),
    .m_cti(d_cti), .m_ack(d_ack), .m_err(d_err), .m_dat(d_dat), .q_sclk, .q_cs_n, .q_d, .te,
    .lw_v(1'b0), .lw_a(9'd0), .lw_d(32'd0), .ld_v(1'b0), .ld_y(8'd0), .irq(fbq_irq));

  // ---- the PSRAM and its four masters ----
  // 0: cartridge port, 1: frame writer, 2: DISP_QSPI, 3: controller
  logic [3:0]  a_cyc, a_stb, a_we, a_ack, a_err;
  logic [25:0] a_adr [4];
  logic [31:0] a_dw [4];
  logic [3:0]  a_sel [4];
  logic [2:0]  a_cti [4];
  logic [1:0]  own;
  logic        busy;
  logic        p_ack, p_err, p_ready;
  logic [1:0]  p_cal;
  logic [31:0] p_dr;
  always_ff @(posedge clk) begin
    if (rst) begin busy <= 1'b0; own <= 2'd0; end
    else if (!busy) begin
      if (a_cyc[0]) begin own <= 2'd0; busy <= 1'b1; end
      else if (a_cyc[1]) begin own <= 2'd1; busy <= 1'b1; end
      else if (a_cyc[2]) begin own <= 2'd2; busy <= 1'b1; end
      else if (a_cyc[3]) begin own <= 2'd3; busy <= 1'b1; end
    end else if (!a_cyc[own]) busy <= 1'b0;
  end
  psram_ctrl #(.CLK_HZ(CLK_HZ), .INIT_US(PS_INIT_US)) PS(
    .clk, .clk90, .rst, .stb(busy && a_stb[own]), .we(a_we[own]), .adr({6'd0, a_adr[own]}),
    .dat_w(a_dw[own]), .sel(a_sel[own]), .cti(a_cti[own]), .ack(p_ack), .err(p_err), .dat_r(p_dr),
    .ready(p_ready), .cal_ok(p_cal),
    .ps_ce_n, .ps_ck, .ps_dq_o, .ps_dq_oen, .ps_dq_i, .ps_dqs_o, .ps_dqs_oen, .ps_dqs_i);
  always_comb
    for (int i = 0; i < 4; i++) begin
      a_ack[i] = busy && own == 2'(i) && p_ack;
      a_err[i] = busy && own == 2'(i) && p_err;
    end

  // controller -> PSRAM
  assign a_cyc[3] = s_stb[S_PS]; assign a_stb[3] = s_stb[S_PS]; assign a_we[3] = m_we;
  assign a_adr[3] = m_adr[25:0]; assign a_dw[3] = m_dw; assign a_sel[3] = m_sel; assign a_cti[3] = 3'b000;
  assign s_ack[S_PS] = a_ack[3] || a_err[3];
  assign s_dr[S_PS] = p_dr;

  // DISP_QSPI -> PSRAM (its addresses are 0x8000_0000 + offset)
  assign a_cyc[2] = d_cyc; assign a_stb[2] = d_stb; assign a_we[2] = 1'b0;
  assign a_adr[2] = d_adr[25:0]; assign a_dw[2] = 32'h0; assign a_sel[2] = 4'hF; assign a_cti[2] = d_cti;
  assign d_ack = a_ack[2]; assign d_err = a_err[2]; assign d_dat = p_dr;

  // ---- the cartridge port, shell side ----
  logic [1:0]  req_s;
  logic        req_seen, cp_busy;
  logic [20:0] cache_w;                  // word address of the cached ROM word
  logic        cache_v;
  logic [31:0] cache_d;
  logic [1:0]  run_s;
  logic        cp_cyc, cp_we;
  logic [25:0] cp_adr;
  logic [3:0]  cp_sel;
  logic [31:0] cp_dw;
  assign a_cyc[0] = cp_cyc; assign a_stb[0] = cp_cyc; assign a_we[0] = cp_we;
  assign a_adr[0] = cp_adr; assign a_sel[0] = cp_sel; assign a_dw[0] = cp_dw;
  always_ff @(posedge clk) begin
    req_s <= {req_s[0], req_t};
    run_s <= {run_s[0], run};
    if (rst || !run_s[1]) begin
      req_seen <= req_s[1]; ack_t <= req_s[1]; cp_busy <= 1'b0; cache_v <= 1'b0;
      cp_cyc <= 1'b0;
    end else if (!cp_busy && req_s[1] != req_seen) begin
      // a new request; its fields have been steady since before the toggle
      logic [25:0] a;
      req_seen <= req_s[1];
      a = q_ram ? RAM_OFS + {9'd0, q_off[16:0]} : {3'd0, q_off};
      if (!q_we && !q_ram && cache_v && cache_w == q_off[22:2]) begin
        ans <= cache_d[{q_off[1:0], 3'b000} +: 8]; ack_t <= ~ack_t;
      end else begin
        cp_busy <= 1'b1; cp_cyc <= 1'b1; cp_we <= q_we;
        cp_adr <= {a[25:2], 2'b00}; cp_sel <= q_we ? 4'b0001 << a[1:0] : 4'hF;
        cp_dw <= {4{q_wd}};
      end
    end else if (cp_busy && (a_ack[0] || a_err[0])) begin
      cp_cyc <= 1'b0; cp_busy <= 1'b0;
      if (!q_we) begin
        ans <= p_dr[{q_off[1:0], 3'b000} +: 8];
        if (!q_ram) begin cache_v <= 1'b1; cache_w <= q_off[22:2]; cache_d <= p_dr; end
      end
      ack_t <= ~ack_t;
    end
  end
  assign a_cti[0] = 3'b000;

  // ---- the frame writer ----
  logic [30:0] pd;
  logic        pd_v, fw_busy;
  logic [1:0]  fb_wr, cur_buf, last_buf;
  logic [15:0] frames;
  logic        fw_cyc;
  logic [25:0] fw_adr;
  logic [3:0]  fw_sel;
  logic [31:0] fw_dw;
  assign a_cyc[1] = fw_cyc; assign a_stb[1] = fw_cyc;
  assign a_adr[1] = fw_adr; assign a_sel[1] = fw_sel; assign a_dw[1] = fw_dw;
  always_ff @(posedge clk) begin
    pw_gray_s1 <= pw_gray; pw_gray_s <= pw_gray_s1;
    if (rst) begin
      pr_bin <= 9'd0; pr_gray <= 9'd0; pd_v <= 1'b0; fw_busy <= 1'b0;
      fw_cyc <= 1'b0; cur_buf <= 2'd0; last_buf <= 2'd0; frames <= 16'd0;
    end else begin
      if (!pd_v && !fw_busy && pr_gray != pw_gray_s) begin
        pd <= pf[pr_bin[7:0]]; pd_v <= 1'b1;
        pr_bin <= pr_bin + 9'd1; pr_gray <= (pr_bin + 9'd1) ^ ((pr_bin + 9'd1) >> 1);
      end else if (pd_v && !fw_busy) begin
        // {y, x, rgb}: write the pixel as RGB565 into its frame
        logic [7:0] x, y; logic [1:0] b; logic [15:0] c; logic [25:0] a;
        y = pd[30:23]; x = pd[22:15];
        c = {pd[4:0], pd[9:5], pd[9], pd[14:10]};
        b = (x == 8'd0 && y == 8'd0) ? fb_wr : cur_buf;
        if (x == 8'd0 && y == 8'd0) cur_buf <= fb_wr;
        a = FB_OFS + {8'd0, b, 16'h0000} + {10'd0, 15'(({7'd0, y} << 7) + ({7'd0, y} << 5) + {7'd0, x}), 1'b0};
        pd_v <= 1'b0; fw_busy <= 1'b1;
        fw_cyc <= 1'b1; fw_adr <= {a[25:2], 2'b00};
        fw_sel <= x[0] ? 4'b1100 : 4'b0011; fw_dw <= {c, c};
        if (x == 8'd159 && y == 8'd143) begin frames <= frames + 16'd1; last_buf <= b; end
      end else if (fw_busy && (a_ack[1] || a_err[1])) begin
        fw_cyc <= 1'b0; fw_busy <= 1'b0;
      end
    end
  end
  assign a_we[1] = 1'b1; assign a_cti[1] = 3'b000;

  // ---- GBC_CTRL ----
  logic [31:0] ms, ms_div;
  logic [47:0] rtc_s1, rtc_s;
  always_ff @(posedge clk) begin
    rtc_s1 <= rtc_out_g; rtc_s <= rtc_s1;
    ctrl_ack <= s_stb[S_CTRL] && !ctrl_ack;
    if (rst) begin
      run <= 1'b0; cgb_r <= 1'b0; mbc1m_r <= 1'b0; hdr_type <= 8'h00; hdr_rom <= 8'h00;
      hdr_ram <= 8'h00; buttons_r <= 8'h00; fb_wr <= 2'd1; sec_t <= 1'b0; rtcl_t <= 1'b0;
      rtc_in_r <= 48'd0; ms <= 32'd0; ms_div <= 32'd0;
    end else begin
      if (ms_div == 32'(CLK_HZ / 1000 - 1)) begin ms_div <= 32'd0; ms <= ms + 32'd1; end
      else ms_div <= ms_div + 32'd1;
      if (s_stb[S_CTRL] && m_we && !ctrl_ack) case (m_adr[7:2])
        6'h00: begin run <= m_dw[0]; cgb_r <= m_dw[1]; mbc1m_r <= m_dw[2]; end
        6'h01: begin hdr_type <= m_dw[7:0]; hdr_rom <= m_dw[15:8]; hdr_ram <= m_dw[23:16]; end
        6'h02: buttons_r <= m_dw[7:0];
        6'h04: fb_wr <= m_dw[1:0];
        6'h06: rtc_in_r[31:0] <= m_dw;
        6'h07: rtc_in_r[47:32] <= m_dw[15:0];
        6'h08: rtcl_t <= ~rtcl_t;
        6'h09: sec_t <= ~sec_t;
        default: ;
      endcase
      case (m_adr[7:2])
        6'h00: ctrl_dr <= {29'd0, mbc1m_r, cgb_r, run};
        6'h01: ctrl_dr <= {8'd0, hdr_ram, hdr_rom, hdr_type};
        6'h02: ctrl_dr <= {24'd0, buttons_r};
        6'h03: ctrl_dr <= {14'd0, last_buf, frames};
        6'h04: ctrl_dr <= {30'd0, fb_wr};
        6'h05: ctrl_dr <= ms;
        6'h0A: ctrl_dr <= rtc_s[31:0];
        6'h0B: ctrl_dr <= {16'd0, rtc_s[47:32]};
        6'h0C: ctrl_dr <= {28'd0, SIM, p_cal, p_ready};
        default: ctrl_dr <= 32'h0;
      endcase
    end
  end
endmodule
`default_nettype wire
