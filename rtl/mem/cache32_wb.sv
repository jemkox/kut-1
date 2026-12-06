// cache32_wb.sv — drop-in `cache32` built from the real memory system:
// icache + dcache -> wb_arb2 -> Wishbone RAM slave. Selected with MEM=wb.
//
// The RAM slave stands in for the SDRAM/PSRAM controller: CACHE_LAT-1 wait
// states before the first beat, then one beat per cycle in a burst. Its array
// is called `rw` like cache32's, so the testbenches that peek into T.MM.rw
// keep working. MMIO the old model handled here stays here: UART stores are
// dropped (the testbench prints them from the commit trace), CLINT answers in
// the same cycle, and the Doom key FIFO reads key_in.
`default_nettype none
/* verilator lint_off DECLFILENAME */
module cache32 (
/* verilator lint_on DECLFILENAME */
  input  logic        clk,
  input  logic        reset,
  input  logic        halt,
  input  logic        lwe,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] lwa,               // byte address, masked to the RAM size
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] lwd,
`ifdef DOOM_BIG
  input  logic        dbg_re,
  input  logic [31:0] dbg_ra,
  output logic [31:0] dbg_rd,
`endif
  input  logic [31:0] pc_if,
  output logic [31:0] fetch_insn,
  output logic        fetch_ready,
  input  logic        idex_valid,
  input  logic        idex_ld,
  input  logic        idex_st,
  input  logic [31:0] ea,
  input  logic [31:0] sd_raw,
  input  logic [1:0]  ssz,
  input  logic [2:0]  ld_f3,
`ifndef FPGA
  input  logic        amo_v, amo_lr, amo_sc,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [4:0]  amo5,                 // the op itself is applied in top_pipe
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] amo_new,
  output logic        amo_sc_ok,
`endif
  output logic [31:0] ld_raw,
`ifdef DOOM_BIG
  input  logic [31:0] key_in,
  output logic        key_hit,
  output logic [31:0] stat_icm,
  output logic [31:0] stat_dcm,
`endif
  output logic        mem_ready,
  output logic        clint_commit,
  input  logic [31:0] clint_ld_in
`ifdef LINUX
 ,input  logic        uart_rx_ready,
  input  logic [7:0]  uart_rx_in,
  output logic        uart_tx_valid,
  output logic [7:0]  uart_tx_out,
  output logic        uart_rx_pending,
  output logic        uart_tx_ready
`endif
);
`ifdef CACHE_LAT
  localparam int LAT = `CACHE_LAT;
`else
  localparam int LAT = 1;
`endif
`ifdef SYNTHESIS
  localparam int BACK_WORDS = 4096;         // 16 KB of block RAM for timing runs
`elsif SMALL_CACHE
  localparam int BACK_WORDS = 16;
`elsif DOOM_BIG
  localparam int BACK_WORDS = 8 * 1024 * 1024;
`elsif LINUX
  localparam int BACK_WORDS = 16 * 1024 * 1024; // 64 MB at 0x8000_0000 (riscof)
`else
  localparam int BACK_WORDS = 65536;
`endif
`ifdef DOOM_BIG
  localparam logic [31:0] UART_ADDR = 32'h1FF0_0000;
  localparam logic [31:0] KEY_ADDR  = 32'h1FF0_0008;
`else
  localparam logic [31:0] UART_ADDR = 32'h1000_0000;
`endif
  localparam int BW = $clog2(BACK_WORDS);

  (* ram_style = "block" *) logic [31:0] rw [0:BACK_WORDS-1];
`ifdef FPGA_PROG_HEX
  initial $readmemh(`FPGA_PROG_HEX, rw);    // optional boot image (word hex)
`endif

  // ---- request decode ----
  logic dreq, uart_store, clint_match, clint_load, io_now, d_req;
  assign dreq        = idex_valid && (idex_ld || idex_st) && !reset && !halt && !lwe;
  assign uart_store  = dreq && idex_st && ea == UART_ADDR;
  assign clint_match = dreq && ea[31:16] == 16'h0200;
  assign clint_load  = clint_match && idex_ld;
`ifdef LINUX
  // Linux platform, reduced: RAM aliases every address (no separate low
  // window), a 16550 that only transmits and reports LSR = 0x60, PLIC reads 0.
  logic uart_page, plic_page;
  assign uart_page = dreq && ea[31:12] == 20'h10000;
  assign plic_page = dreq && ea[31:12] == 20'h0C000;
  assign io_now    = uart_page || plic_page || clint_match;
  assign uart_tx_valid   = uart_page && idex_st && ea[11:0] == 12'h000;
  assign uart_tx_out     = sd_raw[7:0];
  assign uart_tx_ready   = 1'b1;
  assign uart_rx_pending = 1'b0;
  /* verilator lint_off UNUSEDSIGNAL */
  logic unused_rx;
  assign unused_rx = uart_rx_ready ^ (^uart_rx_in) ^ uart_store;
  /* verilator lint_on UNUSEDSIGNAL */
`elsif DOOM_BIG
  logic key_load, key_store;
  assign key_load  = dreq && idex_ld && ea == KEY_ADDR;
  assign key_store = dreq && idex_st && ea == KEY_ADDR;
  assign io_now    = uart_store || clint_match || key_load || key_store;
  assign key_hit   = key_load;
`else
  assign io_now    = uart_store || clint_match;
`endif
  assign d_req = dreq && !io_now;

  logic amo_v_i, amo_lr_i, amo_sc_i, sc_ok_i;
  logic [31:0] amo_new_i;
`ifndef FPGA
  assign amo_v_i = amo_v; assign amo_lr_i = amo_lr; assign amo_sc_i = amo_sc;
  assign amo_new_i = amo_new;
  assign amo_sc_ok = sc_ok_i;
`else
  assign amo_v_i = 1'b0; assign amo_lr_i = 1'b0; assign amo_sc_i = 1'b0;
  assign amo_new_i = 32'h0;
  /* verilator lint_off UNUSEDSIGNAL */
  logic unused_sc;
  assign unused_sc = sc_ok_i;
  /* verilator lint_on UNUSEDSIGNAL */
`endif

  // ---- caches ----
  logic        d_ready, inv_req, wbuf_empty, i_refill, d_refill;
  logic [31:0] inv_addr, d_ld_raw;
  logic        i_cyc, i_stb, i_ack;
  logic [31:0] i_adr;
  logic [2:0]  i_cti;
  logic        d_cyc, d_stb, d_we, d_ack;
  logic [31:0] d_adr, d_dat;
  logic [3:0]  d_sel;
  logic [2:0]  d_cti;
  logic        s_cyc, s_stb, s_we, s_ack;
  /* verilator lint_off UNUSEDSIGNAL */
  logic [31:0] s_adr;                       // masked to the RAM size
  /* verilator lint_on UNUSEDSIGNAL */
  logic [31:0] s_dat_w, s_dat_r;
  logic [3:0]  s_sel;
  logic [2:0]  s_cti;

  icache IC(.clk(clk), .reset(reset), .halt(halt), .flush_all(lwe),
            .pc_if(pc_if), .fetch_insn(fetch_insn), .fetch_ready(fetch_ready),
            .inv_req(inv_req), .inv_addr(inv_addr), .wbuf_empty(wbuf_empty),
            .refill_start(i_refill),
            .wb_cyc(i_cyc), .wb_stb(i_stb), .wb_adr(i_adr), .wb_cti(i_cti),
            .wb_ack(i_ack), .wb_err(1'b0), .wb_dat_i(s_dat_r));

  /* verilator lint_off PINCONNECTEMPTY */
  dcache DC(.clk(clk), .reset(reset), .flush_all(lwe),
            .dreq(d_req), .ld(idex_ld), .st(idex_st), .ea(ea), .sd_raw(sd_raw),
            .ssz(ssz), .ld_f3(ld_f3),
            .amo_v(amo_v_i), .amo_lr(amo_lr_i), .amo_sc(amo_sc_i), .amo_new(amo_new_i),
            .amo_sc_ok(sc_ok_i), .ld_raw(d_ld_raw), .ready(d_ready), .busy(),
            .inv_req(inv_req), .inv_addr(inv_addr), .wbuf_empty(wbuf_empty),
            .refill_start(d_refill),
            .wb_cyc(d_cyc), .wb_stb(d_stb), .wb_we(d_we), .wb_adr(d_adr), .wb_dat_o(d_dat),
            .wb_sel(d_sel), .wb_cti(d_cti), .wb_ack(d_ack), .wb_err(1'b0), .wb_dat_i(s_dat_r));
  /* verilator lint_on PINCONNECTEMPTY */

  /* verilator lint_off PINCONNECTEMPTY */
  wb_arb2 ARB(.clk(clk), .reset(reset),
              .m0_cyc(i_cyc), .m0_stb(i_stb), .m0_adr(i_adr), .m0_cti(i_cti), .m0_ack(i_ack), .m0_err(),
              .m1_cyc(d_cyc), .m1_stb(d_stb), .m1_we(d_we), .m1_adr(d_adr), .m1_dat(d_dat),
              .m1_sel(d_sel), .m1_cti(d_cti), .m1_ack(d_ack), .m1_err(),
              .s_cyc(s_cyc), .s_stb(s_stb), .s_we(s_we), .s_adr(s_adr), .s_dat(s_dat_w),
              .s_sel(s_sel), .s_cti(s_cti), .s_ack(s_ack), .s_err(1'b0));
  /* verilator lint_on PINCONNECTEMPTY */

  // ---- CPU answer ----
  assign mem_ready = (reset || halt) ? 1'b1 : (!dreq || io_now || d_ready);
  assign clint_commit = clint_match && idex_st;
  always_comb begin
    ld_raw = d_ld_raw;
    if (clint_load) ld_raw = clint_ld_in;
`ifdef LINUX
    if (uart_page) ld_raw = (ea[11:0] == 12'h005) ? 32'h60 : 32'h0;
    if (plic_page) ld_raw = 32'h0;
`endif
`ifdef DOOM_BIG
    if (key_load) ld_raw = key_in;
`endif
  end

  // ---- Wishbone RAM slave (registered ACK) ----
  // First beat after LAT-1 wait cycles; a linear burst (CTI 010) then acks
  // every cycle from its own address counter and stops after the beat the
  // master marks with CTI 111.
  // One read port and one byte-masked write port, so it maps to block RAM.
  logic          burst, ram_re, ram_we;
  logic [7:0]    wcnt;
  logic [BW-1:0] badr, sw, ram_ra;
  logic          first;
  assign sw     = s_adr[BW+1:2];
  assign first  = s_cyc && s_stb && !reset && !burst && !s_ack && wcnt == 8'(LAT - 1);
  assign ram_we = first && s_we;
  assign ram_re = (first && !s_we) || (s_cyc && s_stb && !reset && burst && !(s_ack && s_cti == 3'b111));
  assign ram_ra = burst ? badr : sw;

  always_ff @(posedge clk) begin
    if (ram_re) s_dat_r <= rw[ram_ra];
    if (ram_we) begin
      if (s_sel[0]) rw[sw][7:0]   <= s_dat_w[7:0];
      if (s_sel[1]) rw[sw][15:8]  <= s_dat_w[15:8];
      if (s_sel[2]) rw[sw][23:16] <= s_dat_w[23:16];
      if (s_sel[3]) rw[sw][31:24] <= s_dat_w[31:24];
    end
  end

  always_ff @(posedge clk) begin
    s_ack <= ram_re || ram_we;
    if (reset || !(s_cyc && s_stb)) begin
      burst <= 1'b0; wcnt <= 8'd0;
    end else if (burst) begin
      if (ram_re) badr <= badr + 1'b1;
      else burst <= 1'b0;
    end else if (!s_ack) begin
      if (first) begin
        wcnt <= 8'd0;
        if (!s_we && s_cti == 3'b010) begin burst <= 1'b1; badr <= sw + 1'b1; end
      end else wcnt <= wcnt + 8'd1;
    end
  end

`ifndef SYNTHESIS
  // program loader (simulation): byte-addressed word write, may straddle two words
  logic [31:0]   lmask;
  logic [BW-1:0] lw0;
  assign lw0   = lwa[BW+1:2];
  assign lmask = 32'hFFFF_FFFF << {lwa[1:0], 3'b000};
  always_ff @(posedge clk) begin
    if (lwe) begin
      rw[lw0] <= (rw[lw0] & ~lmask) | (lwd << {lwa[1:0], 3'b000});
      if (lwa[1:0] != 2'b00)
        rw[lw0 + 1'b1] <= (rw[lw0 + 1'b1] & lmask) | (lwd >> {3'd4 - {1'b0, lwa[1:0]}, 3'b000});
    end
  end
`else
  /* verilator lint_off UNUSEDSIGNAL */
  logic unused_lw;
  assign unused_lw = ^{lwa, lwd};
  /* verilator lint_on UNUSEDSIGNAL */
`endif

`ifdef DOOM_BIG
  // debug word readback straight from RAM (C++ testbench, byte address)
  /* verilator lint_off UNUSEDSIGNAL */
  function automatic logic [31:0] rbwb(input logic [31:0] a);
    logic [BW-1:0] w;
    w = a[BW+1:2];
    if (a[1:0] == 2'b00) rbwb = rw[w];
    else rbwb = (rw[w] >> {a[1:0], 3'b000}) | (rw[w + 1'b1] << {3'd4 - {1'b0, a[1:0]}, 3'b000});
  endfunction
  /* verilator lint_on UNUSEDSIGNAL */
  assign dbg_rd = dbg_re ? rbwb(dbg_ra) : 32'h0;

  always_ff @(posedge clk) begin
    if (reset) begin stat_icm <= 32'd0; stat_dcm <= 32'd0; end
    else begin
      if (i_refill) stat_icm <= stat_icm + 32'd1;
      if (d_refill) stat_dcm <= stat_dcm + 32'd1;
    end
  end
`else
  /* verilator lint_off UNUSEDSIGNAL */
  logic unused_ok;
  assign unused_ok = i_refill ^ d_refill;
  /* verilator lint_on UNUSEDSIGNAL */
`endif
endmodule
`default_nettype wire
