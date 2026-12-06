// icache.sv — direct-mapped instruction cache, 32-byte lines, refilled with an
// 8-beat Wishbone burst. Two-cycle handshake like cache32_fpga: the word read
// in cycle n (address `issue`) is checked against pc_if in cycle n+1; on a hit
// the next sequential word is read straight away, so straight-line code
// fetches one instruction per cycle.
// Stores invalidate a matching line (inv_req) so self-modifying code and
// program loading stay coherent; a refill waits for the data cache's write
// buffer to drain so it never reads code that is still being written.
`default_nettype none
module icache #(
  parameter int LINES = 256                 // 256 x 32 B = 8 KB
) (
  input  logic        clk,
  input  logic        reset,
  input  logic        halt,
  input  logic        flush_all,            // program load: drop every line
  input  logic [31:0] pc_if,
  output logic [31:0] fetch_insn,
  output logic        fetch_ready,
  input  logic        inv_req,              // a store wrote inv_addr
  input  logic [31:0] inv_addr,
  input  logic        wbuf_empty,           // data-cache write buffer drained
  output logic        refill_start,         // pulse: a miss began a refill
  // Wishbone master (read-only bursts)
  output logic        wb_cyc,
  output logic        wb_stb,
  output logic [31:0] wb_adr,
  output logic [2:0]  wb_cti,
  input  logic        wb_ack,
  input  logic        wb_err,               // refill failed: the line answers 0 (illegal)
  input  logic [31:0] wb_dat_i
);
  localparam int IW = $clog2(LINES);
  localparam int TW = 32 - IW - 5;

  logic [31:0]   data [0:LINES*8-1];
  logic [TW-1:0] tags [0:LINES-1];
  logic [LINES-1:0] valid;

  logic [31:0]   rd_pc, rd_word;
  logic [TW-1:0] rd_tag;
  logic          rd_v;
  logic          refill, stale;
  logic [2:0]    beat;
  logic [IW-1:0] fill_idx;
  logic [TW-1:0] fill_tag;
  logic          inv_q;
  /* verilator lint_off UNUSEDSIGNAL */
  logic [31:0]   inv_addr_q;
  /* verilator lint_on UNUSEDSIGNAL */
  logic [TW-1:0] inv_tag_rd;

  logic [IW-1:0] rd_idx;
  logic          tag_ok, hit, miss, inv_same;
  logic [31:0]   issue;
  assign rd_idx = rd_pc[IW+4:5];
  // a store to this line last cycle: its valid bit clears only at the end of
  // this cycle, so the word just read may be stale - treat it as a miss
  assign inv_same = inv_q && inv_addr_q[31:5] == rd_pc[31:5];
  assign tag_ok = valid[rd_idx] && rd_tag == rd_pc[31:IW+5] && !inv_same;
  // a line whose refill got a bus error returns 0 (an illegal instruction),
  // so fetching from an unmapped address traps instead of hanging
  logic          err_v;
  logic [26:0]   err_line;
  logic          err_hit;
  assign err_hit = err_v && rd_pc[31:5] == err_line;
  assign hit    = !refill && rd_v && rd_pc == pc_if && (tag_ok || err_hit);
  assign miss   = !refill && rd_v && rd_pc == pc_if && !tag_ok && !err_hit;
  assign issue  = hit ? pc_if + 32'd4 : pc_if;

  assign fetch_ready = (reset || halt) ? 1'b1 : hit;
  assign fetch_insn  = err_hit ? 32'h0 : rd_word;              // valid when fetch_ready; ungated so the
                                             // register-file address comes straight from RAM

  // invalidation, one cycle after the store: compare the stored line's tag
  logic inv_match;
  assign inv_match = inv_q && inv_tag_rd == inv_addr_q[31:IW+5];

  always_ff @(posedge clk) begin
    // array reads (block RAM, synchronous)
    rd_word    <= data[issue[IW+4:2]];
    rd_tag     <= tags[issue[IW+4:5]];
    inv_tag_rd <= tags[inv_addr[IW+4:5]];
    rd_pc      <= issue;
    inv_q      <= inv_req;
    inv_addr_q <= inv_addr;
    refill_start <= 1'b0;

    if (reset || flush_all) begin
      valid  <= '0;
      rd_v   <= 1'b0;
      err_v  <= 1'b0;
      refill <= 1'b0;
      wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_cti <= 3'b000;
    end else begin
      rd_v <= !refill;
      if (inv_match) valid[inv_addr_q[IW+4:5]] <= 1'b0;

      if (miss && !halt && wbuf_empty) begin
        refill   <= 1'b1;
        stale    <= 1'b0;
        beat     <= 3'd0;
        fill_idx <= rd_idx;
        fill_tag <= rd_pc[31:IW+5];
        wb_adr   <= {rd_pc[31:5], 5'b00000};
        wb_cyc   <= 1'b1; wb_stb <= 1'b1; wb_cti <= 3'b010;
        refill_start <= 1'b1;
      end else if (refill) begin
        // a store into the line being filled makes the fill stale
        if (inv_q && inv_addr_q[31:5] == {fill_tag, fill_idx}) stale <= 1'b1;
        if (wb_err) begin
          wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_cti <= 3'b000;
          refill <= 1'b0; rd_v <= 1'b0;
          err_v <= 1'b1; err_line <= {fill_tag, fill_idx};
        end else if (wb_ack) begin
          data[{fill_idx, beat}] <= wb_dat_i;
          beat   <= beat + 3'd1;
          wb_adr <= wb_adr + 32'd4;
          if (beat == 3'd6) wb_cti <= 3'b111;
          if (beat == 3'd7) begin
            wb_cyc <= 1'b0; wb_stb <= 1'b0; wb_cti <= 3'b000;
            refill <= 1'b0;
            rd_v   <= 1'b0;                 // next cycle re-reads the filled word
            tags[fill_idx] <= fill_tag;
            valid[fill_idx] <= !stale && !(inv_q && inv_addr_q[31:5] == {fill_tag, fill_idx});
          end
        end
      end
    end
  end
endmodule
`default_nettype wire
