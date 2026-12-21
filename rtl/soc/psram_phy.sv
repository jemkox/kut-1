// psram_phy.sv — DDR pins for psram_ctrl: two bytes per system cycle on an
// x8 Octal DDR PSRAM with CK at the full system clock.
//
// Outputs: Gowin ODDR in the I/O logic (one per pin): the byte pair a cycle
// asks for goes out in the next cycle, d0 in the clock's high half, d1 in
// its low half; the ODDR's second output (TX) drives the pin's tri-state.
// CK is an ODDR on clk90 (the same clock shifted by 90 degrees, a second PLL
// output), so CK rises in the middle of d0 and falls in the middle of d1.
//
// Inputs: each DQ and DQS pin is sampled four times a cycle, at 0, 90, 180 and
// 270 degrees, by fabric flip-flops on clk and clk90, and all four go to the
// clk domain. A byte lasts half a cycle, so one of the two sample pairs, (0,
// 180) or (90, 270), lands at least a quarter of a byte away from the data's
// edges wherever the PSRAM's clock-to-data delay puts them; psram_ctrl's
// calibration chooses the pair (phase). Each cycle returns the pair from the
// cycle before, in time order.
//
// The board top connects ps_*_o and ps_*_oen straight to IOBUFs (an inverter
// in between would stop the ODDR packing into the I/O logic).
`default_nettype none
module psram_phy (
  input  logic       clk,
  input  logic       clk90,
  // from the controller, for the next cycle on the pins
  input  logic       ce_n,
  input  logic       ck_en,              // CK pulses in that cycle
  input  logic [7:0] dq0, dq1,           // first and second byte
  input  logic       dq_oe,
  input  logic       dqs0, dqs1,         // write data mask
  input  logic       dqs_oe,
  // to the controller: the samples of the cycle before
  input  logic       phase,              // 0: (0, 180) degrees, 1: (90, 270)
  output logic [7:0] rq0, rq1,
  output logic       rs0, rs1,
  // pins
  output logic       ps_ce_n,
  output logic       ps_ck,
  output logic [7:0] ps_dq_o,
  output logic [7:0] ps_dq_oen,
  input  logic [7:0] ps_dq_i,
  output logic       ps_dqs_o,
  output logic       ps_dqs_oen,
  input  logic       ps_dqs_i
);
  // CK's enable one cycle late, so the clk90 ODDR (which registers it a
  // quarter cycle after clk) lines up with the clk ODDRs
  logic ck_en_d = 1'b0;
  always_ff @(posedge clk) ck_en_d <= ck_en;

  /* verilator lint_off UNUSEDSIGNAL */
  logic ce_q1, ck_q1;
  /* verilator lint_on UNUSEDSIGNAL */
  w1_oddr #(.INIT(1'b1)) CE(.clk(clk), .d0(ce_n), .d1(ce_n), .tx(1'b0), .q0(ps_ce_n), .q1(ce_q1));
  w1_oddr CK(.clk(clk90), .d0(ck_en_d), .d1(1'b0), .tx(1'b0), .q0(ps_ck), .q1(ck_q1));
  for (genvar i = 0; i < 8; i++) begin : g_dq
    w1_oddr DQ(.clk(clk), .d0(dq0[i]), .d1(dq1[i]), .tx(!dq_oe), .q0(ps_dq_o[i]), .q1(ps_dq_oen[i]));
  end
  w1_oddr DQS(.clk(clk), .d0(dqs0), .d1(dqs1), .tx(!dqs_oe), .q0(ps_dqs_o), .q1(ps_dqs_oen));

  // four samples a cycle, then into the clk domain
  logic [8:0] sa, sb, sc, sd, ra, rb, rc, rd;
  always_ff @(posedge clk)   sa <= {ps_dqs_i, ps_dq_i};
  always_ff @(posedge clk90) sb <= {ps_dqs_i, ps_dq_i};
  always_ff @(negedge clk)   sc <= {ps_dqs_i, ps_dq_i};
  always_ff @(negedge clk90) sd <= {ps_dqs_i, ps_dq_i};
  always_ff @(posedge clk) begin
    ra <= sa; rb <= sb; rc <= sc; rd <= sd;
  end
  assign {rs0, rq0} = phase ? rb : ra;
  assign {rs1, rq1} = phase ? rd : rc;
endmodule

// one DDR output register: Gowin's ODDR in synthesis, its behaviour in
// simulation (d0 / d1 registered on the rising edge, d0 driven while the
// clock is high, d1 while it is low; q1 is tx registered: 1 = high-Z)
/* verilator lint_off DECLFILENAME */
module w1_oddr #(
  parameter bit INIT = 1'b0
) (
  input  logic clk, d0, d1, tx,
  output logic q0, q1
);
`ifdef SYNTHESIS
  ODDR #(.TXCLK_POL(0), .INIT(INIT)) U(.D0(d0), .D1(d1), .TX(tx), .CLK(clk), .Q0(q0), .Q1(q1));
`else
  logic r0 = INIT, r1 = INIT, rt = 1'b1;
  always_ff @(posedge clk) begin r0 <= d0; r1 <= d1; rt <= tx; end
  assign q0 = clk ? r0 : r1;
  assign q1 = rt;
`endif
endmodule
/* verilator lint_on DECLFILENAME */
`default_nettype wire
