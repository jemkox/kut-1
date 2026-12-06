// disp_dma.sv — display SPI DMA (contract §5.3): streams a framebuffer from
// memory over a Wishbone master to a write-only 4-wire SPI panel (GC9A01:
// mode 0, MSB first). Register map is frozen by the contract:
//   0x00 CTRL    [0] START (self-clearing) [1] DC [2] SWAP16 [3] IRQ_EN
//                [4] CS_HOLD [5] ABORT (self-clearing)
//   0x04 STATUS  [0] BUSY (RO) [1] DONE (W1C) [2] BUS_ERR (W1C) [3] FIFO_EMPTY (RO)
//   0x08 SRC     byte address, [1:0] ignored
//   0x0C LEN     bytes, 1..2^20-1
//   0x10 CLKDIV  [7:0], SCLK = clk / (2 * (DIV + 1)), reset 3
//   0x14 PIO     WO [7:0] byte [8] dc: one byte when not BUSY
//   0x18 GPIO    [0] lcd_rst_n (reset 0) [1] lcd_bl_en
`default_nettype none
module disp_dma #(
  parameter int FIFO_DEPTH = 16,   // words, power of two, >= BURST
  parameter int BURST      = 8     // maximum Wishbone burst beats
) (
  input  logic        clk,
  input  logic        rst,
  // Wishbone B4 classic slave: registers, 32-bit accesses
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [7:0]  s_adr,          // [1:0] ignored: word registers
  input  logic [3:0]  s_sel,          // 32-bit accesses only (contract §3.2)
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] s_dat_i,
  output logic [31:0] s_dat_o,
  input  logic        s_we,
  input  logic        s_cyc,
  input  logic        s_stb,
  output logic        s_ack,
  // Wishbone B4 master: framebuffer reads, incrementing bursts
  output logic [31:0] m_adr,
  input  logic [31:0] m_dat_i,
  output logic [3:0]  m_sel,
  output logic        m_we,
  output logic        m_cyc,
  output logic        m_stb,
  output logic [2:0]  m_cti,
  output logic [1:0]  m_bte,
  input  logic        m_ack,
  input  logic        m_err,
  // panel
  output logic        lcd_sclk,
  output logic        lcd_mosi,
  output logic        lcd_cs_n,
  output logic        lcd_dc,
  output logic        lcd_rst_n,
  output logic        lcd_bl_en,
  output logic        irq
);
  localparam int AW = $clog2(FIFO_DEPTH);
  localparam logic [AW:0] DEPTH_W = (AW+1)'(FIFO_DEPTH);
  localparam logic [AW:0] BURST_W = (AW+1)'(BURST);

  typedef enum logic [2:0] {S_IDLE, S_SETUP, S_LO, S_HI, S_WAIT, S_HOLD} spi_t;

  // ---------------- registers ----------------
  logic        r_dc, r_swap, r_irq_en, r_cs_hold;
  logic [31:2] r_src;
  logic [19:0] r_len;
  logic [7:0]  r_div;
  logic        st_done, st_err;

  // ---------------- engine state ----------------
  logic        busy, mode_pio, aborting, err_seen;
  logic        pio_pending, pio_dc;
  logic [7:0]  pio_byte;
  logic        dc_l, swap_l;
  logic [7:0]  div_l;
  logic [19:0] left;                 // bytes still to shift out (DMA)
  logic [18:0] words_left;           // words still to fetch
  logic [3:0]  beats_left;
  spi_t        ss;
  logic [8:0]  cnt;
  logic [7:0]  sh;
  logic [2:0]  bitn;
  logic [31:0] cur;
  logic [1:0]  bidx;
  logic        have;

  // ---------------- FIFO ----------------
  logic [31:0] fifo_mem [FIFO_DEPTH];
  logic [AW:0] wp, rp;
  logic [AW:0] fcount;
  logic        fifo_empty;
  logic [31:0] fifo_head;
  assign fcount     = wp - rp;
  assign fifo_empty = (wp == rp);
  assign fifo_head  = fifo_mem[rp[AW-1:0]];

  // ---------------- Wishbone slave ----------------
  logic wr;
  assign wr = s_cyc && s_stb && s_we && !s_ack;

  always_ff @(posedge clk) begin
    if (rst) s_ack <= 1'b0;
    else     s_ack <= s_cyc && s_stb && !s_ack;
  end

  always_ff @(posedge clk) begin
    case (s_adr[7:2])
      6'h00:   s_dat_o <= {27'h0, r_cs_hold, r_irq_en, r_swap, r_dc, 1'b0};
      6'h01:   s_dat_o <= {28'h0, fifo_empty, st_err, st_done, busy};
      6'h02:   s_dat_o <= {r_src, 2'b00};
      6'h03:   s_dat_o <= {12'h0, r_len};
      6'h04:   s_dat_o <= {24'h0, r_div};
      6'h06:   s_dat_o <= {30'h0, lcd_bl_en, lcd_rst_n};
      default: s_dat_o <= 32'h0;
    endcase
  end

  // ---------------- byte source ----------------
  // Bytes of a word go out in address order; SWAP16 sends each halfword high
  // byte first (RGB565 stored little-endian, panel wants MSB first).
  function automatic logic [7:0] pick(input logic [31:0] w, input logic [1:0] i, input logic sw);
    logic [1:0] j;
    j = sw ? {i[1], ~i[0]} : i;
    pick = w[{j, 3'b000} +: 8];
  endfunction

  logic        kill, avail, all_sent;
  logic [7:0]  nbyte;
  logic        ndc;
  logic        half_end, full_end, boundary;
  assign kill     = aborting || err_seen;
  assign all_sent = mode_pio ? !pio_pending : (left == 20'd0);
  assign avail    = mode_pio ? pio_pending : (left != 20'd0 && (have || !fifo_empty));
  assign nbyte    = mode_pio ? pio_byte : (have ? pick(cur, bidx, swap_l) : pick(fifo_head, 2'd0, swap_l));
  assign ndc      = mode_pio ? pio_dc : dc_l;
  assign half_end = (cnt == {1'b0, div_l});
  assign full_end = (cnt == {div_l, 1'b1});
  // a byte may start: waiting between bytes, or at the end of bit 0's high phase
  assign boundary = (ss == S_WAIT) || (ss == S_HI && half_end && bitn == 3'd0);

  logic [AW:0] nburst;
  assign nburst = (words_left < 19'(BURST)) ? words_left[AW:0] : BURST_W;

  assign m_sel = 4'hF;
  assign m_we  = 1'b0;
  assign m_bte = 2'b00;
  assign irq   = r_irq_en && (st_done || st_err);

  always_ff @(posedge clk) begin
    if (rst) begin
      r_dc <= 1'b0; r_swap <= 1'b0; r_irq_en <= 1'b0; r_cs_hold <= 1'b0;
      r_src <= 30'h0; r_len <= 20'h0; r_div <= 8'd3;
      lcd_rst_n <= 1'b0; lcd_bl_en <= 1'b0;
      st_done <= 1'b0; st_err <= 1'b0;
      busy <= 1'b0; mode_pio <= 1'b0; aborting <= 1'b0; err_seen <= 1'b0;
      pio_pending <= 1'b0; pio_dc <= 1'b0; pio_byte <= 8'h0;
      dc_l <= 1'b0; swap_l <= 1'b0; div_l <= 8'd3;
      left <= 20'h0; words_left <= 19'h0; beats_left <= 4'h0;
      ss <= S_IDLE; cnt <= 9'h0; sh <= 8'h0; bitn <= 3'd0;
      cur <= 32'h0; bidx <= 2'd0; have <= 1'b0;
      wp <= '0; rp <= '0;
      m_adr <= 32'h0; m_cyc <= 1'b0; m_stb <= 1'b0; m_cti <= 3'b000;
      lcd_sclk <= 1'b0; lcd_mosi <= 1'b0; lcd_cs_n <= 1'b1; lcd_dc <= 1'b0;
    end else begin
      // ---- register writes ----
      if (wr) begin
        case (s_adr[7:2])
          6'h00: begin
            r_dc <= s_dat_i[1]; r_swap <= s_dat_i[2]; r_irq_en <= s_dat_i[3]; r_cs_hold <= s_dat_i[4];
            if (s_dat_i[5] && busy) aborting <= 1'b1;
            if (s_dat_i[0] && !busy) begin
              if (r_len == 20'h0) st_done <= 1'b1;
              else begin
                busy <= 1'b1; mode_pio <= 1'b0;
                left <= r_len; words_left <= 19'((21'(r_len) + 21'd3) >> 2);
                m_adr <= {r_src, 2'b00};
                dc_l <= s_dat_i[1]; swap_l <= s_dat_i[2]; div_l <= r_div;
                have <= 1'b0; bidx <= 2'd0;
              end
            end
          end
          6'h01: begin
            if (s_dat_i[1]) st_done <= 1'b0;
            if (s_dat_i[2]) st_err <= 1'b0;
          end
          6'h02: r_src <= s_dat_i[31:2];
          6'h03: r_len <= s_dat_i[19:0];
          6'h04: r_div <= s_dat_i[7:0];
          6'h05: if (!busy) begin
            busy <= 1'b1; mode_pio <= 1'b1; pio_pending <= 1'b1;
            pio_byte <= s_dat_i[7:0]; pio_dc <= s_dat_i[8]; div_l <= r_div;
          end
          6'h06: begin lcd_rst_n <= s_dat_i[0]; lcd_bl_en <= s_dat_i[1]; end
          default: ;
        endcase
      end

      // ---- fetcher: bursts into the FIFO ----
      if (m_cyc) begin
        if (m_err) begin
          m_cyc <= 1'b0; m_stb <= 1'b0; m_cti <= 3'b000;
          err_seen <= 1'b1; st_err <= 1'b1; words_left <= 19'h0;
        end else if (m_ack) begin
          fifo_mem[wp[AW-1:0]] <= m_dat_i;
          wp <= wp + 1'b1;
          m_adr <= m_adr + 32'd4;
          words_left <= words_left - 19'd1;
          beats_left <= beats_left - 4'd1;
          if (beats_left == 4'd1) begin m_cyc <= 1'b0; m_stb <= 1'b0; m_cti <= 3'b000; end
          else if (beats_left == 4'd2) m_cti <= 3'b111;
        end
      end else if (busy && !mode_pio && !kill && words_left != 19'h0 && (DEPTH_W - fcount) >= nburst) begin
        m_cyc <= 1'b1; m_stb <= 1'b1;
        beats_left <= 4'(nburst);
        m_cti <= (nburst == 1) ? 3'b111 : 3'b010;
      end

      // ---- SPI engine ----
      case (ss)
        S_IDLE: begin
          lcd_sclk <= 1'b0;
          if (busy) begin
            if (lcd_cs_n) begin lcd_cs_n <= 1'b0; cnt <= 9'h0; ss <= S_SETUP; end
            else ss <= S_WAIT;
          end else if (!busy && !r_cs_hold) lcd_cs_n <= 1'b1;
        end
        S_SETUP: begin
          if (full_end) ss <= S_WAIT;
          else cnt <= cnt + 9'd1;
        end
        S_LO: begin
          if (half_end) begin lcd_sclk <= 1'b1; cnt <= 9'h0; ss <= S_HI; end
          else cnt <= cnt + 9'd1;
        end
        S_HI: begin
          if (half_end) begin
            lcd_sclk <= 1'b0;
            if (bitn != 3'd0) begin
              bitn <= bitn - 3'd1; lcd_mosi <= sh[bitn - 3'd1]; cnt <= 9'h0; ss <= S_LO;
            end else ss <= S_WAIT;
          end else cnt <= cnt + 9'd1;
        end
        S_HOLD: begin
          if (full_end) begin
            if (!r_cs_hold) lcd_cs_n <= 1'b1;
            busy <= 1'b0; aborting <= 1'b0;   // an ABORT during the hold has nothing left to stop
            if (!mode_pio) st_done <= 1'b1;
            ss <= S_IDLE;
          end else cnt <= cnt + 9'd1;
        end
        default: ;  // S_WAIT is handled at the byte boundary below
      endcase

      // ---- byte boundary: next byte, finish, or stop ----
      if (boundary) begin
        if (kill) begin
          if (!m_cyc) begin
            rp <= wp; have <= 1'b0; left <= 20'h0; words_left <= 19'h0;
            pio_pending <= 1'b0; aborting <= 1'b0; err_seen <= 1'b0;
            lcd_cs_n <= 1'b1; busy <= 1'b0; ss <= S_IDLE;
          end else ss <= S_WAIT;
        end else if (all_sent) begin
          cnt <= 9'h0; ss <= S_HOLD;
        end else if (avail) begin
          sh <= nbyte; lcd_mosi <= nbyte[7]; lcd_dc <= ndc;
          bitn <= 3'd7; cnt <= 9'h0; ss <= S_LO;
          if (mode_pio) pio_pending <= 1'b0;
          else begin
            left <= left - 20'd1;
            if (have) begin
              bidx <= bidx + 2'd1;
              if (bidx == 2'd3) have <= 1'b0;
            end else begin
              cur <= fifo_head; rp <= rp + 1'b1; bidx <= 2'd1; have <= 1'b1;
            end
          end
        end else ss <= S_WAIT;
      end
    end
  end
endmodule
`default_nettype wire
