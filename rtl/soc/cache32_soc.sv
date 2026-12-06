// cache32_soc.sv — `cache32` for the Watch 1 SoC (SOC builds): I$ + D$ with
// uncached I/O (dcache SOC=1), behind wb_arb2, with the Wishbone master
// brought out to w1_bus. Every peripheral (UARTs, CLINT, PLIC, SYSCTL, DMA) is
// a bus slave, so nothing is special-cased here. Programs come from the boot
// ROM / RAM images, so the loader port is unused.
`default_nettype none
/* verilator lint_off DECLFILENAME */
module cache32 (
/* verilator lint_on DECLFILENAME */
  input  logic        clk,
  input  logic        reset,
  input  logic        halt,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic        lwe,
  input  logic [31:0] lwa,
  input  logic [31:0] lwd,
  input  logic [31:0] clint_ld_in,
  /* verilator lint_on UNUSEDSIGNAL */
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
  output logic [31:0] ld_raw,
  output logic        mem_ready,
  output logic        clint_commit,
  // SoC bus
  output logic        wb_cyc, wb_stb, wb_we,
  output logic [31:0] wb_adr, wb_dat_o,
  output logic [3:0]  wb_sel,
  output logic [2:0]  wb_cti,
  input  logic        wb_ack, wb_err,
  input  logic [31:0] wb_dat_i,
  output logic        dc_busy               // D$ is working on the EX instruction
);
  logic dreq;
  assign dreq = idex_valid && (idex_ld || idex_st) && !reset && !halt;
  assign clint_commit = 1'b0;

  logic        d_ready, inv_req, wbuf_empty;
  logic [31:0] inv_addr;
  logic        i_cyc, i_stb, i_ack, i_err;
  logic [31:0] i_adr;
  logic [2:0]  i_cti;
  logic        d_cyc, d_stb, d_we, d_ack, d_err;
  logic [31:0] d_adr, d_dat;
  logic [3:0]  d_sel;
  logic [2:0]  d_cti;
  /* verilator lint_off UNUSEDSIGNAL */
  logic        i_refill, d_refill, sc_ok;
  /* verilator lint_on UNUSEDSIGNAL */

  icache IC(.clk(clk), .reset(reset), .halt(halt), .flush_all(1'b0),
            .pc_if(pc_if), .fetch_insn(fetch_insn), .fetch_ready(fetch_ready),
            .inv_req(inv_req), .inv_addr(inv_addr), .wbuf_empty(wbuf_empty),
            .refill_start(i_refill),
            .wb_cyc(i_cyc), .wb_stb(i_stb), .wb_adr(i_adr), .wb_cti(i_cti),
            .wb_ack(i_ack), .wb_err(i_err), .wb_dat_i(wb_dat_i));

  dcache #(.SOC(1'b1)) DC(.clk(clk), .reset(reset), .flush_all(1'b0),
            .dreq(dreq), .ld(idex_ld), .st(idex_st), .ea(ea), .sd_raw(sd_raw),
            .ssz(ssz), .ld_f3(ld_f3),
            .amo_v(1'b0), .amo_lr(1'b0), .amo_sc(1'b0), .amo_new(32'h0),
            .amo_sc_ok(sc_ok), .ld_raw(ld_raw), .ready(d_ready), .busy(dc_busy),
            .inv_req(inv_req), .inv_addr(inv_addr), .wbuf_empty(wbuf_empty),
            .refill_start(d_refill),
            .wb_cyc(d_cyc), .wb_stb(d_stb), .wb_we(d_we), .wb_adr(d_adr), .wb_dat_o(d_dat),
            .wb_sel(d_sel), .wb_cti(d_cti), .wb_ack(d_ack), .wb_err(d_err), .wb_dat_i(wb_dat_i));

  wb_arb2 ARB(.clk(clk), .reset(reset),
              .m0_cyc(i_cyc), .m0_stb(i_stb), .m0_adr(i_adr), .m0_cti(i_cti),
              .m0_ack(i_ack), .m0_err(i_err),
              .m1_cyc(d_cyc), .m1_stb(d_stb), .m1_we(d_we), .m1_adr(d_adr), .m1_dat(d_dat),
              .m1_sel(d_sel), .m1_cti(d_cti), .m1_ack(d_ack), .m1_err(d_err),
              .s_cyc(wb_cyc), .s_stb(wb_stb), .s_we(wb_we), .s_adr(wb_adr), .s_dat(wb_dat_o),
              .s_sel(wb_sel), .s_cti(wb_cti), .s_ack(wb_ack), .s_err(wb_err));

  assign mem_ready = (reset || halt) ? 1'b1 : (!dreq || d_ready);
endmodule
`default_nettype wire
