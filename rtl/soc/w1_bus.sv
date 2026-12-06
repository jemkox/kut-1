// w1_bus.sv — Watch 1 Wishbone interconnect (contract §3, §4).
// Masters: M0 = CPU (caches), M1 = display DMA (read-only). M1 wins a tie; the
// winner keeps the bus until it drops CYC, so a burst (≤ 8 beats) is never
// split and the bus is re-arbitrated after every burst.
// Decoding follows the frozen memory map. An address outside every
// implemented region gets ERR one cycle later; a slave that answers neither
// ACK nor ERR within 1024 cycles gets ERR from the watchdog, which also pulses
// `timeout` (SYSCTL.BUS_TIMEOUT).
`default_nettype none
module w1_bus #(
  parameter logic [31:0] RAM_BYTES = 32'h0200_0000,  // populated RAM (sandbox: 32 MB)
  parameter int          NS        = 11               // slaves, in the order below
) (
  input  logic        clk,
  input  logic        rst,
  // M0: CPU
  input  logic        m0_cyc, m0_stb, m0_we,
  input  logic [31:0] m0_adr, m0_dat,
  input  logic [3:0]  m0_sel,
  input  logic [2:0]  m0_cti,
  output logic        m0_ack, m0_err,
  output logic [31:0] m0_dat_r,
  // M1: display DMA
  input  logic        m1_cyc, m1_stb, m1_we,
  input  logic [31:0] m1_adr, m1_dat,
  input  logic [3:0]  m1_sel,
  input  logic [2:0]  m1_cti,
  output logic        m1_ack, m1_err,
  output logic [31:0] m1_dat_r,
  // shared slave request
  output logic [31:0] s_adr, s_dat_w,
  output logic        s_we,
  output logic [3:0]  s_sel,
  output logic [2:0]  s_cti,
  output logic [NS-1:0] s_stb,              // CYC & STB per slave
  input  logic [NS-1:0] s_ack, s_err,
  input  logic [NS-1:0][31:0] s_dat_r,
  output logic        timeout
);
  // slave indices (w1_soc connects them in this order)
  localparam int S_ROM = 0, S_RAM = 1, S_CLINT = 2, S_PLIC = 3,
                 S_UART0 = 4, S_UART1 = 5, S_DMA = 6, S_SYSCTL = 7, S_GFX = 8, S_NAND = 9, S_FBQ = 10;

  function automatic int decode(input logic [31:0] a);
    if (a[31:14] == 18'h0004 && a[13:12] != 2'b11)
                                               decode = S_ROM;     // 0x0001_0000, 12 KB of 16
    else if (a[31:27] == 5'b10000 && {5'b0, a[26:0]} < RAM_BYTES)
                                               decode = S_RAM;     // 0x8000_0000
    else if (a[31:16] == 16'h0200)             decode = S_CLINT;   // 64 KB
    else if (a[31:26] == 6'b000011)            decode = S_PLIC;    // 0x0C00_0000, 64 MB
    else if (a[31:12] == 20'h10000)            decode = S_UART0;
    else if (a[31:12] == 20'h10001)            decode = S_UART1;
    else if (a[31:12] == 20'h10002)            decode = S_DMA;
    else if (a[31:12] == 20'h10005)            decode = S_SYSCTL;
    else if (a[31:12] == 20'h10006 || a[31:18] == 14'h0440)
                                               decode = S_GFX;     // registers, GFX_VRAM
    else if (a[31:12] == 20'h10003 || a[31:12] == 20'h10008)
                                               decode = S_NAND;    // NAND_CTRL, NAND_BUF
    else if (a[31:12] == 20'h10007)            decode = S_FBQ;     // DISP_QSPI
    else                                       decode = -1;
  endfunction

  // ---- arbitration ----
  // The grant is a register: a master's CYC never steers the bus in the
  // cycle it rises (M1's would otherwise reach the CPU's load path through
  // the address mux and decode). The owner keeps the bus while its CYC is
  // up; on an idle cycle the grant goes to M1 if it is asking, else to M0,
  // so a master that is not granted waits one cycle.
  logic locked, owner_q, owner;           // owner: 1 = M1 (DMA)
  logic cyc, stb;
  assign owner = owner_q;
  always_ff @(posedge clk) begin
    if (rst) begin locked <= 1'b0; owner_q <= 1'b0; end
    else begin
      locked <= cyc;
      if (!cyc) owner_q <= m1_cyc;
    end
  end

  assign cyc     = owner ? m1_cyc : m0_cyc;
  assign stb     = owner ? m1_stb : m0_stb;
  assign s_adr   = owner ? m1_adr : m0_adr;
  assign s_dat_w = owner ? m1_dat : m0_dat;
  assign s_we    = owner ? m1_we  : m0_we;
  assign s_sel   = owner ? m1_sel : m0_sel;
  assign s_cti   = owner ? m1_cti : m0_cti;

  int sel_i;
  assign sel_i = decode(s_adr);
  always_comb
    for (int i = 0; i < NS; i++) s_stb[i] = cyc && stb && sel_i == i;

  // ---- unmapped addresses and the watchdog ----
  logic        err_q;
  logic [9:0]  wd;
  logic        wd_err;
  // the watchdog's ERR is registered too (set as the count reaches 1023 with
  // no response), so a master's CYC does not run through to the ERR it gets
  always_ff @(posedge clk) begin
    if (rst || !(cyc && stb)) begin
      err_q <= 1'b0; wd <= 10'd0; wd_err <= 1'b0;
    end else begin
      err_q <= sel_i < 0 && !err_q;
      if (|s_ack || |s_err || err_q) wd <= 10'd0;
      else wd <= wd + 10'd1;
      wd_err <= wd == 10'd1022 && !(|s_ack || |s_err || err_q);
    end
  end
  assign timeout = wd_err;

  // responses come at least a cycle after the request: route them with the
  // slave index registered from the request (no address decode on the way back)
  logic [NS-1:0] sel_q;
  always_ff @(posedge clk) sel_q <= s_stb;
  logic        ack, err;
  logic [31:0] dat;
  always_comb begin
    ack = 1'b0; err = err_q || wd_err; dat = 32'h0;
    for (int i = 0; i < NS; i++)
      if (sel_q[i]) begin ack = s_ack[i]; err = err || s_err[i]; dat = s_dat_r[i]; end
  end
  // the bus is locked by the time a response comes: route it with the
  // registered owner, so no master's CYC reaches another master's ACK
  assign m0_ack = locked && !owner_q && ack;  assign m0_err = locked && !owner_q && err;
  assign m1_ack = locked &&  owner_q && ack;  assign m1_err = locked &&  owner_q && err;
  assign m0_dat_r = dat;  assign m1_dat_r = dat;
endmodule
`default_nettype wire
