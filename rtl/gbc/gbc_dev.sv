// gbc_dev.sv — Watch 1's Game Boy Color core on the Tang Primer 25K devkit,
// played from a PC over the Dock's USB-C serial port (docs/watch1/GBC.md,
// "On the devkit"). The devkit has no NAND, no AMOLED and no ESP32, so the
// PC does their jobs: it loads the ROM and the save, sends the buttons and
// shows the picture (tools/gbc_dev.py). No controller and no firmware: the
// serial protocol below is all hardware.
//
// One clock (36 MHz on the board: the core meets 41 MHz, and 36 MHz is an
// exact multiple of 2, 3, 4 and 6 Mbaud), 8.39 MHz ce from a phase
// accumulator as in gbc_shell. The SDRAM module on the Dock holds what the
// watch keeps in its PSRAM, at the same offsets:
//   0x000_0000  cartridge ROM (up to 8 MB)
//   0x080_0000  cartridge RAM (up to 128 KB)
//   0x090_0000  three 160 x 144 frames, 0x1_0000 apart, the core's 15-bit
//               colour {B, G, R} in 16 bits (bit 15 = 0)
// shared by four masters in this priority: the cartridge port, the frame
// writer, the frame streamer, the PC.
//
// The picture. The frame writer stores two pixels per SDRAM word in the
// buffer that is neither the last finished frame nor the one being sent.
// The streamer takes the last finished frame and goes through it a line at a
// time: it reads the line, and sends it only when its CRC differs from what
// the line had when it was last sent (plus one line per pass whatever its
// CRC, so a lost packet heals). A still screen costs nothing; the serial
// port's speed sets the frame rate of a moving one.
//
// Serial packets, both ways: 'W' '1' (no CRC), then the body, then CRC-16
// (CCITT-FALSE, the link's: common/w1link) of the body, low byte first.
// PC -> FPGA body: cmd, len (2), payload[len]
//   'w' addr (4), data   write bytes to SDRAM          -> 'A'
//   'r' addr (4), n (2)  read n bytes (n <= 65535)      -> 'D'
//   'c' ctrl, type, rom size, ram size: ctrl [0] RUN (the core out of
//       reset), [1] CGB mode, [2] MBC1M; the rest as in the ROM header -> 'A'
//   'b' buttons {Start, Select, B, A, Down, Up, Left, Right}, 1 = pressed
//   't' MBC3 clock to load: s, m, h, dl, dh+flags, 0          -> 'A'
//   'z' send every line again; with y0, y1 (2 bytes) only lines y0..y1
//       (the PC asks for the lines around a packet it lost)
//   's' status                                           -> 'S'
// Commands whose CRC fails are answered 'A' with status 1 (and for 'w' the
// bytes have already been written: send the chunk again). A command cut
// short is dropped after 10 ms of silence.
// FPGA -> PC body:
//   'A' status (0 ok, 1 CRC, 2 unknown), cmd
//   'D' data[n]
//   'S' flags ([0] SDRAM ready, [1] RUN), frames (2), clock (6: s, m, h, dl, dh, 0)
//   'L' y, then pixels: each a 16-bit little-endian word; bit 15 set means a
//       count byte follows and the pixel repeats count + 1 times (2..256)
//   'F' frames (2): the lines sent since the last 'F' complete a frame
`default_nettype none
module gbc_dev #(
  parameter int CLK_HZ     = 36_000_000,
  parameter int BAUD_DIV   = 18,              // clocks per bit: 2 Mbaud at 36 MHz
  parameter int SD_INIT_US = 200,
  parameter int SD_RD_EXTRA = 0                // sdram_ctrl's capture delay, tuned on the board
) (
  input  logic        clk, rst,
  output logic        txd,
  input  logic        rxd,
  output logic        led,
  // SDRAM (the top adds the tri-state DQ buffer and the clock)
  output logic        sd_cs_n, sd_ras_n, sd_cas_n, sd_we_n,
  output logic [1:0]  sd_ba,
  output logic [12:0] sd_a,
  output logic [1:0]  sd_dqm,
  output logic [15:0] sd_dq_o,
  output logic        sd_dq_oe,
  input  logic [15:0] sd_dq_i
);
  localparam logic [24:0] RAM_OFS = 25'h080_0000, FB_OFS = 25'h090_0000;

  function automatic logic [15:0] crc8(input logic [15:0] c0, input logic [7:0] b);
    logic [15:0] c;
    c = c0 ^ {b, 8'h00};
    for (int k = 0; k < 8; k++) c = c[15] ? (c << 1) ^ 16'h1021 : c << 1;
    crc8 = c;
  endfunction

  // ---- controls (set by the command parser) ----
  logic        run, cgb_r, mbc1m_r, rtc_ld;
  logic [7:0]  hdr_type, hdr_rom, hdr_ram, buttons_r;
  logic [47:0] rtc_in_r, rtc_out;
  // the core leaves reset a few cycles after RUN, so it sees the mode and
  // header set by the same command while still in reset (what it takes
  // from CGB mode, such as the object priority, is set there)
  logic [2:0] run_q;
  always_ff @(posedge clk) run_q <= rst ? 3'd0 : {run_q[1:0], run};
  wire core_rst = rst || !run_q[2];

  // ---- the 8.39 MHz enable and the cartridge clock's seconds ----
  logic [31:0] acc, sec_div;
  logic        ce, sec;
  always_ff @(posedge clk) begin
    if (core_rst) begin acc <= 32'd0; ce <= 1'b0; sec_div <= 32'd0; sec <= 1'b0; end
    else begin
      if (acc + 32'd8_388_608 >= 32'(CLK_HZ)) begin acc <= acc + 32'd8_388_608 - 32'(CLK_HZ); ce <= 1'b1; end
      else begin acc <= acc + 32'd8_388_608; ce <= 1'b0; end
      sec <= sec_div == 32'(CLK_HZ - 1);
      sec_div <= sec_div == 32'(CLK_HZ - 1) ? 32'd0 : sec_div + 32'd1;
    end
  end

  // ---- the core ----
  logic        c_req, c_go, c_ram, c_we, c_ready;
  logic [22:0] c_off;
  logic [7:0]  c_wd;
  logic        px_v;
  logic [7:0]  px_x, px_y;
  logic [14:0] px_rgb;
  /* verilator lint_off UNUSEDSIGNAL */
  logic        fstart, lcd_on, ser_v;
  logic [7:0]  ser_d;
  logic signed [15:0] aud_l, aud_r;
  /* verilator lint_on UNUSEDSIGNAL */
  logic [7:0]  ans;
  gbc_core CORE(
    .clk, .rst(core_rst), .ce, .cgb(cgb_r), .cart_type(hdr_type),
    .rom_size(hdr_rom), .ram_size(hdr_ram), .mbc1m(mbc1m_r),
    .cart_req(c_req), .cart_go(c_go), .cart_ram(c_ram), .cart_off(c_off), .cart_we(c_we),
    .cart_wd(c_wd), .cart_rdata(ans), .cart_ready(c_ready),
    .sec_tick(sec), .rtc_load(rtc_ld), .rtc_in(rtc_in_r), .rtc_out,
    .buttons(buttons_r),
    .px_valid(px_v), .px_x, .px_y, .px_rgb, .frame_start(fstart), .lcd_on,
    .aud_l, .aud_r, .ser_valid(ser_v), .ser_data(ser_d));

  // ---- the SDRAM and its four masters ----
  // 0: cartridge port, 1: frame writer, 2: streamer, 3: the PC
  logic [3:0]  a_cyc, a_we, a_ack;
  logic [24:0] a_adr [4];
  logic [31:0] a_dw [4];
  logic [3:0]  a_sel [4];
  logic        cp_we, h_we;
  logic [24:0] cp_adr, fw_adr, sr_adr, h_adr;
  logic [31:0] cp_dw, fw_dw, h_dw;
  logic [3:0]  cp_sel, fw_sel, h_sel;
  assign a_we  = {h_we, 1'b0, 1'b1, cp_we};
  assign a_adr = '{cp_adr, fw_adr, sr_adr, h_adr};
  assign a_dw  = '{cp_dw, fw_dw, 32'h0, h_dw};
  assign a_sel = '{cp_sel, fw_sel, 4'hF, h_sel};
  logic [1:0]  own;
  logic        busy, sd_ack, sd_ready;
  logic [31:0] sd_dr;
  always_ff @(posedge clk) begin
    if (rst) begin busy <= 1'b0; own <= 2'd0; end
    else if (!busy) begin
      if (a_cyc[0]) begin own <= 2'd0; busy <= 1'b1; end
      else if (a_cyc[1]) begin own <= 2'd1; busy <= 1'b1; end
      else if (a_cyc[2]) begin own <= 2'd2; busy <= 1'b1; end
      else if (a_cyc[3]) begin own <= 2'd3; busy <= 1'b1; end
    end else if (!a_cyc[own]) busy <= 1'b0;
  end
  /* verilator lint_off PINCONNECTEMPTY */
  sdram_ctrl #(.CLK_HZ(CLK_HZ), .CL(2), .RD_EXTRA(SD_RD_EXTRA), .INIT_US(SD_INIT_US)) SD(
    .clk, .rst, .stb(busy && a_cyc[own]), .we(a_we[own]), .adr({7'd0, a_adr[own]}),
    .dat_w(a_dw[own]), .sel(a_sel[own]), .cti(3'b000), .ack(sd_ack), .dat_r(sd_dr), .ready(sd_ready),
    .sd_cke(), .sd_cs_n, .sd_ras_n, .sd_cas_n, .sd_we_n, .sd_ba, .sd_a, .sd_dqm,
    .sd_dq_o, .sd_dq_oe, .sd_dq_i);
  /* verilator lint_on PINCONNECTEMPTY */
  always_comb for (int i = 0; i < 4; i++) a_ack[i] = busy && own == 2'(i) && sd_ack;

  // ---- the cartridge port: a request toggle, an answer toggle ----
  logic        req_t, ack_t, req_seen, cp_busy, cache_v;
  logic        q_ram, q_we;
  logic [22:0] q_off;
  logic [7:0]  q_wd;
  logic [20:0] cache_w;                  // word address of the cached ROM word
  logic [31:0] cache_d;
  always_ff @(posedge clk)
    if (!core_rst && c_go) begin
      req_t <= ~req_t; q_ram <= c_ram; q_we <= c_we; q_off <= c_off; q_wd <= c_wd;
    end
  assign c_ready = ack_t == req_t && !c_go;
  assign a_cyc[0] = cp_busy;
  always_ff @(posedge clk) begin
    if (core_rst) begin
      req_seen <= req_t; ack_t <= req_t; cp_busy <= 1'b0; cache_v <= 1'b0;
    end else if (!cp_busy && req_t != req_seen) begin
      logic [24:0] a;
      req_seen <= req_t;
      a = q_ram ? RAM_OFS + {8'd0, q_off[16:0]} : {2'd0, q_off};
      if (!q_we && !q_ram && cache_v && cache_w == q_off[22:2]) begin
        ans <= cache_d[{q_off[1:0], 3'b000} +: 8]; ack_t <= ~ack_t;
      end else begin
        cp_busy <= 1'b1; cp_we <= q_we; cp_adr <= {a[24:2], 2'b00};
        cp_sel <= q_we ? 4'b0001 << a[1:0] : 4'hF; cp_dw <= {4{q_wd}};
      end
    end else if (cp_busy && a_ack[0]) begin
      cp_busy <= 1'b0;
      if (!q_we) begin
        ans <= sd_dr[{q_off[1:0], 3'b000} +: 8];
        if (!q_ram) begin cache_v <= 1'b1; cache_w <= q_off[22:2]; cache_d <= sd_dr; end
      end
      ack_t <= ~ack_t;
    end
  end

  // ---- pixels: a FIFO, then the frame writer, two pixels a word ----
  logic [30:0] pf [256];
  logic [8:0]  pw, pr;
  always_ff @(posedge clk) begin
    if (rst) pw <= 9'd0;
    else if (px_v && pw - pr != 9'd256) begin
      pf[pw[7:0]] <= {px_y, px_x, px_rgb};
      pw <= pw + 9'd1;
    end
  end

  logic [30:0] pd;
  logic        pd_v, fw_busy, hold_v;
  logic [14:0] hold_c;
  logic [7:0]  hold_x, hold_y;
  logic [1:0]  hold_b, cur_buf, last_buf, st_buf;
  logic [15:0] frames;
  function automatic logic [24:0] fb_adr(input logic [1:0] b, input logic [7:0] y, input logic [7:0] x);
    fb_adr = FB_OFS + {7'd0, b, 16'h0000} + {9'd0, 15'(({7'd0, y} << 7) + ({7'd0, y} << 5) + {7'd0, x}), 1'b0};
  endfunction
  assign a_cyc[1] = fw_busy;
  always_ff @(posedge clk) begin
    if (rst) begin
      pr <= 9'd0; pd_v <= 1'b0; fw_busy <= 1'b0; hold_v <= 1'b0;
      cur_buf <= 2'd1; last_buf <= 2'd0; frames <= 16'd0;
    end else if (!pd_v && !fw_busy && pr != pw) begin
      pd <= pf[pr[7:0]]; pd_v <= 1'b1; pr <= pr + 9'd1;
    end else if (pd_v && !fw_busy) begin
      logic [7:0] x, y; logic [1:0] b, pick; logic [14:0] c;
      y = pd[30:23]; x = pd[22:15]; c = pd[14:0];
      pick = (last_buf != 2'd0 && st_buf != 2'd0) ? 2'd0 : (last_buf != 2'd1 && st_buf != 2'd1) ? 2'd1 : 2'd2;
      b = (x == 8'd0 && y == 8'd0) ? pick : cur_buf;
      if (x == 8'd0 && y == 8'd0) cur_buf <= pick;
      pd_v <= 1'b0;
      if (!x[0]) begin
        // hold an even pixel for its odd neighbour; write out one still held
        if (hold_v) begin
          fw_busy <= 1'b1; fw_adr <= fb_adr(hold_b, hold_y, hold_x) & ~25'd3;
          fw_sel <= 4'b0011; fw_dw <= {2{1'b0, hold_c}};
        end
        hold_v <= 1'b1; hold_c <= c; hold_x <= x; hold_y <= y; hold_b <= b;
      end else begin
        fw_busy <= 1'b1; fw_adr <= fb_adr(b, y, x) & ~25'd3;
        if (hold_v && hold_y == y && hold_x == x - 8'd1 && hold_b == b) begin
          fw_sel <= 4'hF; fw_dw <= {1'b0, c, 1'b0, hold_c}; hold_v <= 1'b0;
        end else begin
          fw_sel <= 4'b1100; fw_dw <= {2{1'b0, c}};
        end
        if (x == 8'd159 && y == 8'd143) begin frames <= frames + 16'd1; last_buf <= b; end
      end
    end else if (fw_busy && a_ack[1]) fw_busy <= 1'b0;
  end

  // ---- the streamer: a line at a time from the last finished frame ----
  // (the bus is let go between words, so the cartridge port never waits
  // behind a whole line)
  typedef enum logic [2:0] {ST_IDLE, ST_FETCH, ST_WAIT, ST_GAP, ST_CMP, ST_SEND, ST_NEXT, ST_FEND} st_t;
  st_t         st;
  logic [7:0]  st_y, refresh_y;
  logic [6:0]  st_w;
  logic [15:0] st_crc, st_frames, lc_q;
  logic        st_any, line_req, fend_req, line_done, fend_done, zap;
  logic [7:0]  zap_y0, zap_y1;
  logic        pc_quiet;
  logic [15:0] lcrc [144];
  logic [143:0] lval;
  logic [31:0] lbuf [80];
  logic [6:0]  lr_a;
  logic [31:0] lr_q;
  always_ff @(posedge clk) begin
    lc_q <= lcrc[st_y];
    lr_q <= lbuf[lr_a];
  end
  assign a_cyc[2] = st == ST_WAIT;
  always_ff @(posedge clk) begin
    if (rst) begin
      st <= ST_IDLE; st_buf <= 2'd0; st_frames <= 16'd0; refresh_y <= 8'd0; lval <= '0;
      line_req <= 1'b0; fend_req <= 1'b0;
    end else begin
      if (zap) for (int i = 0; i < 144; i++) if (8'(i) >= zap_y0 && 8'(i) <= zap_y1) lval[i] <= 1'b0;
      case (st)
        ST_IDLE: if (sd_ready && frames != st_frames && !pc_quiet) begin
          st_buf <= last_buf; st_frames <= frames; st_y <= 8'd0; st_any <= 1'b0; st <= ST_FETCH;
        end
        ST_FETCH: begin
          st_w <= 7'd0; st_crc <= 16'hFFFF; st <= ST_WAIT;
          sr_adr <= fb_adr(st_buf, st_y, 8'd0);
        end
        ST_WAIT: if (a_ack[2]) begin
          lbuf[st_w] <= sd_dr;
          st_crc <= crc8(crc8(crc8(crc8(st_crc, sd_dr[7:0]), sd_dr[15:8]), sd_dr[23:16]), sd_dr[31:24]);
          sr_adr <= sr_adr + 25'd4;
          st_w <= st_w + 7'd1;
          st <= st_w == 7'd79 ? ST_CMP : ST_GAP;
        end
        ST_GAP: st <= ST_WAIT;
        ST_CMP:
          if (!lval[st_y] || lc_q != st_crc || st_y == refresh_y) begin
            lcrc[st_y] <= st_crc; lval[st_y] <= 1'b1; st_any <= 1'b1;
            line_req <= 1'b1; st <= ST_SEND;
          end else st <= ST_NEXT;
        ST_SEND: if (line_done) begin line_req <= 1'b0; st <= ST_NEXT; end
        ST_NEXT:
          if (st_y != 8'd143) begin st_y <= st_y + 8'd1; st <= ST_FETCH; end
          else begin
            refresh_y <= refresh_y == 8'd143 ? 8'd0 : refresh_y + 8'd1;
            if (st_any) begin fend_req <= 1'b1; st <= ST_FEND; end
            else st <= ST_IDLE;
          end
        ST_FEND: if (fend_done) begin fend_req <= 1'b0; st <= ST_IDLE; end
        default: st <= ST_IDLE;
      endcase
    end
  end

  // ---- the PC's port into the SDRAM: byte writes from the parser, byte
  //      reads for 'D' replies (toggles: the two sides are separate blocks) ----
  logic        hw_t, hw_seen, hr_t, hr_seen, hr_done_t, h_busy;
  logic [24:0] hw_adr, hr_adr;
  logic [7:0]  hw_d, hr_d;
  assign a_cyc[3] = h_busy;
  always_ff @(posedge clk) begin
    if (rst) begin hw_seen <= hw_t; hr_seen <= hr_t; hr_done_t <= hr_t; h_busy <= 1'b0; end
    else if (!h_busy && hw_t != hw_seen) begin
      hw_seen <= hw_t; h_busy <= 1'b1; h_we <= 1'b1;
      h_adr <= {hw_adr[24:2], 2'b00}; h_sel <= 4'b0001 << hw_adr[1:0]; h_dw <= {4{hw_d}};
    end else if (!h_busy && hr_t != hr_seen) begin
      hr_seen <= hr_t; h_busy <= 1'b1; h_we <= 1'b0;
      h_adr <= {hr_adr[24:2], 2'b00}; h_sel <= 4'hF;
    end else if (h_busy && a_ack[3]) begin
      h_busy <= 1'b0;
      if (!h_we) begin hr_d <= sd_dr[{hr_adr[1:0], 3'b000} +: 8]; hr_done_t <= ~hr_done_t; end
    end
  end

  // ---- commands from the PC ----
  logic       r_v;
  logic [7:0] r_d;
  uart_rx #(.DIV(BAUD_DIV)) RX(.clk, .rxd, .v(r_v), .d(r_d));
  typedef enum logic [2:0] {P_M0, P_M1, P_CMD, P_L0, P_L1, P_PAY, P_C0, P_C1} p_t;
  p_t          ps;
  logic [7:0]  p_cmd, p_crc0;
  logic [15:0] p_len, p_i, p_crc;
  logic [7:0]  pb [8];
  logic [24:0] w_adr;
  logic [31:0] p_to;
  // a reply for the transmitter (toggle)
  logic        rep_t;
  logic [7:0]  rep_type, rep_st, rep_cmd;
  logic [24:0] rep_adr;
  logic [15:0] rep_len;
  // the PC has sent nothing for 1 s (it resends the buttons every 0.25 s
  // while it plays): stop the picture. With nobody reading, the Dock's USB
  // chip locks up once its buffer is full (2026-11-20)
  logic [31:0] quiet_t;
  always_ff @(posedge clk)
    if (rst || r_v) begin quiet_t <= 32'd0; pc_quiet <= 1'b0; end
    else if (quiet_t == 32'(CLK_HZ)) pc_quiet <= 1'b1;
    else quiet_t <= quiet_t + 32'd1;
  always_ff @(posedge clk) begin
    rtc_ld <= 1'b0; zap <= 1'b0;
    if (rst) begin
      ps <= P_M0; run <= 1'b0; cgb_r <= 1'b0; mbc1m_r <= 1'b0; hdr_type <= 8'h00;
      hdr_rom <= 8'h00; hdr_ram <= 8'h00; buttons_r <= 8'h00; rtc_in_r <= 48'd0; p_to <= 32'd0;
    end else if (r_v) begin
      p_to <= 32'd0;
      case (ps)
        P_M0: ps <= r_d == "W" ? P_M1 : P_M0;
        P_M1: ps <= r_d == "1" ? P_CMD : r_d == "W" ? P_M1 : P_M0;
        P_CMD: begin p_cmd <= r_d; p_crc <= crc8(16'hFFFF, r_d); ps <= P_L0; end
        P_L0: begin p_len[7:0] <= r_d; p_crc <= crc8(p_crc, r_d); ps <= P_L1; end
        P_L1: begin
          p_len[15:8] <= r_d; p_crc <= crc8(p_crc, r_d); p_i <= 16'd0;
          ps <= {r_d, p_len[7:0]} == 16'd0 ? P_C0 : P_PAY;
        end
        P_PAY: begin
          p_crc <= crc8(p_crc, r_d);
          if (p_i < 16'd8) pb[p_i[2:0]] <= r_d;
          if (p_cmd == "w") begin
            if (p_i == 16'd3) w_adr <= {r_d[0], pb[2], pb[1], pb[0]};
            else if (p_i > 16'd3) begin
              hw_adr <= w_adr; hw_d <= r_d; hw_t <= ~hw_t; w_adr <= w_adr + 25'd1;
            end
          end
          p_i <= p_i + 16'd1;
          if (p_i + 16'd1 == p_len) ps <= P_C0;
        end
        P_C0: begin p_crc0 <= r_d; ps <= P_C1; end
        P_C1: begin
          logic ok;
          ok = {r_d, p_crc0} == p_crc;
          ps <= P_M0;
          rep_type <= "A"; rep_st <= ok ? 8'd0 : 8'd1; rep_cmd <= p_cmd;
          case (p_cmd)
            "w": rep_t <= ~rep_t;
            "c": begin
              if (ok) begin
                run <= pb[0][0]; cgb_r <= pb[0][1]; mbc1m_r <= pb[0][2];
                hdr_type <= pb[1]; hdr_rom <= pb[2]; hdr_ram <= pb[3];
              end
              rep_t <= ~rep_t;
            end
            "t": begin
              if (ok) begin rtc_in_r <= {pb[5], pb[4], pb[3], pb[2], pb[1], pb[0]}; rtc_ld <= 1'b1; end
              rep_t <= ~rep_t;
            end
            "b": if (ok) buttons_r <= pb[0];
            "z": if (ok) begin
              zap <= 1'b1;
              zap_y0 <= p_len == 16'd2 ? pb[0] : 8'd0; zap_y1 <= p_len == 16'd2 ? pb[1] : 8'd143;
            end
            "r": begin
              if (ok) begin
                rep_type <= "D"; rep_adr <= {pb[3][0], pb[2], pb[1], pb[0]}; rep_len <= {pb[5], pb[4]};
              end
              rep_t <= ~rep_t;
            end
            "s": begin if (ok) rep_type <= "S"; rep_t <= ~rep_t; end
            default: begin rep_st <= ok ? 8'd2 : 8'd1; rep_t <= ~rep_t; end
          endcase
        end
        default: ps <= P_M0;
      endcase
    end else if (ps != P_M0) begin
      p_to <= p_to + 32'd1;
      if (p_to == 32'(CLK_HZ / 100)) ps <= P_M0;
    end
  end

  // ---- the transmitter: replies first, then lines and frame ends ----
  logic       u_go, u_busy, u_go_q, tq_v;
  logic [7:0] tq_b;
  uart_tx #(.DIV(BAUD_DIV)) TX(.clk, .go(u_go), .d(tq_b), .busy(u_busy), .txd);
  assign u_go = tq_v && !u_busy && !u_go_q;
  typedef enum logic [3:0] {T_IDLE, T_M1, T_TYPE, T_BODY, T_DRD, T_DWAIT, T_F1, T_F2, T_F3,
                            T_EMIT, T_CRC0, T_CRC1} t_t;
  t_t          ts;
  logic        rep_seen, hr_seen_t;
  logic [7:0]  t_type;
  logic [3:0]  t_i;
  logic [15:0] t_crc, t_n;
  logic [71:0] snap;                     // 'S' body after the type, first byte low
  logic [24:0] t_adr;
  // the line encoder
  logic [7:0]  idx;
  logic [14:0] cur;
  logic [8:0]  cnt;
  logic [7:0]  em [3];
  logic [1:0]  em_n, em_i;
  logic        em_last;
  logic [15:0] pix;
  assign pix = idx[0] ? lr_q[31:16] : lr_q[15:0];
  always_ff @(posedge clk) begin
    line_done <= 1'b0; fend_done <= 1'b0;
    u_go_q <= u_go;
    if (u_go) tq_v <= 1'b0;
    if (rst) begin
      ts <= T_IDLE; tq_v <= 1'b0; rep_seen <= rep_t; hr_seen_t <= hr_done_t;
    end else if (!tq_v) case (ts)
      T_IDLE:
        if (rep_t != rep_seen) begin
          rep_seen <= rep_t; t_type <= rep_type; ts <= T_M1; tq_b <= "W"; tq_v <= 1'b1;
          snap <= {rtc_out, frames, 6'd0, run, sd_ready};
          t_adr <= rep_adr; t_n <= rep_len;
        end else if (line_req && !line_done) begin
          t_type <= "L"; ts <= T_M1; tq_b <= "W"; tq_v <= 1'b1;
        end else if (fend_req && !fend_done) begin
          t_type <= "F"; ts <= T_M1; tq_b <= "W"; tq_v <= 1'b1;
        end
      T_M1: begin tq_b <= "1"; tq_v <= 1'b1; t_crc <= 16'hFFFF; ts <= T_TYPE; end
      T_TYPE: begin
        tq_b <= t_type; tq_v <= 1'b1; t_crc <= crc8(t_crc, t_type); t_i <= 4'd0;
        ts <= t_type == "D" ? (t_n == 16'd0 ? T_CRC0 : T_DRD) : T_BODY;
      end
      T_BODY: begin
        logic [7:0] b;
        logic       last;
        case (t_type)
          "A": begin b = t_i == 4'd0 ? rep_st : rep_cmd; last = t_i == 4'd1; end
          "S": begin b = snap[8 * t_i +: 8]; last = t_i == 4'd8; end
          "F": begin b = t_i == 4'd0 ? st_frames[7:0] : st_frames[15:8]; last = t_i == 4'd1; end
          default: begin b = st_y; last = 1'b1; end      // "L": the line number, then pixels
        endcase
        tq_b <= b; tq_v <= 1'b1; t_crc <= crc8(t_crc, b); t_i <= t_i + 4'd1;
        if (last) begin
          if (t_type == "L") begin idx <= 8'd0; lr_a <= 7'd0; ts <= T_F2; end
          else ts <= T_CRC0;
        end
      end
      // 'D': a byte at a time from the SDRAM
      T_DRD: begin hr_adr <= t_adr; hr_t <= ~hr_t; ts <= T_DWAIT; end
      T_DWAIT: if (hr_done_t != hr_seen_t) begin
        hr_seen_t <= hr_done_t;
        tq_b <= hr_d; tq_v <= 1'b1; t_crc <= crc8(t_crc, hr_d);
        t_adr <= t_adr + 25'd1; t_n <= t_n - 16'd1;
        ts <= t_n == 16'd1 ? T_CRC0 : T_DRD;
      end
      // 'L': fetch pixel idx (lr_a set, then a cycle for the RAM), then
      // extend the run or emit it
      T_F1: begin lr_a <= idx[7:1]; ts <= T_F2; end
      T_F2: ts <= T_F3;
      T_F3:
        if (idx == 8'd0) begin
          cur <= pix[14:0]; cnt <= 9'd1; idx <= 8'd1; ts <= T_F1;
        end else if (idx != 8'd160 && pix[14:0] == cur && cnt != 9'd256) begin
          cnt <= cnt + 9'd1; idx <= idx + 8'd1; ts <= T_F1;
        end else begin
          em[0] <= cur[7:0]; em[1] <= {cnt != 9'd1, cur[14:8]}; em[2] <= 8'(cnt - 9'd1);
          em_n <= cnt != 9'd1 ? 2'd3 : 2'd2; em_i <= 2'd0; em_last <= idx == 8'd160;
          cur <= pix[14:0]; cnt <= 9'd1;
          ts <= T_EMIT;
        end
      T_EMIT: begin
        tq_b <= em[em_i]; tq_v <= 1'b1; t_crc <= crc8(t_crc, em[em_i]); em_i <= em_i + 2'd1;
        if (em_i + 2'd1 == em_n) begin
          if (em_last) ts <= T_CRC0;
          else begin idx <= idx + 8'd1; ts <= idx == 8'd159 ? T_F3 : T_F1; end
        end
      end
      T_CRC0: begin tq_b <= t_crc[7:0]; tq_v <= 1'b1; ts <= T_CRC1; end
      T_CRC1: begin
        tq_b <= t_crc[15:8]; tq_v <= 1'b1; ts <= T_IDLE;
        if (t_type == "L") line_done <= 1'b1;
        if (t_type == "F") fend_done <= 1'b1;
      end
      default: ts <= T_IDLE;
    endcase
  end

  assign led = run ? frames[5] : sd_ready;
endmodule
`default_nettype wire
