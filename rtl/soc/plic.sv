// plic.sv — PLIC at 0x0C00_0000 (contract §6), riscv,plic0 layout, sources
// 1..7 level-triggered, one context (hart 0 M-mode -> MEIP).
//   +0x000004*id  priority[id] (3 bits, 0 = never)
//   +0x001000     pending (RO)
//   +0x002000     enable, context 0
//   +0x200000     threshold, context 0
//   +0x200004     claim (read) / complete (write), context 0
// Gateway: a high source sets its pending bit unless that source is being
// serviced (claimed, not yet completed).
`default_nettype none
module plic #(
  parameter int NSRC = 7
) (
  input  logic        clk,
  input  logic        rst,
  input  logic        stb, we,
  /* verilator lint_off UNUSEDSIGNAL */
  input  logic [31:0] adr,
  input  logic [3:0]  sel,
  /* verilator lint_on UNUSEDSIGNAL */
  input  logic [31:0] dat_w,
  output logic        ack,
  output logic [31:0] dat_r,
  input  logic [NSRC:1] src,
  output logic        meip
);
  logic [2:0]      prio [1:NSRC];
  logic [NSRC:1]   pending, enable, active;
  logic [2:0]      threshold;
  logic [25:0]     off;
  assign off = adr[25:0];

  logic rd_claim, wr;
  assign wr       = stb && we && !ack;
  assign rd_claim = stb && !we && !ack && off == 26'h200004;

  // best pending+enabled source (lowest id wins a tie), registered: MEIP and
  // the claim value lag the pending bits by a cycle
  logic [4:0] best, best_c;
  logic [2:0] best_p, best_pc;
  // tournament tree over 8 slots (slot 0 never wins): 3 compare levels
  // instead of a 7-long chain; the lower id wins a tie
  always_comb begin
    logic [2:0] lp [8];
    logic [4:0] li [8];
    for (int i = 0; i < 8; i++) begin
      li[i] = 5'(i);
      lp[i] = (i >= 1 && i <= NSRC && pending[i] && enable[i]) ? prio[i] : 3'd0;
    end
    for (int w = 4; w >= 1; w = w / 2)
      for (int i = 0; i < w; i++) begin
        if (lp[2*i+1] > lp[2*i]) begin lp[i] = lp[2*i+1]; li[i] = li[2*i+1]; end
        else                     begin lp[i] = lp[2*i];   li[i] = li[2*i];   end
      end
    best_pc = lp[0];
    best_c  = (lp[0] != 3'd0) ? li[0] : 5'd0;
  end
  always_ff @(posedge clk) begin
    // a claim this cycle removes `best` from pending: do not offer it again
    if (rst || rd_claim) begin best <= 5'd0; best_p <= 3'd0; end
    else begin best <= best_c; best_p <= best_pc; end
  end

  always_ff @(posedge clk) begin
    ack <= stb && !ack;
    if (rst) begin
      pending <= '0; enable <= '0; active <= '0; threshold <= 3'd0; meip <= 1'b0;
      for (int i = 1; i <= NSRC; i++) prio[i] <= 3'd0;
    end else begin
      for (int i = 1; i <= NSRC; i++) if (src[i] && !active[i]) pending[i] <= 1'b1;
      if (rd_claim && best != 0 && best_p > threshold) begin
        pending[best] <= 1'b0; active[best] <= 1'b1;
      end
      if (wr) begin
        if (off[25:12] == 14'h0 && off[11:2] >= 10'd1 && off[11:2] <= 10'(NSRC))
          prio[off[4:2]] <= dat_w[2:0];
        else if (off == 26'h002000) enable <= dat_w[NSRC:1];
        else if (off == 26'h200000) threshold <= dat_w[2:0];
        else if (off == 26'h200004 && dat_w >= 32'd1 && dat_w <= 32'(NSRC))
          active[dat_w[2:0]] <= 1'b0;
      end
      meip <= best != 0 && best_p > threshold;
    end
  end

  // read data is captured in the request cycle, before a claim changes `best`
  logic [31:0] rdat;
  always_ff @(posedge clk) if (stb && !ack) dat_r <= rdat;
  always_comb begin
    rdat = 32'h0;
    if (off[25:12] == 14'h0 && off[11:2] >= 10'd1 && off[11:2] <= 10'(NSRC)) rdat = {29'h0, prio[off[4:2]]};
    else if (off == 26'h001000) rdat = 32'({pending, 1'b0});
    else if (off == 26'h002000) rdat = 32'({enable, 1'b0});
    else if (off == 26'h200000) rdat = {29'h0, threshold};
    else if (off == 26'h200004) rdat = (best_p > threshold) ? {27'h0, best} : 32'h0;
  end
endmodule
`default_nettype wire
