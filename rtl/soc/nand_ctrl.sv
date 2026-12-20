// nand_ctrl.sv — NAND_CTRL (contract §5.4, register map rev 1.11): the
// watch's 512 MB SPI NAND, Winbond W25N04KV (datasheet rev D): 2048 +
// 128-byte pages, 64 pages a block, 4096 blocks, on-die ECC (8 bits per
// 512 bytes, on from power-up, buffer read mode).
//
// Software sees 4096 + 256-byte pages and 256 KB blocks (contract §9.1, the
// geometry the formats were built on): logical block L is the chip's blocks
// 2L and 2L + 1, and each command runs on both. Logical page p is page p of
// each: data bytes 0..2047 and spare 0..127 from block 2L, data 2048..4095
// and spare 128..255 from block 2L + 1. ROW is logical (block < 2048).
// The ESP32's driver (esp32/src/hal.c) pairs them the same way.
//
// Command based: software writes ROW (and FEAT) and then CMD; the controller
// runs the whole SPI sequence, polls the NAND's status until it is ready,
// and sets STATUS.DONE (PLIC source 4 with CTRL.IRQ_EN). A page moves
// between the NAND and an on-chip page buffer: data bytes 0..4095 at NAND_BUF
// (0x1000_8000), spare bytes 4096..4351 at NAND_CTRL + 0x100.
//
// Registers (32-bit, word access):
//   0x000 CTRL   [0] BUS_EN: drive the pins (all high-Z while 0; contract §8
//                handover), [1] QUAD: page data on four lines (6Bh / 32h;
//                always enabled on the W25N04KV while WP-E is 0, its
//                default), [2] IRQ_EN, [3] LATE: sample read
//                data at the end of SCK high instead of its rising edge,
//                [15:8] DIV: SCK = sys_clk / (2 (DIV + 1))
//   0x004 STATUS [0] BUSY (RO), [1] DONE (W1C), [2] FAIL (W1C: program or
//                erase failed, timeout, or a command with BUS_EN clear),
//                [3] TIMEOUT (W1C), [7:4] ECCS of the last page read, the
//                worse half (RO: 0000 no errors, xx01 corrected, xx10
//                uncorrectable, xx11 corrected above the BFD threshold),
//                [15:8] the last status byte (C0h)
//   0x008 CMD    write starts: 1 PAGE_READ, 2 PAGE_PROGRAM, 3 BLOCK_ERASE,
//                4 READ_ID, 5 GET_FEATURE, 6 SET_FEATURE, 7 RESET
//   0x00C ROW    [17:0] logical page address: block << 6 | page
//   0x010 FEAT   [7:0] feature address, [15:8] value to set, [23:16] value
//                read (RO)
//   0x014 ID     [7:0] manufacturer, [15:8] device (after READ_ID: EFh AAh)
//   0x100-0x1FC  spare bytes 4096..4351 of the page buffer
// The page buffer belongs to the controller while BUSY.
//
// SPI mode 0: outputs change at SCK falling edges, the NAND samples at the
// rising edge; IO2 / IO3 (WP#, HOLD#) are held high except while they carry
// quad data. Timeouts: 20 ms for any wait on the NAND.
`default_nettype none
module nand_ctrl #(
  parameter int CLK_HZ = 75_000_000
) (
  input  logic        clk,
  input  logic        rst,
  // Wishbone slave: regs (adr[15:12] == 3) and NAND_BUF (adr[15:12] == 8)
  input  logic        stb, we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] dat_w,
  input  logic [3:0]  sel,
  output logic        ack,
  output logic [31:0] dat_r,
  output logic        irq,
  // pins (the board top adds the tri-state buffers)
  output logic        nand_sck,
  output logic        nand_cs_n,
  output logic        nand_ctl_oe,       // SCK and CS# driven (BUS_EN)
  output logic [3:0]  nand_io_o,
  output logic [3:0]  nand_io_oe,
  input  logic [3:0]  nand_io_i
);
  localparam int PAGE   = 4352;          // the logical page in the buffer
  localparam int HALF   = 2176;          // one chip page: 2048 + 128
  localparam int WORDS  = PAGE / 4;
  localparam int T_WAIT = CLK_HZ / 50;   // 20 ms

  // ---- registers ----
  logic        bus_en, quad, irq_en, late;
  logic [7:0]  div;
  logic        busy, done, fail, tmo;
  logic [3:0]  eccs;
  logic [7:0]  sr;                       // last status byte
  logic [17:0] row;
  logic        hf;                       // the chip block of the pair: 2L + hf
  logic [17:0] prow;                     // the chip's page address
  assign prow = {row[16:6], hf, row[5:0]};
  logic [7:0]  f_adr, f_val, f_got, id_m, id_d;
  assign irq = irq_en && done;

  // ---- page buffer: 1088 words, the bus or the controller ----
  logic [31:0] mem [WORDS];
  logic [10:0] m_a;
  logic [31:0] m_q, m_wd;
  logic [3:0]  m_we;
  always_ff @(posedge clk) begin
    for (int b = 0; b < 4; b++) if (m_we[b]) mem[m_a][8 * b +: 8] <= m_wd[8 * b +: 8];
    m_q <= mem[m_a];
  end

  // bus side
  logic is_buf, is_spare, s_new, b_rd;
  assign is_buf   = adr[15:12] == 4'h8;
  assign is_spare = adr[15:12] == 4'h3 && adr[11:8] == 4'h1;
  assign s_new    = stb && !ack && !b_rd;
  logic [10:0] e_a;                      // engine's buffer word
  logic [31:0] e_wd;
  logic [3:0]  e_we;
  always_comb begin
    if (busy) begin
      m_a = e_a; m_wd = e_wd; m_we = e_we;
    end else begin
      m_a  = is_buf ? {1'b0, adr[11:2]} : {5'b10000, adr[7:2]};   // spare: words 1024..1087
      m_wd = dat_w;
      m_we = (s_new && we && (is_buf || is_spare)) ? sel : 4'b0;
    end
  end

  // ---- the SPI engine: one transaction at a time ----
  // word w (0..543) of a chip page in the buffer, for half h
  function automatic logic [10:0] hw(input logic h, input logic [12:0] w);
    hw = (w < 13'd512) ? {1'b0, h, w[8:0]} : {1'b1, 4'b0, h, w[4:0]};
  endfunction

  // a transaction: command byte, nab address bytes, ndum dummy bytes, then
  // len data bytes in (dir 1) or out (dir 2), on 1 or 4 lines
  typedef enum logic [1:0] {D_NONE, D_IN, D_OUT} dir_t;
  typedef enum logic [1:0] {T_BUF, T_REG} dst_t;
  logic [7:0]  t_cmd;
  logic [1:0]  t_nab;
  logic [23:0] t_adr;
  logic        t_dum, t_quad;
  dir_t        t_dir;
  logic [12:0] t_len;
  dst_t        t_dst;
  logic        t_go, t_busy;             // start / running

  typedef enum logic [2:0] {X_IDLE, X_CS, X_BIT, X_GAP} xs_t;
  xs_t         xs;
  logic [7:0]  hc;                       // cycles left in this SCK half
  logic        half;                     // 0: SCK low half, 1: high half
  logic [3:0]  units;                    // SCK periods left in this byte
  logic [12:0] bi;                       // byte index in the data phase
  logic [2:0]  ph;                       // 0 cmd, 1 addr, 2 dummy, 3 data
  logic [1:0]  ai;                       // address byte
  logic [7:0]  sh_o, sh_i;               // byte going out / coming in
  logic        q_now;                    // this byte is on four lines
  /* verilator lint_off UNUSEDSIGNAL */
  logic [31:0] in_w;                     // read: [7:0] falls off as bytes come in
  /* verilator lint_on UNUSEDSIGNAL */
  logic [31:0] nx_w;                     // program: the word going out
  logic        nx_ok;

  // the next byte to send, and whether it goes on four lines
  function automatic logic [7:0] out_byte(input logic [2:0] p, input logic [1:0] a,
                                          input logic [1:0] i);
    case (p)
      3'd0: out_byte = t_cmd;
      3'd1: out_byte = t_adr[8 * (4'(t_nab) - 4'd1 - 4'(a)) +: 8];
      3'd2: out_byte = 8'h00;
      // a new word's first byte comes straight from the buffer read (nx_w
      // takes that word in the same edge)
      default: out_byte = (t_dst == T_REG) ? f_val :
                          (i == 2'd0) ? m_q[7:0] : nx_w[8 * i +: 8];
    endcase
  endfunction

  // pins
  logic [3:0] io_o, io_oe;
  logic       sck, csn;
  assign nand_sck    = sck;
  assign nand_cs_n   = csn;
  assign nand_ctl_oe = bus_en;
  assign nand_io_o   = io_o;
  assign nand_io_oe  = bus_en ? io_oe : 4'b0;

  // drive the lines for the current unit of the current byte
  task automatic drive();
    if (ph == 3'd3 && t_dir == D_IN) begin
      io_oe <= q_now ? 4'b0000 : 4'b1101;   // 1 line: IO1 is the NAND's output
      io_o  <= 4'b1100;
    end else if (q_now) begin
      io_oe <= 4'b1111;
      io_o  <= (units == 4'd2) ? sh_o[7:4] : sh_o[3:0];
    end else begin
      io_oe <= 4'b1101;
      io_o  <= {2'b11, 1'b0, sh_o[7]};
    end
  endtask

  // ---- the operation sequencer ----
  typedef enum logic [3:0] {O_IDLE, O_WREN, O_MAIN, O_EXEC, O_POLL, O_POLLW, O_CACHE,
                            O_DONE} os_t;
  os_t         os;
  logic [3:0]  op;
  logic [31:0] wt;                       // wait timer

  task automatic xfer(input logic [7:0] c, input logic [1:0] nab, input logic [23:0] a,
                      input logic dum, input dir_t d, input logic [12:0] n, input logic q,
                      input dst_t dst);
    t_cmd <= c; t_nab <= nab; t_adr <= a; t_dum <= dum; t_dir <= d; t_len <= n;
    t_quad <= q; t_dst <= dst; t_go <= 1'b1;
  endtask

  always_ff @(posedge clk) begin
    ack <= 1'b0;
    b_rd <= 1'b0;
    t_go <= 1'b0;
    e_we <= 4'b0;
    if (rst) begin
      bus_en <= 1'b0; quad <= 1'b0; irq_en <= 1'b0; late <= 1'b0; div <= 8'd0;
      busy <= 1'b0; done <= 1'b0; fail <= 1'b0; tmo <= 1'b0; eccs <= 4'd0; sr <= 8'd0;
      row <= '0; hf <= 1'b0; f_adr <= 8'd0; f_val <= 8'd0; f_got <= 8'd0; id_m <= 8'd0; id_d <= 8'd0;
      os <= O_IDLE; xs <= X_IDLE; t_busy <= 1'b0;
      sck <= 1'b0; csn <= 1'b1; io_oe <= 4'b0; io_o <= 4'b1100;
    end else begin
      // ---- bus ----
      if (b_rd) begin ack <= 1'b1; dat_r <= m_q; end
      if (s_new) begin
        if (is_buf || is_spare) begin
          if (we) ack <= 1'b1; else b_rd <= 1'b1;   // read: buffer data next cycle
        end else begin
          ack <= 1'b1;
          if (we) case (adr[7:2])
            6'h00: begin bus_en <= dat_w[0]; quad <= dat_w[1]; irq_en <= dat_w[2];
                         late <= dat_w[3]; div <= dat_w[15:8]; end
            6'h01: begin if (dat_w[1]) done <= 1'b0; if (dat_w[2]) fail <= 1'b0;
                         if (dat_w[3]) tmo <= 1'b0; end
            6'h02: if (!busy) begin
                     op <= dat_w[3:0]; done <= 1'b0;
                     if (!bus_en || dat_w[3:0] == 4'd0 || dat_w[3:0] > 4'd7) begin
                       fail <= 1'b1; done <= 1'b1;
                     end else begin
                       busy <= 1'b1; os <= O_WREN; hf <= 1'b0;
                     end
                   end
            6'h03: row <= dat_w[17:0];
            6'h04: begin f_adr <= dat_w[7:0]; f_val <= dat_w[15:8]; end
            default: ;
          endcase
          else case (adr[7:2])
            6'h00: dat_r <= {16'h0, div, 4'h0, late, irq_en, quad, bus_en};
            6'h01: dat_r <= {16'h0, sr, eccs, tmo, fail, done, busy};
            6'h03: dat_r <= {14'h0, row};
            6'h04: dat_r <= {8'h0, f_got, f_val, f_adr};
            6'h05: dat_r <= {16'h0, id_d, id_m};
            default: dat_r <= 32'h0;
          endcase
        end
      end

      // ---- sequencer ----
      if (wt != 0) wt <= wt - 1;
      case (os)
        O_IDLE: ;
        O_WREN: if (!t_busy && !t_go) begin   // first transaction of the operation
          case (op)
            4'd1: begin xfer(8'h13, 2'd3, {6'd0, prow}, 1'b0, D_NONE, 13'd0, 1'b0, T_REG);
                        if (!hf) eccs <= 4'd0;
                        os <= O_POLL; end
            4'd2, 4'd3: begin xfer(8'h06, 2'd0, 24'd0, 1'b0, D_NONE, 13'd0, 1'b0, T_REG);
                              os <= O_MAIN; end
            4'd4: begin xfer(8'h9F, 2'd1, 24'd0, 1'b0, D_IN, 13'd2, 1'b0, T_REG);
                        os <= O_DONE; end
            4'd5: begin xfer(8'h0F, 2'd1, {16'd0, f_adr}, 1'b0, D_IN, 13'd1, 1'b0, T_REG);
                        os <= O_DONE; end
            4'd6: begin xfer(8'h1F, 2'd1, {16'd0, f_adr}, 1'b0, D_OUT, 13'd1, 1'b0, T_REG);
                        os <= O_DONE; end
            default: begin xfer(8'hFF, 2'd0, 24'd0, 1'b0, D_NONE, 13'd0, 1'b0, T_REG);
                           os <= O_POLL; end
          endcase
          wt <= 32'(T_WAIT);
        end
        O_MAIN: if (!t_busy && !t_go) begin
          if (op == 4'd2) begin                  // program load: the whole page
            xfer(quad ? 8'h32 : 8'h02, 2'd2, 24'd0, 1'b0, D_OUT, 13'(HALF), quad, T_BUF);
            os <= O_EXEC;
          end else begin                          // erase
            xfer(8'hD8, 2'd3, {6'd0, prow}, 1'b0, D_NONE, 13'd0, 1'b0, T_REG);
            os <= O_POLL;
          end
        end
        O_EXEC: if (!t_busy && !t_go) begin
          xfer(8'h10, 2'd3, {6'd0, prow}, 1'b0, D_NONE, 13'd0, 1'b0, T_REG);
          os <= O_POLL; wt <= 32'(T_WAIT);
        end
        O_POLL: if (!t_busy && !t_go) begin       // GET FEATURE C0h
          xfer(8'h0F, 2'd1, 24'h0000C0, 1'b0, D_IN, 13'd1, 1'b0, T_REG);
          os <= O_POLLW;
        end
        O_POLLW: if (!t_busy && !t_go) begin
          if (f_got[0]) begin                     // OIP: still busy
            if (wt == 0) begin tmo <= 1'b1; fail <= 1'b1; os <= O_DONE; end
            else os <= O_POLL;
          end else begin
            sr <= f_got;
            if (op == 4'd1) begin
              // the worse of the two halves: uncorrectable, then above the
              // threshold, then corrected
              if (f_got[5:4] == 2'b10 || eccs[1:0] == 2'b10) eccs <= 4'b0010;
              else if (f_got[5:4] == 2'b11 || eccs[1:0] == 2'b11) eccs <= 4'b0011;
              else eccs <= {2'b00, f_got[5:4] | eccs[1:0]};
              xfer(quad ? 8'h6B : 8'h0B, 2'd2, 24'd0, 1'b1, D_IN, 13'(HALF), quad, T_BUF);
              os <= O_CACHE;
            end else if ((op == 4'd2 && f_got[3]) || (op == 4'd3 && f_got[2])) begin
              fail <= 1'b1; os <= O_DONE;
            end else if ((op == 4'd2 || op == 4'd3) && !hf) begin
              hf <= 1'b1; os <= O_WREN;            // the pair's second block
            end else os <= O_DONE;
          end
        end
        O_CACHE: if (!t_busy && !t_go) begin
          if (!hf) begin hf <= 1'b1; os <= O_WREN; end
          else os <= O_DONE;
        end
        O_DONE: if (!t_busy && !t_go) begin
          busy <= 1'b0; done <= 1'b1; os <= O_IDLE;
        end
        default: os <= O_IDLE;
      endcase

      // ---- SPI engine ----
      case (xs)
        X_IDLE: if (t_go) begin
          t_busy <= 1'b1; csn <= 1'b0; sck <= 1'b0;
          ph <= 3'd0; ai <= 2'd0; bi <= '0; sh_o <= t_cmd; q_now <= 1'b0; units <= 4'd8;
          hc <= div; half <= 1'b0; xs <= X_CS;
          nx_ok <= 1'b0; e_a <= hw(hf, 13'd0);   // program: fetch word 0
        end
        X_CS: begin                               // CS# low, first bit out
          if (!nx_ok) begin nx_ok <= 1'b1; end    // (m_q valid a cycle after e_a)
          drive();
          xs <= X_BIT;
        end
        X_BIT: begin
          if (bi == 13'd0 && ph == 3'd0 && !half && hc == div) nx_w <= m_q;
          if (hc != 8'd0) hc <= hc - 8'd1;
          else begin
            hc <= div;
            if (!half) begin                      // rising edge
              sck <= 1'b1; half <= 1'b1;
              if (!late && ph == 3'd3 && t_dir == D_IN)
                sh_i <= q_now ? {sh_i[3:0], nand_io_i} : {sh_i[6:0], nand_io_i[1]};
            end else begin                        // falling edge: next unit
              sck <= 1'b0; half <= 1'b0;
              if (late && ph == 3'd3 && t_dir == D_IN)
                sh_i <= q_now ? {sh_i[3:0], nand_io_i} : {sh_i[6:0], nand_io_i[1]};
              if (units != 4'd1) begin
                units <= units - 4'd1;
                if (!q_now) sh_o <= {sh_o[6:0], 1'b0};
                // next bit on the lines
                if (ph == 3'd3 && t_dir == D_IN) ;
                else if (q_now) io_o <= sh_o[3:0];
                else io_o <= {2'b11, 1'b0, sh_o[6]};
              end else begin
                // byte finished: store it, pick the next one
                logic [7:0] got;
                logic [2:0] np;
                logic [1:0] na;
                logic [12:0] nb;
                got = late ? (q_now ? {sh_i[3:0], nand_io_i} : {sh_i[6:0], nand_io_i[1]}) : sh_i;
                np = ph; na = ai; nb = bi;
                if (ph == 3'd3) begin
                  if (t_dir == D_IN) begin
                    if (t_dst == T_REG) begin
                      if (t_cmd == 8'h9F) begin if (bi == 13'd0) id_m <= got; else id_d <= got; end
                      else f_got <= got;
                    end else begin
                      if (bi[1:0] == 2'd3) begin
                        e_a <= hw(hf, bi >> 2); e_wd <= {got, in_w[31:8]}; e_we <= 4'b1111;
                      end
                      in_w <= {got, in_w[31:8]};
                    end
                  end else if (t_dst == T_BUF && bi[1:0] == 2'd3) begin
                    nx_w <= m_q;                    // the word fetched during this one
                  end
                  nb = bi + 13'd1;
                end else if (ph == 3'd1) begin
                  na = ai + 2'd1;
                end
                // advance the phase
                if (ph == 3'd0)      np = (t_nab != 2'd0) ? 3'd1 : t_dum ? 3'd2 : 3'd3;
                else if (ph == 3'd1) np = (na != t_nab) ? 3'd1 : t_dum ? 3'd2 : 3'd3;
                else if (ph == 3'd2) np = 3'd3;
                ph <= np; ai <= na; bi <= nb;
                if (np == 3'd3 && (t_dir == D_NONE || nb == t_len)) begin
                  csn <= 1'b1; io_oe <= 4'b1100; io_o <= 4'b1100;
                  hc <= 8'd7; xs <= X_GAP;          // CS# high at least 8 cycles
                end else begin
                  logic [7:0] ob;
                  logic       qn;
                  qn = np == 3'd3 && t_quad;
                  ob = out_byte(np, na, nb[1:0]);
                  q_now <= qn; units <= qn ? 4'd2 : 4'd8; sh_o <= ob;
                  // program: fetch the word after this one while it goes out
                  if (np == 3'd3 && t_dir == D_OUT && t_dst == T_BUF && nb[1:0] == 2'd0)
                    e_a <= hw(hf, (nb >> 2) + 13'd1);
                  if (np == 3'd3 && t_dir == D_IN) begin
                    io_oe <= qn ? 4'b0000 : 4'b1101; io_o <= 4'b1100;
                  end else if (qn) begin
                    io_oe <= 4'b1111; io_o <= ob[7:4];
                  end else begin
                    io_oe <= 4'b1101; io_o <= {2'b11, 1'b0, ob[7]};
                  end
                end
              end
            end
          end
        end
        X_GAP: if (hc != 8'd0) hc <= hc - 8'd1;
               else begin t_busy <= 1'b0; xs <= X_IDLE; end
        default: xs <= X_IDLE;
      endcase
    end
  end
endmodule
`default_nettype wire
