// agb2d_mul12.sv — a 12 x 12 multiply for AGB2D: one GW5A DSP (MULT12X12,
// combinational) with -DGOWIN_DSP, else the behavioural product. Yosys does
// not infer DSPs for the GW5A, and the chip's 56 MULT12X12 are otherwise
// unused. Callers keep both operands below 2048, so the DSP's signedness
// does not matter.
`default_nettype none
module agb2d_mul12 (
  input  logic [11:0] a, b,
  output logic [23:0] p
);
`ifdef GOWIN_DSP
  MULT12X12 M(.DOUT(p), .A(a), .B(b), .CLK(2'b00), .CE(2'b00), .RESET(2'b00));
`else
  assign p = {12'd0, a} * {12'd0, b};
`endif
endmodule
`default_nettype wire
